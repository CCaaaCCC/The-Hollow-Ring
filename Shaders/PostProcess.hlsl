// HDR post-processing: bright-pass prefilter, bloom downsample/upsample and a
// tonemapped composite. Draws a fullscreen triangle from SV_VertexID so no
// vertex/index buffers are needed. Per-draw parameters travel through the
// existing PerObjectCB (gMiscUint4 = texture indices, gMiscFloat4 = scalars).

#include "Shaders/Common.hlsl"

struct VSOut
{
    float4 PosH : SV_POSITION;
    float2 UV   : TEXCOORD0;
};

VSOut VS(uint vertexID : SV_VertexID)
{
    VSOut output;
    float2 uv = float2((float)((vertexID << 1) & 2), (float)(vertexID & 2));
    output.PosH = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
    output.UV = uv;
    return output;
}

float3 SampleSource(uint index, float2 uv)
{
    Texture2D source = ResourceDescriptorHeap[index];
    return source.Sample(GetLinearClampSampler(), uv).rgb;
}

float Luminance(float3 color)
{
    return dot(color, float3(0.2126f, 0.7152f, 0.0722f));
}

// 4-tap box downsample with a soft brightness threshold (Karis-style weight on
// the average) to keep fireflies from strobing.
float4 PSPrefilter(VSOut pin) : SV_Target
{
    const uint sourceIndex = gMiscUint4.x;
    const float threshold = gMiscFloat4.x;
    const float2 texel = gMiscFloat4.zw;

    float3 color = 0.0f;
    color += SampleSource(sourceIndex, pin.UV + texel * float2(-0.5f, -0.5f));
    color += SampleSource(sourceIndex, pin.UV + texel * float2( 0.5f, -0.5f));
    color += SampleSource(sourceIndex, pin.UV + texel * float2(-0.5f,  0.5f));
    color += SampleSource(sourceIndex, pin.UV + texel * float2( 0.5f,  0.5f));
    color *= 0.25f;

    const float luma = Luminance(color);
    const float contribution = max(luma - threshold, 0.0f) / max(luma, 1e-4f);
    return float4(color * contribution, 1.0f);
}

float4 PSDownsample(VSOut pin) : SV_Target
{
    const uint sourceIndex = gMiscUint4.x;
    const float2 texel = gMiscFloat4.xy;

    float3 color = 0.0f;
    color += SampleSource(sourceIndex, pin.UV + texel * float2(-1.0f, -1.0f));
    color += SampleSource(sourceIndex, pin.UV + texel * float2( 1.0f, -1.0f));
    color += SampleSource(sourceIndex, pin.UV + texel * float2(-1.0f,  1.0f));
    color += SampleSource(sourceIndex, pin.UV + texel * float2( 1.0f,  1.0f));
    color *= 0.25f;

    return float4(color, 1.0f);
}

// Written with additive blending into the next larger mip.
float4 PSUpsample(VSOut pin) : SV_Target
{
    const uint sourceIndex = gMiscUint4.x;
    const float2 texel = gMiscFloat4.xy;
    const float intensity = gMiscFloat4.z;

    float3 color = 0.0f;
    color += SampleSource(sourceIndex, pin.UV + texel * float2(-1.0f,  0.0f)) * 2.0f;
    color += SampleSource(sourceIndex, pin.UV + texel * float2( 1.0f,  0.0f)) * 2.0f;
    color += SampleSource(sourceIndex, pin.UV + texel * float2( 0.0f, -1.0f)) * 2.0f;
    color += SampleSource(sourceIndex, pin.UV + texel * float2( 0.0f,  1.0f)) * 2.0f;
    color += SampleSource(sourceIndex, pin.UV);
    color /= 9.0f;

    return float4(color * intensity, 1.0f);
}

float3 ACESFilm(float3 x)
{
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float4 PSComposite(VSOut pin) : SV_Target
{
    const uint sceneIndex = gMiscUint4.x;
    const uint bloomIndex = gMiscUint4.y;
    const float bloomIntensity = gMiscFloat4.x;
    const float exposure = gMiscFloat4.y;

    // gMiscFloat4.z > 0 shows the raw shadow map (debug view).
    if (gMiscFloat4.z > 0.5f)
    {
        Texture2D shadowMap = ResourceDescriptorHeap[gSunShadowMapIndex];
        float depth = shadowMap.SampleLevel(GetPointClampSampler(), pin.UV, 0).r;
        return float4(depth.xxx, 1.0f);
    }

    float3 color = SampleSource(sceneIndex, pin.UV);
    color += SampleSource(bloomIndex, pin.UV) * bloomIntensity;
    color *= exposure;

    // A restrained cool night / warm day grade strengthens the existing
    // day-night cycle without adding another render pass or texture lookup.
    const float daylight = saturate(gMiscFloat4.w);
    const float3 nightTint = float3(0.92f, 0.97f, 1.08f);
    const float3 dayTint = float3(1.05f, 1.01f, 0.95f);
    color *= lerp(nightTint, dayTint, daylight);

    // The scene was authored for direct display output, so the ACES shoulder
    // alone is applied; a second gamma pass would wash the whole frame out.
    color = ACESFilm(color);

    // A subtle vignette keeps attention on the centre while leaving the HUD
    // crisp (ImGui is composed after this scene pass).
    const float2 centeredUv = pin.UV * 2.0f - 1.0f;
    const float vignette = smoothstep(0.35f, 1.55f, dot(centeredUv, centeredUv));
    color *= 1.0f - 0.13f * vignette;
    return float4(color, 1.0f);
}
