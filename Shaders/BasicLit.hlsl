// Include common HLSL code.
#include "Shaders/Common.hlsl"

struct VertexIn
{
	float3 PosL    : POSITION;
    float3 NormalL : NORMAL;
#if SKINNED
    float3 BoneWeights : WEIGHTS;
    uint4  BoneIndices : BONEINDICES;
#endif
};

struct VertexOut
{
	float4 PosH     : SV_POSITION;
    float3 PosW     : POSITION2;
    float3 NormalW  : NORMAL;
#if DRAW_INSTANCED
    nointerpolation uint MatIndex : MATINDEX;
    nointerpolation float Alpha    : ALPHA;
#endif
};

VertexOut VS(VertexIn vin
#if DRAW_INSTANCED
    , uint instanceID : SV_InstanceID
#endif
)
{
	VertexOut vout = (VertexOut)0.0f;

#if DRAW_INSTANCED
    InstanceData instData = gInstanceData[instanceID];
    float4x4 world = instData.World;
    vout.MatIndex = instData.MaterialIndex;
    vout.Alpha = instData.Alpha;
#else
    float4x4 world = gWorld;
#endif

    float3 posL = vin.PosL;
    float3 normalL = vin.NormalL;
#if SKINNED
    float3 tangentU = float3(1.0f, 0.0f, 0.0f);
    ApplySkinning(vin.BoneWeights, vin.BoneIndices, posL, normalL, tangentU);
#endif

    // Transform to world space.
    float4 posW = mul(float4(posL, 1.0f), world);
    vout.PosW = posW.xyz;

    // Assumes nonuniform scaling; otherwise, need to use inverse-transpose of world matrix.
    vout.NormalW = mul(normalL, (float3x3)world);
	
    // Transform to homogeneous clip space.
    vout.PosH = mul(posW, gViewProj);

    return vout;
}

float4 PS(VertexOut pin) : SV_Target
{
#if DRAW_INSTANCED
	MaterialData matData = gMaterialData[pin.MatIndex];
#else
	MaterialData matData = gMaterialData[gMaterialIndex];
#endif

	float4 diffuseAlbedo = matData.DiffuseAlbedo;
	float3 fresnelR0 = matData.FresnelR0;
	float  roughness = matData.Roughness;

    // Ground gets subtle procedural mottling and worn tile seams without textures.
    if(gMiscUint4.x == 10)
    {
        float2 p = pin.PosW.xz;
        float2 cell = floor(p * 0.5f);
        float h = frac(sin(dot(cell, float2(127.1f, 311.7f))) * 43758.5453f);
        float mottling = 0.72f + 0.28f * h;

        float2 seamDist = abs(frac(p * 0.5f) - 0.5f);
        float seam = smoothstep(0.46f, 0.50f, max(seamDist.x, seamDist.y));
        diffuseAlbedo.rgb *= mottling;
        diffuseAlbedo.rgb = lerp(diffuseAlbedo.rgb, float3(0.018f, 0.020f, 0.030f), seam * 0.55f);
    }

    // The graveyard soil outside the ring: soft patches, pebbles and cracks.
    if(gMiscUint4.x == 11)
    {
        float2 p = pin.PosW.xz;
        float patch = frac(sin(dot(floor(p * 0.08f), float2(39.17f, 71.31f))) * 2357.13f);
        float2 local = frac(p * 0.35f) - 0.5f;
        float pebble = smoothstep(0.34f, 0.46f, length(local)) * patch;

        float grain = frac(sin(dot(floor(p * 1.7f), float2(12.9898f, 78.233f))) * 43758.5453f);
        diffuseAlbedo.rgb *= 0.78f + 0.30f * patch + 0.16f * grain;
        diffuseAlbedo.rgb = lerp(diffuseAlbedo.rgb, float3(0.055f, 0.055f, 0.050f), pebble * 0.35f);
    }

	// Interpolating normal can unnormalize it, so renormalize it.
    float3 normalW = normalize(pin.NormalW);
	
    // Vector from point being lit to eye. 
    float3 toEyeW = normalize(gEyePosW - pin.PosW);

    // Light terms.
    float4 ambient = gAmbientLight*diffuseAlbedo;

    const float shininess = (1.0f - roughness);
    Material mat = { diffuseAlbedo, fresnelR0, shininess };
    float4 directLight = ComputeLighting(gLights, mat, pin.PosW,
        normalW, toEyeW);

    float4 litColor = ambient + directLight;

    // Distance fog lets the arena edge dissolve into the dark.
    float fogAmount = 0.0f;
    if(gFogEnabled)
    {
        float distToEye = length(gEyePosW - pin.PosW);
        fogAmount = saturate((distToEye - gFogStart) / max(gFogRange - gFogStart, 0.0001f));
        litColor.rgb = lerp(litColor.rgb, gFogColor.rgb, fogAmount);
    }

    // Common convention to take alpha from diffuse albedo.
    litColor.a = diffuseAlbedo.a;

#if DRAW_INSTANCED
    // Skulls turn into faint phantoms in daylight.
    litColor.a *= pin.Alpha;
#endif

    return litColor;
}



