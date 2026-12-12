#include <cstdint>
#define VOLK_IMPLEMENTATION
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <volk/volk.h>
#include <vulkan/vulkan.h>
#define VMA_IMPLEMENTATION
#include <vma/vk_mem_alloc.h>
#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/commandManager.h"
#include "core/debugUtils.h"
#include "core/gpuTimer.h"
#include "core/log.h"
#include "core/swapchain.h"
#include "core/syncObjects.h"
#include "core/vulkanContext.h"
#include "input/input.h"
#include "rendering/framegraph.h"
#include "rendering/pipeline.h"
#include "rendering/shader.h"
#include "resources/buffer.h"
#include "resources/image.h"
#include "scene/camera.h"
#include "scene/sceneLoader.h"
#include "scene/sceneNodes.h"
#include "ui/imguiLayer.h"

#include <imgui.h>

using namespace caldera;

// -----------------------------------------------------------------------
// Constants
// -----------------------------------------------------------------------
constexpr uint32_t kFramesInFlight{2};

// Mouse deltas (motion rel, wheel ticks) are already frame-rate independent,
// so they scale by a constant sensitivity — not by delta-time, which would
// make the response depend on FPS.
constexpr float kRotateSensitivity{0.005f};  // radians per pixel
constexpr float kSpeedStep{1.25f};           // move speed factor per wheel tick

// -----------------------------------------------------------------------
// Per-frame shader data (passed via BDA push constant)
// -----------------------------------------------------------------------
struct ShaderData {
  glm::mat4 projection;
  glm::mat4 view;
  glm::vec4 lightPos{0.0f, 10.0f, 10.0f, 0.0f};
  VkDeviceAddress drawData{0};  // DrawData[], one per draw
  VkDeviceAddress worldTransforms{
    0};                          // mat4[], one per node, this frame's copy
  VkDeviceAddress materials{0};  // Material[]
};

