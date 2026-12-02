//***************************************************************************************
// BoxLit.hlsl
//
// Shader for the C6_Box demo. Contains three techniques sharing one root signature:
//   VS / PS                 - lit, textured, normal-mapped geometry with distance fog
//   VS_Sky / PS_Sky         - fullscreen gradient sky with sun glow
//   VS_Shadow / PS_Shadow   - planar projected blob shadow
//
// The constant buffers below must match ObjectConstants / PassConstants in BoxApp.h.
//***************************************************************************************

cbuffer cbPerObject : register(b0)
{
    float4x4 gWorld;
    float4x4 gTexTransform;
    float4x4 gShadowMatrix;
    float4   gDiffuseAlbedo;      // rgb = albedo, a = opacity
    float4   gFresnelShininess;   // rgb = Fresnel R0, a = shininess
    uint4    gMapIndices;         // x = diffuse map, y = normal map
    float4   gExtraParams;        // x = normal strength, y = shadow alpha
};

cbuffer cbPerPass : register(b1)
{
    float4x4 gViewProj;
    float4   gEyePosW;
    float4   gAmbientLight;
    float4   gFogColor;
    float4   gFogParams;          // x = start, y = range, z = enabled
    float4   gLightDir;           // xyz = direction toward the light
    float4   gLightColor;         // rgb = color * intensity
    float4   gCamRight;
    float4   gCamUp;
    float4   gCamForward;         // w = tan(fovY/2)
    float4   gSkyZenith;
    float4   gSkyHorizon;
    float4   gSkyParams;          // x = sun intensity, y = glow power, z = aspect
};

SamplerState gsamAniso : register(s0);

//---------------------------------------------------------------------------------------
// Lit geometry
//---------------------------------------------------------------------------------------

struct VertexIn
{
    float3 PosL     : POSITION;
    float3 NormalL  : NORMAL;
    float3 TangentL : TANGENT;
    float2 TexC     : TEXCOORD;
};

struct VertexOut
{
    float4 PosH    : SV_POSITION;
    float3 PosW    : TEXCOORD0;
    float3 NormalW : TEXCOORD1;
    float3 TangentW: TEXCOORD2;
    float2 TexC    : TEXCOORD3;
};

VertexOut VS(VertexIn vin)
{
    VertexOut vout = (VertexOut)0.0f;

    float4 posW = mul(float4(vin.PosL, 1.0f), gWorld);
    vout.PosW = posW.xyz;

    // Assumes uniform scaling; the demo only uses uniform scale.
    vout.NormalW  = mul(vin.NormalL, (float3x3)gWorld);
    vout.TangentW = mul(vin.TangentL, (float3x3)gWorld);

    vout.PosH = mul(posW, gViewProj);

    float4 transformedTexC = mul(float4(vin.TexC, 0.0f, 1.0f), gTexTransform);
    vout.TexC = transformedTexC.xy;

    return vout;
}

