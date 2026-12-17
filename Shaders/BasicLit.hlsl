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
    float4 ShadowPosH : POSITION3;
    // S1: pre-skinning local space for triplanar modulation textures.
    float3 LocalPos : POSITION4;
    float3 LocalNormal : NORMAL1;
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
    // S1: keep the unskinned local position/normal so the triplanar detail
    // sticks to the surface instead of swimming with the animation.
    vout.LocalPos = posL;
    vout.LocalNormal = normalL;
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

    // Light-space position for the directional shadow lookup.
    vout.ShadowPosH = mul(posW, gShadowTransform);

    return vout;
}

//---------------------------------------------------------------------------------------
// Texture-free surface detail: value noise + fbm (four octaves max).
//---------------------------------------------------------------------------------------

float Hash13(float3 p)
{
    p = frac(p * 0.1031f);
    p += dot(p, p.yzx + 33.33f);
    return frac((p.x + p.y) * p.z);
}

float ValueNoise3(float3 p)
{
    float3 cell = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);

    float n000 = Hash13(cell + float3(0.0f, 0.0f, 0.0f));
    float n100 = Hash13(cell + float3(1.0f, 0.0f, 0.0f));
    float n010 = Hash13(cell + float3(0.0f, 1.0f, 0.0f));
    float n110 = Hash13(cell + float3(1.0f, 1.0f, 0.0f));
    float n001 = Hash13(cell + float3(0.0f, 0.0f, 1.0f));
    float n101 = Hash13(cell + float3(1.0f, 0.0f, 1.0f));
    float n011 = Hash13(cell + float3(0.0f, 1.0f, 1.0f));
    float n111 = Hash13(cell + float3(1.0f, 1.0f, 1.0f));

    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);
    float nxy0 = lerp(nx00, nx10, f.y);
    float nxy1 = lerp(nx01, nx11, f.y);
    return lerp(nxy0, nxy1, f.z);
}