// -----------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------
static VkFormat findDepthFormat(VkPhysicalDevice physDevice) {
  for (VkFormat fmt :
       {VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT}) {
    VkFormatProperties2 props{.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2};
    vkGetPhysicalDeviceFormatProperties2(physDevice, fmt, &props);
    if (props.formatProperties.optimalTilingFeatures &
        VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
      return fmt;
  }
  return VK_FORMAT_UNDEFINED;
}

static void uploadTexture(VulkanContext& ctx,
                          CommandManager<kFramesInFlight>& cmdManager,
                          Texture& tex, const ImageData& img) {
  // Staging buffer
  Buffer staging = Buffer::createHostVisible(ctx.allocator, img.pixels.size(),
                                             VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
  staging.upload(img.pixels.data(), img.pixels.size());

  // GPU image
  tex.image = Image::create2D(
    ctx.allocator, ctx.device, VK_FORMAT_R8G8B8A8_SRGB,
    {static_cast<uint32_t>(img.width), static_cast<uint32_t>(img.height)},
    VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
    VK_IMAGE_ASPECT_COLOR_BIT);

  cmdManager.submitOneTime(ctx, [&](VkCommandBuffer cb) {
    tex.image.transitionLayout(
      cb, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE,
      VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

    VkBufferImageCopy region{
      .imageSubresource{.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .layerCount = 1},
      .imageExtent{static_cast<uint32_t>(img.width),
                   static_cast<uint32_t>(img.height), 1}};
    vkCmdCopyBufferToImage(cb, staging.handle, tex.image.handle,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    tex.image.transitionLayout(
      cb, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
      VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
      VK_ACCESS_SHADER_READ_BIT);
  });

  staging.destroy(ctx.allocator);

  VkSamplerCreateInfo samplerCI{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                .magFilter = VK_FILTER_LINEAR,
                                .minFilter = VK_FILTER_LINEAR,
                                .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
                                .anisotropyEnable = VK_TRUE,
                                .maxAnisotropy = 8.0f,
                                .maxLod = 1.0f};
  vkCheck(vkCreateSampler(ctx.device, &samplerCI, nullptr, &tex.sampler));
}

// Host-visible buffer the shader reads through its device address.
static Buffer createShaderBuffer(VulkanContext& ctx, VkDeviceSize size,
                                 const std::string& name) {
  if (size == 0)
    return {};  // Vulkan forbids zero-size buffers; the address stays 0
  Buffer buf = Buffer::createHostVisible(
    ctx.allocator, size, VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, ctx.device);
  setObjectName(ctx.device, (uint64_t)buf.handle, VK_OBJECT_TYPE_BUFFER,
                name.c_str());
  return buf;
}

// -----------------------------------------------------------------------
// main
// -----------------------------------------------------------------------
static void printUsage(const char* exe) {
  SDL_Log(
    "Usage: %s [--device <index>] [--scene <gltf-path>] [--bench <frames>] "
    "[--size <WxH>] [--camera <pose-file>]",
    exe);
}

int main(int argc, char* argv[]) {
  // Pin the working directory to the repo root so cwd-relative paths (notably
  // --scene) resolve no matter which tool launched us. Throws if the baked
  // root is gone (e.g. a binary shipped off the build machine) -- a loud,
  // intentional failure rather than a confusing "file not found" later.
  std::filesystem::current_path(CALDERA_ROOT_DIR);

  // Start logging once the cwd is pinned, so caldera.log lands in the repo root.
  logInit();

  sdlCheck(SDL_Init(SDL_INIT_VIDEO));
  sdlCheck(SDL_Vulkan_LoadLibrary(NULL));

  uint32_t deviceIndex = VulkanContext::kAutoSelectDevice;
  int32_t winW{1280}, winH{720};
  uint32_t benchFrames{0};  // 0 = interactive; N = measure N frames, log, quit
  std::string scenePath =
    std::string(ASSET_PATH) + "scenes/DamagedHelmet/glTF/DamagedHelmet.gltf";
  Camera camera;
  std::string cameraPath{"camera.json"};  // Save/Load target in the UI

  {
    std::string cmdLine;
    for (int i = 0; i < argc; ++i) {
      if (i > 0)
        cmdLine += ' ';
      cmdLine += argv[i];
    }
    SDL_Log("Starting: %s", cmdLine.c_str());
  }

  for (int i = 1; i < argc; ++i) {
    std::string_view arg{argv[i]};
    if ((arg == "--device" || arg == "-d") && i + 1 < argc) {
      deviceIndex = static_cast<uint32_t>(std::stoi(argv[++i]));
    } else if (arg == "--size" && i + 1 < argc) {
      if (std::sscanf(argv[++i], "%dx%d", &winW, &winH) != 2 || winW <= 0 ||
          winH <= 0) {
        SDL_Log("Bad --size, expected WxH");
        printUsage(argv[0]);
        return 1;
      }
    } else if (arg == "--bench" && i + 1 < argc) {
      benchFrames = static_cast<uint32_t>(std::stoi(argv[++i]));
    } else if ((arg == "--scene" || arg == "-s") && i + 1 < argc) {
      scenePath = argv[++i];
    } else if (arg == "--camera" && i + 1 < argc) {
      cameraPath = argv[++i];
      // A bench from the wrong pose measures the wrong thing: fail loudly.
      if (!loadCameraPose(camera, cameraPath))
        return 1;
    } else {
      SDL_Log("Unknown argument: %s", argv[i]);
      printUsage(argv[0]);
    }
  }

  // --- Core ---
  VulkanContext ctx;
  ctx.init(deviceIndex);

  SDL_Window* window = SDL_CreateWindow(
    "Caldera Renderer", winW, winH, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
  CALDERA_ASSERT_MSG(window, "SDL_CreateWindow failed: %s", SDL_GetError());

  VkSurfaceKHR surface{VK_NULL_HANDLE};
  sdlCheck(SDL_Vulkan_CreateSurface(window, ctx.instance, nullptr, &surface));

  glm::ivec2 windowSize{winW, winH};

  Swapchain swapchain;
  swapchain.init(ctx, surface, windowSize);

  CommandManager<kFramesInFlight> cmdManager;
  cmdManager.init(ctx);

  SyncObjects<kFramesInFlight> sync;
  sync.init(ctx, static_cast<uint32_t>(swapchain.images.size()));

  // --- Depth image ---
  const VkFormat depthFormat = findDepthFormat(ctx.physicalDevice);
  CALDERA_ASSERT_MSG(depthFormat != VK_FORMAT_UNDEFINED,
                     "no supported depth format");

  std::array<Image, kFramesInFlight> depthImages;
  for (size_t i = 0; i < depthImages.size(); ++i) {
    // Size from swapchain.extent, not windowSize: the render area, scissor and
    // imports all use the extent, which can legitimately differ from the SDL
    // window size (DPI scaling, resize races). One source of truth avoids a
    // depth attachment smaller than the render area.
    depthImages[i] = Image::create2D(
      ctx.allocator, ctx.device, depthFormat, swapchain.extent,
      VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    std::string depthName = "depth[" + std::to_string(i) + "]";
    setObjectName(ctx.device, (uint64_t)depthImages[i].handle,
                  VK_OBJECT_TYPE_IMAGE, depthName.c_str());
    setObjectName(ctx.device, (uint64_t)depthImages[i].view,
                  VK_OBJECT_TYPE_IMAGE_VIEW, depthName.c_str());
  }
  // --- Scene ---
  SceneLoader sceneLoader;
  Scene scene = sceneLoader.load(scenePath);

  const auto& vertices = scene.vertices;
  const auto& indices = scene.indices;
  VkDeviceSize vBufSize = sizeof(Vertex) * vertices.size();
  VkDeviceSize iBufSize = sizeof(uint32_t) * indices.size();

  Buffer geometryBuffer = Buffer::createHostVisible(
    ctx.allocator, vBufSize + iBufSize,
    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);

  setObjectName(ctx.device, (uint64_t)geometryBuffer.handle,
                VK_OBJECT_TYPE_BUFFER, "geometry");

  geometryBuffer.upload(vertices.data(), vBufSize);
  memcpy(static_cast<char*>(geometryBuffer.mapped()) + vBufSize, indices.data(),
         iBufSize);

  // --- Textures ---
  std::vector<Texture> textures(scene.images.size());
  std::vector<VkDescriptorImageInfo> textureDescriptors;
  for (size_t i = 0; i < scene.images.size(); i++) {
    uploadTexture(ctx, cmdManager, textures[i], scene.images[i]);
    textureDescriptors.push_back(
      {.sampler = textures[i].sampler,
       .imageView = textures[i].image.view,
       .imageLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL});
  }

  // --- Shader data buffers (per frame, BDA) ---
  std::array<Buffer, kFramesInFlight> shaderDataBuffers;
  for (size_t i = 0; i < shaderDataBuffers.size(); ++i) {
    shaderDataBuffers[i] = Buffer::createHostVisible(
      ctx.allocator, sizeof(ShaderData),
      VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, ctx.device);
    std::string n = "shaderData[" + std::to_string(i) + "]";
    setObjectName(ctx.device, (uint64_t)shaderDataBuffers[i].handle,
                  VK_OBJECT_TYPE_BUFFER, n.c_str());
  }

  // --- Scene buffers (BDA) ---
  // Draw list and materials never change after load: one buffer each. World
  // transforms change when a node is edited, and the GPU may still read the
  // previous frame's copy, so they get one buffer per frame in flight.
  const DrawList drawList = buildDrawList(scene);
  const std::vector<DrawData>& drawData = drawList.drawData;
  Buffer drawDataBuffer =
    createShaderBuffer(ctx, sizeof(DrawData) * drawData.size(), "drawData");
  if (!drawData.empty())
    drawDataBuffer.upload(drawData.data(), sizeof(DrawData) * drawData.size());

  const VkDeviceSize materialsSize = sizeof(Material) * scene.materials.size();
  Buffer materialsBuffer = createShaderBuffer(ctx, materialsSize, "materials");
  if (materialsSize > 0)
    materialsBuffer.upload(scene.materials.data(), materialsSize);

  const VkDeviceSize worldSize =
    sizeof(glm::mat4) * scene.worldTransforms.size();
  std::array<Buffer, kFramesInFlight> worldTransformBuffers;
  for (size_t i = 0; i < worldTransformBuffers.size(); ++i)
    worldTransformBuffers[i] = createShaderBuffer(
      ctx, worldSize, "worldTransforms[" + std::to_string(i) + "]");

  // The shader samples one texture per instance and the descriptor pool sizes
  // from this count; an empty scene would build a descriptorCount = 0 pool
  // (invalid) and index a zero-length array. Require at least one image.
  CALDERA_ASSERT_MSG(!textures.empty(),
                     "scene '%s' has no images; need at least one texture",
                     scenePath.c_str());

  // --- Descriptors ---
  VkDescriptorBindingFlags descVariableFlag{
    VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT};
  VkDescriptorSetLayoutBindingFlagsCreateInfo descBindingFlags{
    .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
    .bindingCount = 1,
    .pBindingFlags = &descVariableFlag};
  VkDescriptorSetLayoutBinding descBinding{
    .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
    .descriptorCount = static_cast<uint32_t>(textures.size()),
    .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT};
  VkDescriptorSetLayoutCreateInfo descLayoutCI{
    .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
    .pNext = &descBindingFlags,
    .bindingCount = 1,
    .pBindings = &descBinding};
  VkDescriptorSetLayout descriptorSetLayout{VK_NULL_HANDLE};
  vkCheck(vkCreateDescriptorSetLayout(ctx.device, &descLayoutCI, nullptr,
                                      &descriptorSetLayout));

  VkDescriptorPoolSize poolSize{
    .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
    .descriptorCount = static_cast<uint32_t>(textures.size())};
  VkDescriptorPoolCreateInfo poolCI{
    .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
    .maxSets = 1,
    .poolSizeCount = 1,
    .pPoolSizes = &poolSize};
  VkDescriptorPool descriptorPool{VK_NULL_HANDLE};
  vkCheck(
    vkCreateDescriptorPool(ctx.device, &poolCI, nullptr, &descriptorPool));

  uint32_t variableDescCount{static_cast<uint32_t>(textures.size())};
  VkDescriptorSetVariableDescriptorCountAllocateInfo variableCountAI{
    .sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO_EXT,
    .descriptorSetCount = 1,
    .pDescriptorCounts = &variableDescCount};
  VkDescriptorSetAllocateInfo descSetAlloc{
    .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
    .pNext = &variableCountAI,
    .descriptorPool = descriptorPool,
    .descriptorSetCount = 1,
    .pSetLayouts = &descriptorSetLayout};
  VkDescriptorSet descriptorSet{VK_NULL_HANDLE};
  vkCheck(vkAllocateDescriptorSets(ctx.device, &descSetAlloc, &descriptorSet));

  VkWriteDescriptorSet writeDesc{
    .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
    .dstSet = descriptorSet,
    .dstBinding = 0,
    .descriptorCount = static_cast<uint32_t>(textureDescriptors.size()),
    .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
    .pImageInfo = textureDescriptors.data()};
  vkUpdateDescriptorSets(ctx.device, 1, &writeDesc, 0, nullptr);

  // --- Shader + Pipeline ---
  SlangCompiler slang;
  slang.init();

  ShaderModule shaderModule = ShaderModule::loadSlang(
    ctx.device, slang.session.get(), std::string(SHADER_PATH) + "shader.slang",
    "triangle");

  const ReflectedLayout drawDataLayout =
    reflectPointee(shaderModule.slangModule, "ShaderData", "drawData");
  logInfo("slang DrawData: size %zu, stride %zu, align %zu",
          drawDataLayout.size, drawDataLayout.stride, drawDataLayout.alignment);
  for (const ReflectedField& field : drawDataLayout.fields) {
    logInfo("  %s @ %zu", field.name.c_str(), field.offset);
  }

  bool isReflectedDrawDataLayoutCorrect =
    (drawDataLayout.size == sizeof(DrawData)) &&
    (drawDataLayout.alignment == alignof(DrawData));
  CALDERA_ASSERT_MSG(
    isReflectedDrawDataLayoutCorrect,
    "Reflected Draw data layout is wrong slang %zu vs C++ %zu");

  VkPushConstantRange pushConstant{.stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
                                   .size = sizeof(VkDeviceAddress)};
  VkPipelineLayoutCreateInfo layoutCI{
    .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
    .setLayoutCount = 1,
    .pSetLayouts = &descriptorSetLayout,
    .pushConstantRangeCount = 1,
    .pPushConstantRanges = &pushConstant};
  VkPipelineLayout pipelineLayout{VK_NULL_HANDLE};
  vkCheck(
    vkCreatePipelineLayout(ctx.device, &layoutCI, nullptr, &pipelineLayout));

  VkVertexInputBindingDescription vertexBinding{
    .binding = 0,
    .stride = sizeof(Vertex),
    .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
  std::vector<VkVertexInputAttributeDescription> vertexAttribs{
    {.location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT},
    {.location = 1,
     .binding = 0,
     .format = VK_FORMAT_R32G32B32_SFLOAT,
     .offset = offsetof(Vertex, normal)},
    {.location = 2,
     .binding = 0,
     .format = VK_FORMAT_R32G32_SFLOAT,
     .offset = offsetof(Vertex, uv)}};

  VkPipeline pipeline = GraphicsPipelineBuilder{}
                          .setShaderStages(shaderModule.handle)
                          .setVertexInput(vertexBinding, vertexAttribs)
                          .setDepthStencil(true, true)
                          .setColorAttachmentFormat(swapchain.format)
                          .setDepthAttachmentFormat(depthFormat)
                          .setPipelineLayout(pipelineLayout)
                          .build(ctx.device);

  // --- GPU profiler ---
  constexpr uint32_t kMaxPassesPerFrame{16};
  GpuTimer gpuTimer;
  gpuTimer.init(ctx, kFramesInFlight, kMaxPassesPerFrame);

  // --- ImGui ---
  ImGuiLayer ui;
  ui.init(ctx, window, ctx.graphicsQueue, ctx.graphicsFamily, swapchain.format,
          static_cast<uint32_t>(swapchain.images.size()),
          static_cast<uint32_t>(swapchain.images.size()));

  // --- State ---
  ShaderData shaderData{};
  shaderData.drawData = drawDataBuffer.deviceAddress;
  shaderData.materials = materialsBuffer.deviceAddress;
  Input input;
  auto lastFrameTime = std::chrono::steady_clock::now();
  // Mouse drag rotates this node's local transform; picked in the Scene window.
  int32_t selectedNode = scene.nodeNames.empty() ? -1 : 0;
  uint32_t frameInFlightIndex{0};
  uint32_t swapchainImageIndex{0};
  bool updateSwapchain{false};
  bool quit{false};
  bool minimized{false};

  auto onRecreate = [&]() {
    sdlCheck(SDL_GetWindowSize(window, &windowSize.x, &windowSize.y));
    vkCheck(vkDeviceWaitIdle(ctx.device));
    swapchain.recreate(ctx, surface, windowSize);
    // The driver may change the image count on recreate; rebuild the
    // per-image render semaphores so indexing by image index stays in bounds.
    sync.recreateRenderSemaphores(
      ctx.device, static_cast<uint32_t>(swapchain.images.size()));
    for (int i = 0; i < depthImages.size(); i++) {
      depthImages[i].destroy(ctx.device, ctx.allocator);
      depthImages[i] = Image::create2D(
        ctx.allocator, ctx.device, depthFormat, swapchain.extent,
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
  };

  // --bench: kBenchWarmup frames are discarded, then benchFrames are averaged.
  // CPU time = update + UI build + record + submit, excluding the fence/acquire
  // wait and present (those absorb vsync). The scene stays at defaults; the
  // camera stays at its default or --camera pose (input is ignored).
  constexpr uint32_t kBenchWarmup{300};
  uint32_t benchFrame{0};
  double benchCpuSum{0.0}, benchCpuMax{0.0};
  std::vector<std::pair<std::string, double>> benchGpuSum;

  // --- Render loop ---
  while (!quit) {

    // Events
    for (SDL_Event event; SDL_PollEvent(&event);) {
      ui.processEvent(event);
      if (event.type == SDL_EVENT_QUIT) {
        quit = true;
        break;
      }
      if (event.type == SDL_EVENT_WINDOW_MINIMIZED) {
        minimized = true;
      }
      if (event.type == SDL_EVENT_WINDOW_RESTORED) {
        minimized = false;
      }
      // Mouse-look keeps the cursor even if it ends up over a UI window.
      if (ui.wantCaptureMouse() && !input.isLooking() &&
          (event.type == SDL_EVENT_MOUSE_MOTION ||
           event.type == SDL_EVENT_MOUSE_WHEEL ||
           event.type == SDL_EVENT_MOUSE_BUTTON_DOWN))
        continue;  // ImGui is using the cursor; don't move the camera
      input.processEvent(event);
      if (event.type == SDL_EVENT_MOUSE_MOTION &&
          (event.motion.state & SDL_BUTTON_LMASK) && selectedNode >= 0) {
        const glm::vec3 delta{-(float)event.motion.yrel * kRotateSensitivity,
                              (float)event.motion.xrel * kRotateSensitivity,
                              0.0f};
        scene.localTransforms[selectedNode] *= glm::mat4_cast(glm::quat(delta));
        markAsChanged(scene, selectedNode);
      }
      if (event.type == SDL_EVENT_WINDOW_RESIZED)
        updateSwapchain = true;
    }

    if (minimized) {
      // Nothing to render while minimized. Sleep briefly instead of spinning
      // the poll loop, which would peg a core at 100%.
      SDL_Delay(10);
      continue;
    }

    // Swapchain recreate
    if (updateSwapchain) {
      updateSwapchain = false;
      onRecreate();
    }

    sync.waitAndResetFence(ctx.device, frameInFlightIndex);

    while (true) {
      VkResult acquireResult =
        vkAcquireNextImageKHR(ctx.device, swapchain.handle, UINT64_MAX,
                              sync.presentSemaphores[frameInFlightIndex],
                              VK_NULL_HANDLE, &swapchainImageIndex);
      if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR) {
        onRecreate();  // no image acquired, semaphore untouched → rebuild + retry
        continue;
      }
      if (acquireResult == VK_SUBOPTIMAL_KHR) {
        updateSwapchain =
          true;  // image IS acquired + sem signaled → use it, rebuild after present
      } else {
        vkCheck(acquireResult);
      }
      break;
    }

    const auto cpuStart = std::chrono::steady_clock::now();

    // Camera
    const auto frameTime = std::chrono::steady_clock::now();
    // Clamped so a minimize or a debugger pause doesn't teleport the camera.
    const float dt = std::min(
      std::chrono::duration<float>(frameTime - lastFrameTime).count(), 0.1f);
    lastFrameTime = frameTime;
    // While RMB-looking, keys fly the camera even if an ImGui window has
    // keyboard focus (NavEnableKeyboard keeps it until a click on the void).
    const CameraInput cameraInput =
      input.consumeCameraInput(ui.wantCaptureKeyboard() && !input.isLooking());
    if (benchFrames == 0) {
      camera.moveSpeed *= std::pow(kSpeedStep, cameraInput.wheel);
      updateCamera(camera, cameraInput, dt);
    }

    // Update transforms
    shaderData.projection = glm::perspective(
      camera.fovY,
      (float)swapchain.extent.width / (float)swapchain.extent.height,
      camera.zNear, camera.zFar);
    shaderData.view = viewMatrix(camera);
    // Every frame, not only on change: the other frame-in-flight copy must
    // catch up with an edit too.
    recalculateWorldTransforms(scene);
    if (worldSize > 0)
      worldTransformBuffers[frameInFlightIndex].upload(
        scene.worldTransforms.data(), worldSize);
    shaderData.worldTransforms =
      worldTransformBuffers[frameInFlightIndex].deviceAddress;
    shaderDataBuffers[frameInFlightIndex].upload(&shaderData,
                                                 sizeof(ShaderData));

    // --- Build UI ---
    ui.beginFrame();
    ImGui::Begin("Caldera");
    ImGui::Text("%.1f FPS (%.2f ms)", ImGui::GetIO().Framerate,
                1000.0f / ImGui::GetIO().Framerate);
    ImGui::DragFloat3("Light pos", &shaderData.lightPos.x, 0.1f);
    ImGui::End();

    ImGui::Begin("Camera");
    ImGui::TextUnformatted("RMB look, WASD move, Shift/Ctrl up/down, Q/E roll");
    ImGui::DragFloat3("Position", &camera.position.x, 0.1f);
    ImGui::SliderAngle("Yaw", &camera.yaw, -180.0f, 180.0f);
    ImGui::SliderAngle("Pitch", &camera.pitch, -90.0f, 90.0f);
    ImGui::SliderAngle("Roll", &camera.roll, -180.0f, 180.0f);
    ImGui::DragFloat("Speed (wheel)", &camera.moveSpeed, 0.1f, 0.01f, 1000.0f);
    ImGui::SliderAngle("FOV Y", &camera.fovY, 10.0f, 120.0f);
    ImGui::DragFloatRange2("Near/Far", &camera.zNear, &camera.zFar, 0.1f,
                           0.001f, 10000.0f);
    if (ImGui::Button("Save pose"))
      saveCameraPose(camera, cameraPath);
    ImGui::SameLine();
    if (ImGui::Button("Load pose"))
      loadCameraPose(camera, cameraPath);
    ImGui::SameLine();
    if (ImGui::Button("Reset"))
      camera = Camera{};
    ImGui::SameLine();
    ImGui::TextUnformatted(cameraPath.c_str());
    ImGui::End();

    // shortcut: flat list; switch to a tree over firstChild/nextSibling when
    // scenes get deep enough that the flat list is hard to navigate.
    ImGui::Begin("Scene");
    ImGui::Text(
      "%zu nodes, %zu meshes, %zu primitives, %zu materials, %zu draws",
      scene.nodeNames.size(), scene.meshes.size(), scene.primitives.size(),
      scene.materials.size(), drawData.size());
    ImGui::Separator();
    for (int32_t i = 0; i < static_cast<int32_t>(scene.nodeNames.size()); ++i) {
      const glm::vec3 pos{scene.worldTransforms[i][3]};
      char label[256];
      snprintf(label, sizeof(label), "%d  %s  mesh %d  (%.2f, %.2f, %.2f)", i,
               scene.nodeNames[i].c_str(), scene.meshIndexList[i], pos.x, pos.y,
               pos.z);
      ImGui::PushID(i);
      if (ImGui::Selectable(label, selectedNode == i))
        selectedNode = i;
      ImGui::PopID();
    }
    ImGui::End();

    ImGui::Begin("Profiler");
    ImGui::Text("CPU");
    ImGui::Text("  frame  %6.2f ms", 1000.0f / ImGui::GetIO().Framerate);
    ImGui::Separator();
    ImGui::Text("GPU");
    float gpuTotal{0.0f};
    for (const auto& r : gpuTimer.getLastResults()) {
      ImGui::Text("  %-8s %6.3f ms", r.name.c_str(), r.ms);
      gpuTotal += r.ms;
    }
    ImGui::Text("  %-8s %6.3f ms", "total", gpuTotal);
    ImGui::End();

    // Record
    VkCommandBuffer cb = cmdManager.get(frameInFlightIndex);
    vkCheck(vkResetCommandBuffer(cb, 0));
    VkCommandBufferBeginInfo cbBI{
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
      .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    vkCheck(vkBeginCommandBuffer(cb, &cbBI));

    // Readback previous results for this slot + reset the pool range. Must
    // happen before any vkCmdBeginRendering.
    gpuTimer.beginFrame(cb, frameInFlightIndex);

    // Frame graph: declare resources + passes, let it insert barriers
    // and drive dynamic rendering. Swapchain image and depth are imported
    // (owned elsewhere), so no per-frame allocation happens here.
    FrameGraph fg(ctx);
    FgResource backbuffer = fg.importImage(
      "backbuffer", swapchain.images[swapchainImageIndex],
      swapchain.views[swapchainImageIndex], swapchain.format, swapchain.extent);
    FgResource depth = fg.importImage(
      "depth", depthImages[frameInFlightIndex].handle,
      depthImages[frameInFlightIndex].view, depthFormat, swapchain.extent);

    fg.addPass(
      "forward",
      {{backbuffer, FgUsage::COLOR_ATTACHMENT},
       {depth,
        FgUsage::DEPTH_ATTACHMENT,
        {.clearValue{.depthStencil{1.0f, 0}}}}},
      [&](VkCommandBuffer cb) {
        // Vulkan's clip-space +Y points down, opposite of glm's GL-style
        // projection, so a plain viewport renders the scene upside down. A
        // negative-height viewport with the origin moved to the bottom flips
        // it back (world +Y up) — the idiomatic fix. The light default no
        // longer has to sit below the model to compensate.
        VkViewport vp{.y = static_cast<float>(swapchain.extent.height),
                      .width = static_cast<float>(swapchain.extent.width),
                      .height = -static_cast<float>(swapchain.extent.height),
                      .minDepth = 0.0f,
                      .maxDepth = 1.0f};
        vkCmdSetViewport(cb, 0, 1, &vp);
        VkRect2D scissor{.extent = swapchain.extent};
        vkCmdSetScissor(cb, 0, 1, &scissor);

        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                pipelineLayout, 0, 1, &descriptorSet, 0,
                                nullptr);
        VkDeviceSize vOffset{0};
        vkCmdBindVertexBuffers(cb, 0, 1, &geometryBuffer.handle, &vOffset);
        vkCmdBindIndexBuffer(cb, geometryBuffer.handle, vBufSize,
                             VK_INDEX_TYPE_UINT32);
        vkCmdPushConstants(
          cb, pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
          sizeof(VkDeviceAddress),
          &shaderDataBuffers[frameInFlightIndex].deviceAddress);
        for (int i = 0; i < drawList.drawData.size(); i++) {
          uint32_t primitiveId = drawList.primitiveIndexList[i];
          PrimitiveData primData = scene.primitives[primitiveId];
          vkCmdDrawIndexed(cb, primData.indexCount, 1, primData.firstIndex,
                           primData.vertexOffset, i);
        }
      });

    fg.addPass("imgui",
               {{backbuffer,
                 FgUsage::COLOR_ATTACHMENT,
                 {.load = VK_ATTACHMENT_LOAD_OP_LOAD}}},
               [&](VkCommandBuffer cb) {
                 // ImGui draws into the same backbuffer scope, on top of the scene.
                 ui.draw(cb);
               });

    fg.addPass("present", {{backbuffer, FgUsage::PRESENT}}, {});

    fg.execute(cb, &gpuTimer);
    vkCheck(vkEndCommandBuffer(cb));

    // Submit
    VkPipelineStageFlags waitStage =
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submitInfo{
      .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
      .waitSemaphoreCount = 1,
      .pWaitSemaphores = &sync.presentSemaphores[frameInFlightIndex],
      .pWaitDstStageMask = &waitStage,
      .commandBufferCount = 1,
      .pCommandBuffers = &cb,
      .signalSemaphoreCount = 1,
      .pSignalSemaphores = &sync.renderSemaphores[swapchainImageIndex]};
    vkCheck(vkQueueSubmit(ctx.graphicsQueue, 1, &submitInfo,
                          sync.frameFences[frameInFlightIndex]));
    gpuTimer.endFrame();
    frameInFlightIndex = (frameInFlightIndex + 1) % kFramesInFlight;

    if (benchFrames > 0) {
      if (benchFrame >= kBenchWarmup) {
        const double cpuMs = std::chrono::duration<double, std::milli>(
                               std::chrono::steady_clock::now() - cpuStart)
                               .count();
        benchCpuSum += cpuMs;
        benchCpuMax = std::max(benchCpuMax, cpuMs);
        const auto& gpu = gpuTimer.getLastResults();
        if (benchGpuSum.size() != gpu.size()) {
          benchGpuSum.clear();
          for (const auto& r : gpu)
            benchGpuSum.emplace_back(r.name, 0.0);
        }
        for (size_t k = 0; k < gpu.size(); ++k)
          benchGpuSum[k].second += gpu[k].ms;
      }
      if (++benchFrame >= kBenchWarmup + benchFrames) {
        const double n = benchFrames;
        logInfo(
          "BENCH scene=%s extent=%ux%u draws=%zu nodes=%zu frames=%u "
          "cpu_avg=%.3f ms cpu_max=%.3f ms",
          scenePath.c_str(), swapchain.extent.width, swapchain.extent.height,
          drawData.size(), scene.worldTransforms.size(), benchFrames,
          benchCpuSum / n, benchCpuMax);
        for (const auto& [name, sum] : benchGpuSum)
          logInfo("BENCH gpu[%s]=%.3f ms", name.c_str(), sum / n);
        quit = true;
      }
    }

    // Present
    VkPresentInfoKHR presentInfo{
      .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
      .waitSemaphoreCount = 1,
      .pWaitSemaphores = &sync.renderSemaphores[swapchainImageIndex],
      .swapchainCount = 1,
      .pSwapchains = &swapchain.handle,
      .pImageIndices = &swapchainImageIndex};
    VkResult presentResult = vkQueuePresentKHR(ctx.graphicsQueue, &presentInfo);
    if (presentResult == VK_ERROR_OUT_OF_DATE_KHR ||
        presentResult == VK_SUBOPTIMAL_KHR)
      updateSwapchain = true;
    else
      vkCheck(presentResult);
  }

  // --- Teardown ---
  vkCheck(vkDeviceWaitIdle(ctx.device));

  ui.destroy(ctx);
  gpuTimer.destroy();

  for (auto& buf : shaderDataBuffers)
    buf.destroy(ctx.allocator);
  for (auto& buf : worldTransformBuffers)
    buf.destroy(ctx.allocator);
  drawDataBuffer.destroy(ctx.allocator);
  materialsBuffer.destroy(ctx.allocator);
  geometryBuffer.destroy(ctx.allocator);
  for (auto& tex : textures)
    tex.destroy(ctx.device, ctx.allocator);
  for (int i = 0; i < depthImages.size(); i++) {
    depthImages[i].destroy(ctx.device, ctx.allocator);
  }
  swapchain.destroy(ctx.device);
  vkDestroyDescriptorSetLayout(ctx.device, descriptorSetLayout, nullptr);
  vkDestroyDescriptorPool(ctx.device, descriptorPool, nullptr);
  vkDestroyPipelineLayout(ctx.device, pipelineLayout, nullptr);
  vkDestroyPipeline(ctx.device, pipeline, nullptr);
  shaderModule.destroy(ctx.device);
  sync.destroy(ctx.device);
  cmdManager.destroy(ctx.device);
  vkDestroySurfaceKHR(ctx.instance, surface, nullptr);
  ctx.destroy();

  SDL_DestroyWindow(window);
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
  SDL_Quit();

  logShutdown();
  return 0;
}
