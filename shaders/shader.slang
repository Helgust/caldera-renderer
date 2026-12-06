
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
    float4 lightPos;
    DrawData* drawData;
    float4x4* worldTransforms;
    Material* materials;
};

struct VSOutput {
    float4 Pos : SV_POSITION;
    float3 Normal;
    float2 UV;
    float3 LightVec;
    float3 ViewVec;
    uint32_t TexIndex;
};

[shader("vertex")]
VSOutput main(VSInput input, uniform ShaderData *shaderData, uint instanceIndex : SV_VulkanInstanceID) {
    VSOutput output;
    uint32_t matrixId = shaderData->drawData[instanceIndex].matrixIndex;
    float4x4 modelMat = shaderData->worldTransforms[matrixId];
    output.Normal = mul((float3x3)mul(shaderData->view, modelMat), input.Normal);
    output.UV = input.UV;
    output.Pos = mul(shaderData->projection, mul(shaderData->view, mul(modelMat, float4(input.Pos.xyz, 1.0))));
    uint32_t materialId = shaderData->drawData[instanceIndex].materialIndex;
    output.TexIndex = shaderData->materials[materialId].baseColorTexture;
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
    float3 color = textures[NonUniformResourceIndex(input.TexIndex)].Sample(input.UV).rgb;
    float4 result = float4(diffuse * color.rgb + specular, 1.0);

    return pow(result, 1.0/2.2);
}