float Fbm3(float3 p)
{
    float sum = 0.0f;
    float amplitude = 0.5f;
    [unroll]
    for (int i = 0; i < 3; ++i)
    {
        sum += amplitude * ValueNoise3(p);
        p *= 2.03f;
        amplitude *= 0.5f;
    }
    return sum;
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

    // Interpolating normal can unnormalize it, so renormalize it.
    float3 normalW = normalize(pin.NormalW);

    // Vector from point being lit to eye.
    float3 toEyeW = normalize(gEyePosW - pin.PosW);

    // Ground gets subtle procedural mottling and worn tile seams without textures.
    if(gMiscUint4.x == 10)
    {
        float2 p = pin.PosW.xz;
        // S4: relax the tile seams (lower contrast + organic wobble) so the
        // ground reads as old flagstones instead of a debug grid.
        float2 warp = float2(Fbm3(float3(p * 0.11f, 3.0f)),
                             Fbm3(float3(p * 0.11f, 7.0f))) - 0.5f;
        float2 cellP = p * 0.5f + warp * 0.08f;
        float2 cell = floor(cellP);
        float h = frac(sin(dot(cell, float2(127.1f, 311.7f))) * 43758.5453f);
        float mottling = 0.80f + 0.20f * h;

        float2 seamDist = abs(frac(cellP) - 0.5f);
        float seam = smoothstep(0.475f, 0.50f, max(seamDist.x, seamDist.y));
        diffuseAlbedo.rgb *= mottling;
        diffuseAlbedo.rgb = lerp(diffuseAlbedo.rgb, float3(0.032f, 0.034f, 0.046f), seam * 0.26f);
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

    // Blender-authored props get texture-free surface detail. gMiscUint4.y is
    // the global toggle exposed on the F1 panel.
    if(gMiscUint4.y != 0)
    {
        if(gMiscUint4.x == 12)
        {
            // Weathered stone with moss creeping over upward faces.
            float mottle = Fbm3(pin.PosW * 0.55f);
            diffuseAlbedo.rgb *= 0.72f + 0.55f * mottle;
            float up = saturate(normalW.y);
            float moss = smoothstep(0.55f, 0.95f, up) *
                         smoothstep(0.35f, 0.70f, Fbm3(pin.PosW * 0.9f + 17.0f));
            diffuseAlbedo.rgb = lerp(diffuseAlbedo.rgb,
                                     float3(0.095f, 0.150f, 0.065f), moss * 0.55f);
            roughness = saturate(roughness + 0.10f * moss);
        }
        else if(gMiscUint4.x == 13)
        {
            // Grain running along the trunk.
            float stripes = 0.5f + 0.5f * sin(pin.PosW.y * 22.0f +
                                              Fbm3(pin.PosW * 1.3f) * 4.0f);
            diffuseAlbedo.rgb *= 0.72f + 0.35f * stripes;
        }
        else if(gMiscUint4.x == 14)
        {
            // Brushed metal: slightly polished, with worn specular at grazing angles.
            diffuseAlbedo.rgb *= 0.92f + 0.12f * Fbm3(pin.PosW * 2.0f);
            float wear = pow(1.0f - saturate(dot(normalW, toEyeW)), 3.0f);
            fresnelR0 = saturate(fresnelR0 + 0.10f * wear);
            roughness = saturate(roughness - 0.10f);
        }
        else if(gMiscUint4.x == 15)
        {
            // Old bone: fine pores and a yellowed tint.
            float pores = Fbm3(pin.PosW * 6.0f);
            diffuseAlbedo.rgb = lerp(diffuseAlbedo.rgb,
                                     float3(0.62f, 0.56f, 0.38f), 0.22f);
            diffuseAlbedo.rgb *= 0.85f + 0.25f * pores;
        }
        else if(gMiscUint4.x == 16)
        {
            // Coarse woven cloth.
            float weaveA = sin((pin.PosW.x + pin.PosW.y) * 60.0f);
            float weaveB = sin((pin.PosW.z + pin.PosW.y) * 60.0f);
            diffuseAlbedo.rgb *= 0.88f + 0.10f * weaveA + 0.10f * weaveB;
            roughness = saturate(roughness + 0.05f);
        }
        else if(gMiscUint4.x == 17)
        {
            // S4: rusted iron: patchy rust blotches over flaking metal.
            float rust = smoothstep(0.35f, 0.72f, Fbm3(pin.PosW * 2.2f + 19.0f));
            float flake = Fbm3(pin.PosW * 5.5f + 4.0f);
            diffuseAlbedo.rgb = lerp(diffuseAlbedo.rgb,
                                     float3(0.30f, 0.14f, 0.07f) * (0.8f + 0.4f * flake),
                                     rust * 0.55f);
            diffuseAlbedo.rgb *= 0.86f + 0.22f * flake;
            roughness = saturate(roughness + 0.08f * rust);
        }
        else if(gMiscUint4.x == 18)
        {
            // S4: obsidian / ritual stone: low-frequency veins and slight sheen.
            float vein = smoothstep(0.58f, 0.76f, Fbm3(pin.PosW * 1.25f + 9.0f));
            float body = Fbm3(pin.PosW * 0.65f + 2.0f);
            diffuseAlbedo.rgb *= 0.82f + 0.32f * body;
            diffuseAlbedo.rgb = lerp(diffuseAlbedo.rgb,
                                     float3(0.12f, 0.18f, 0.24f), vein * 0.30f);
            roughness = saturate(roughness - 0.10f);
            fresnelR0 = saturate(fresnelR0 + float3(0.03f, 0.03f, 0.03f));
        }
    }

    // S1: triplanar modulation detail texture (R = brightness, mean 0.5;
    // G = roughness offset, mean 0.5). gMiscUint4.w is the F1 toggle and
    // matData.DiffuseMapIndex == 0 means "no texture".
    if(gMiscUint4.w != 0 && matData.DiffuseMapIndex != 0)
    {
        Texture2D detailTex = ResourceDescriptorHeap[matData.DiffuseMapIndex];
        SamplerState detailSampler = GetAnisoWrapSampler();

        // One tile ~= 2 model units (roughly 2 m for the humanoid assets).
        float3 lp = pin.LocalPos * 0.5f;
        float3 ln = normalize(pin.LocalNormal);
        float3 w = pow(abs(ln), 4.0f);
        w /= max(w.x + w.y + w.z, 1e-4f);

        float4 tx = detailTex.Sample(detailSampler, lp.zy);
        float4 ty = detailTex.Sample(detailSampler, lp.xz);
        float4 tz = detailTex.Sample(detailSampler, lp.xy);
        float4 detail = tx * w.x + ty * w.y + tz * w.z;

        diffuseAlbedo.rgb *= detail.r * 2.0f;
        roughness = saturate(roughness + (detail.g - 0.5f) * 0.30f);
    }

    // Light terms.
    float4 ambient = gAmbientLight*diffuseAlbedo;

    // Directional shadow with a range guard: anything outside the shadow
    // frustum is fully lit instead of sampling clamped/out-of-range depth.
    // gShadowTransform already maps clip space to texture UV space.
    float3 shadowFactor = float3(1.0f, 1.0f, 1.0f);
    if(gShadowsEnabled != 0 && gSunShadowMapIndex != 0)
    {
        float3 shadowUV = pin.ShadowPosH.xyz / max(pin.ShadowPosH.w, 1e-6f);
        if(shadowUV.x >= 0.0f && shadowUV.x <= 1.0f &&
           shadowUV.y >= 0.0f && shadowUV.y <= 1.0f &&
           shadowUV.z >= 0.0f && shadowUV.z <= 1.0f)
        {
            shadowFactor = float3(CalcShadowFactor(pin.ShadowPosH), 1.0f, 1.0f);
        }
    }

    const float shininess = (1.0f - roughness);
    Material mat = { diffuseAlbedo, fresnelR0, shininess };
    float4 directLight = ComputeLighting(gLights, mat, pin.PosW,
        normalW, toEyeW, shadowFactor);

    float4 litColor = ambient + directLight;

    // S1: BasicLit self-emissive (gMiscUint4.z = flag, gMiscFloat4.x = strength).
    // Stays in the lit pass so it still receives fog and bloom naturally.
    if(gMiscUint4.z != 0)
        litColor.rgb += diffuseAlbedo.rgb * gMiscFloat4.x;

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



