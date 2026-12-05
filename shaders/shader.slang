
struct VSInput {
    float3 Pos;
    float3 Normal;
    float2 UV;
    float3 Color;
};

Sampler2D textures[];

struct DrawData{
    uint32_t matrixIndex;
    uint32_t materialIndex;
};

struct Material {
  uint32_t baseColorTexture;
};

struct ShaderData {
    float4x4 projection;
    float4x4 view;
    float4x4 model[3];
    float4 lightPos;
    uint32_t selected;
    uint32_t textureCount;
    DrawData* drawData;
    float4x4* worldTransforms;
    Material* materials;
};

struct VSOutput {
    float4 Pos : SV_POSITION;
    float3 Normal;
    float2 UV;
    float3 Factor;
    float3 LightVec;
    float3 ViewVec;
    uint32_t TexIndex;  // instance index clamped to the available texture count
};

// TODO(core): shader indexing (CLR-50).
// In: ShaderData gains, after textureCount, three device addresses written
//     by main.cpp: drawData (DrawData[]), worldTransforms (float4x4[], one per
//     node) and materials (Material[]). Mirror them, DrawData and Material
//     here with layouts proven equal to the C++ side.
// Out: a vertex of draw i (SV_VulkanInstanceID == i) is transformed by
//     worldTransforms[drawData[i].matrixIndex] instead of model[instanceIndex];
//     the fragment samples textures[materials[drawData[i].materialIndex]
//     .baseColorTexture]. model[3], selected and the TexIndex clamp then go
//     away on both sides (the C++ ShaderData keeps them only for this prefix).
[shader("vertex")]
VSOutput main(VSInput input, uniform ShaderData *shaderData, uint instanceIndex : SV_VulkanInstanceID) {
    VSOutput output;
    float4x4 modelMat = shaderData->model[instanceIndex];
    output.Normal = mul((float3x3)mul(shaderData->view, modelMat), input.Normal);
    output.UV = input.UV;
    output.Pos = mul(shaderData->projection, mul(shaderData->view, mul(modelMat, float4(input.Pos.xyz, 1.0))));
    output.Factor = (shaderData->selected == instanceIndex ? 3.0f : 1.0f);
    // Clamp the texture lookup: fewer images than instances would otherwise
    // read past the descriptor array. max(count,1) guards the uint underflow.
    uint texCount = max(shaderData->textureCount, 1u);
    output.TexIndex = min(instanceIndex, texCount - 1);
    // Calculate view vectors required for lighting. fragPos is view-space,
    // so the light must be brought into view space too; subtracting a
    // world-space light made the light ride along with the camera.
    float4 fragPos = mul(mul(shaderData->view, modelMat), float4(input.Pos.xyz, 1.0));
    float3 lightVS = mul(shaderData->view, float4(shaderData->lightPos.xyz, 1.0)).xyz;
    output.LightVec = lightVS - fragPos.xyz;
    output.ViewVec = -fragPos.xyz;
    return output;
}

[shader("fragment")]
float4 main(VSOutput input) {
    // Phong lighting
    float3 N = normalize(input.Normal);
    float3 L = normalize(input.LightVec);
    float3 V = normalize(input.ViewVec);
    float3 R = reflect(-L, N);
    float3 diffuse = max(dot(N, L), 0.0025);
    float3 specular = pow(max(dot(R, V), 0.0), 16.0) * 0.75;
    // Sample from texture
    float3 color = textures[NonUniformResourceIndex(input.TexIndex)].Sample(input.UV).rgb * input.Factor;
    float4 result = float4(diffuse * color.rgb + specular, 1.0);

    return pow(result, 1.0/2.2);
}
