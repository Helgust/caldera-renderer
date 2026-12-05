#pragma once
#include <volk/volk.h>
#include <string>
#include <vector>
#include "slang/slang-com-ptr.h"
#include "slang/slang.h"

namespace caldera {

// Owns the global Slang session — one per app lifetime, init once in main
struct SlangCompiler {
  Slang::ComPtr<slang::IGlobalSession> global;
  Slang::ComPtr<slang::ISession> session;

  void init();
};

// Owns a single VkShaderModule compiled from a Slang source file
struct ShaderModule {
  VkShaderModule handle{VK_NULL_HANDLE};
  Slang::ComPtr<slang::IModule> slangModule;  // kept for reflection

  static ShaderModule loadSlang(VkDevice device, slang::ISession* session,
                                const std::string& path,
                                const std::string& module_name);

  void destroy(VkDevice device);
};

struct ReflectedField {
  std::string name;
  size_t offset{0};
};

struct ReflectedLayout {
  size_t size{0};
  size_t stride{0};
  size_t alignment{0};
  std::vector<ReflectedField> fields;
};

// Layout of the struct that pointer field `field_name` of `struct_name` points
// to, as Slang lays it out for target 0 (SPIR-V): what the shader reads.
ReflectedLayout reflectPointee(slang::IModule* module, const char* struct_name,
                               const char* field_name);

}  // namespace caldera