float4 PS(VertexOut pin) : SV_Target
{
    Texture2D diffuseMap = ResourceDescriptorHeap[gMapIndices.x];
    Texture2D normalMap  = ResourceDescriptorHeap[gMapIndices.y];

    float4 diffuseAlbedo = diffuseMap.Sample(gsamAniso, pin.TexC) * gDiffuseAlbedo;

    // Build the tangent frame and transform the normal map sample into world space.
    float3 N = normalize(pin.NormalW);
    float3 T = normalize(pin.TangentW - dot(pin.TangentW, N) * N);
    float3 B = cross(N, T);

    float3 normalSample = normalMap.Sample(gsamAniso, pin.TexC).xyz * 2.0f - 1.0f;
    normalSample = lerp(float3(0.0f, 0.0f, 1.0f), normalSample, clamp(gExtraParams.x, 0.0f, 2.0f));
    float3 bumpedNormalW = normalize(mul(normalSample, float3x3(T, B, N)));

    float3 toEyeW = normalize(gEyePosW.xyz - pin.PosW);

    // Ambient term.
    float3 litColor = gAmbientLight.rgb * diffuseAlbedo.rgb;

    // Directional light (Blinn-Phong + Schlick fresnel).
    float3 lightVec = normalize(gLightDir.xyz);
    float  ndotl = saturate(dot(lightVec, bumpedNormalW));

    if (ndotl > 0.0f)
    {
        float3 halfVec = normalize(lightVec + toEyeW);
        float  shininess = max(gFresnelShininess.a, 1.0f);
        float  specFactor = pow(saturate(dot(halfVec, bumpedNormalW)), shininess);

        float  cosIncident = saturate(dot(bumpedNormalW, lightVec));
        float3 fresnel = gFresnelShininess.rgb +
            (1.0f - gFresnelShininess.rgb) * pow(1.0f - cosIncident, 5.0f);

        float3 specular = specFactor * fresnel;
        litColor += (diffuseAlbedo.rgb + specular) * gLightColor.rgb * ndotl;
    }

    // Distance fog, tuned so the ground melts into the horizon color.
    float distToEye = length(gEyePosW.xyz - pin.PosW);
    float fogAmount = saturate((distToEye - gFogParams.x) / max(gFogParams.y, 0.001f)) * gFogParams.z;
    litColor = lerp(litColor, gFogColor.rgb, fogAmount);

    return float4(litColor, diffuseAlbedo.a);
}

//---------------------------------------------------------------------------------------
// Gradient sky (fullscreen triangle, no vertex buffer)
//---------------------------------------------------------------------------------------

struct SkyOut
{
    float4 PosH : SV_POSITION;
    float2 Ndc  : TEXCOORD0;
};

SkyOut VS_Sky(uint vertexId : SV_VertexID)
{
    // Fullscreen triangle: (-1,1), (3,1), (-1,-3)
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);

    SkyOut vout;
    vout.Ndc  = uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);
    vout.PosH = float4(vout.Ndc, 1.0f, 1.0f);

    return vout;
}

float4 PS_Sky(SkyOut pin) : SV_Target
{
    float tanHalfFovY = gCamForward.w;
    float aspect      = gSkyParams.z;

    float3 dir = normalize(
        gCamForward.xyz +
        gCamRight.xyz * (pin.Ndc.x * tanHalfFovY * aspect) +
        gCamUp.xyz    * (pin.Ndc.y * tanHalfFovY));

    // Blend from horizon to zenith, and darken slightly below the horizon.
    float t = saturate(dir.y);
    float3 color = lerp(gSkyHorizon.rgb, gSkyZenith.rgb, pow(t, 0.55f));

    if (dir.y < 0.0f)
        color = lerp(gSkyHorizon.rgb, gSkyHorizon.rgb * 0.65f, saturate(-dir.y * 3.0f));

    // Sun glow.
    float sun = pow(saturate(dot(dir, normalize(gLightDir.xyz))), max(gSkyParams.y, 1.0f));
    color += gLightColor.rgb * sun * gSkyParams.x;

    return float4(color, 1.0f);
}

//---------------------------------------------------------------------------------------
// Contact shadow (a ground quad with a radial alpha falloff)
//---------------------------------------------------------------------------------------

struct ShadowOut
{
    float4 PosH : SV_POSITION;
    float2 TexC : TEXCOORD0;
};

ShadowOut VS_Shadow(VertexIn vin)
{
    ShadowOut vout;

    float4 posW = mul(float4(vin.PosL, 1.0f), gWorld);
    vout.PosH = mul(posW, gViewProj);

    float4 transformedTexC = mul(float4(vin.TexC, 0.0f, 1.0f), gTexTransform);
    vout.TexC = transformedTexC.xy;

    return vout;
}

float4 PS_Shadow(ShadowOut pin) : SV_Target
{
    // Radial falloff in the quad's local UV space so the shadow has a soft edge.
    float2 centered = pin.TexC * 2.0f - 1.0f;
    float  dist     = length(centered);
    float  alpha    = (1.0f - smoothstep(0.35f, 1.0f, dist)) * gExtraParams.y;

    return float4(0.02f, 0.02f, 0.03f, alpha);
}
