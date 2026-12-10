// Depth-only pass that renders the sun/moon shadow map. Three variants:
// plain geometry, GPU-skinned player parts and instanced skulls. It only ever
// writes depth, so no pixel shader is bound.

#include "Shaders/Common.hlsl"

struct VertexIn
{
    float3 PosL : POSITION;
#if SKINNED
    float3 BoneWeights : WEIGHTS;
    uint4  BoneIndices : BONEINDICES;
#endif
};

struct VertexOut
{
    float4 PosH : SV_POSITION;
};

VertexOut VS(VertexIn vin
#if DRAW_INSTANCED
    , uint instanceID : SV_InstanceID
#endif
)
{
    float3 posL = vin.PosL;
#if SKINNED
    ApplySkinningShadows(vin.BoneWeights, vin.BoneIndices, posL);
#endif

#if DRAW_INSTANCED
    float4x4 world = gInstanceData[instanceID].World;
#else
    float4x4 world = gWorld;
#endif

    VertexOut vout;
    vout.PosH = mul(mul(float4(posL, 1.0f), world), gViewProj);
    return vout;
}
