// Programmable glow effects for fireballs, telegraphs, particles and eyes.
// Effect parameters arrive through PerObjectCB::gMiscUint4/gMiscFloat4 so the
// shared root signature and cbuffer layout remain unchanged.

#include "Shaders/Common.hlsl"

#define FX_FIRE_CORE   0
#define FX_FIRE_HALO   1
#define FX_CHARGE      2
#define FX_TELEGRAPH   3
#define FX_TRAIL       4
#define FX_EYE         5
#define FX_SOFT_RIM    6
#define FX_SKY         7
#define FX_SLASH       8
#define FX_SHIELD      9
#define FX_NOVA        10
#define FX_LINE        11
#define FX_HEX         12
#define FX_GROUND_GLOW 13

struct VertexIn
{
    float3 PosL   : POSITION;
    float3 NormalL: NORMAL;
};

struct VertexOut
{
    float4 PosH    : SV_POSITION;
    float3 PosW    : POSITION2;
    float3 NormalW : NORMAL;
    float3 LocalPos: TEXCOORD0;
};

VertexOut VS(VertexIn vin)
{
    VertexOut vout;

    float4 posW = mul(float4(vin.PosL, 1.0f), gWorld);
    vout.PosW = posW.xyz;
    vout.NormalW = mul(vin.NormalL, (float3x3)gWorld);
    vout.LocalPos = vin.PosL;
    vout.PosH = mul(posW, gViewProj);

    return vout;
}

float Hash11(float p)
{
    p = frac(p * 0.1031f);
    p *= p + 33.33f;
    p *= p + p;
    return frac(p);
}

float4 PS(VertexOut pin) : SV_Target
{
    MaterialData matData = gMaterialData[gMaterialIndex];

    const uint effect = gMiscUint4.x;
    const float intensity = gMiscFloat4.x;
    const float seed = gMiscFloat4.y;
    const float progress = saturate(gMiscFloat4.z);
    const float time = gTotalTime;

    float3 normalW = normalize(pin.NormalW);
    float3 toEyeW = normalize(gEyePosW - pin.PosW);
    float facing = saturate(dot(normalW, toEyeW));
    float rim = pow(1.0f - facing, 2.0f);

    float3 color = matData.DiffuseAlbedo.rgb;
    float4 result = 0.0f;

    if(effect == FX_FIRE_CORE)
    {
        float flicker = 0.82f + 0.18f * sin(time * 19.0f + seed * 6.2831f);
        float core = lerp(0.65f, 1.0f, facing);
        float3 hotColor = lerp(color, float3(1.0f, 0.92f, 0.68f), facing * 0.75f);
        result = float4(hotColor * (1.1f + core * 0.9f) * flicker, 1.0f);
    }
    else if(effect == FX_FIRE_HALO)
    {
        float pulse = 0.75f + 0.25f * sin(time * 13.0f + seed * 6.2831f);
        result.rgb = color * rim * intensity * pulse;
        result.a = 1.0f;
    }
    else if(effect == FX_CHARGE)
    {
        float flicker = 0.8f + 0.2f * sin(time * 27.0f + seed * 6.2831f);
        float charge = lerp(0.35f, 2.1f, progress);
        result = float4(color * charge * flicker, 1.0f);
    }
    else if(effect == FX_EYE)
    {
        float pulse = 0.85f + 0.15f * sin(time * 3.5f + seed * 6.2831f);
        result = float4(color * intensity * pulse, 1.0f);
    }
    else if(effect == FX_TRAIL)
    {
        float sparkle = 0.7f + 0.3f * Hash11(seed * 91.0f + floor(time * 20.0f));
        result.rgb = color * rim * intensity * sparkle;
        result.a = 1.0f;
    }
    else if(effect == FX_SOFT_RIM)
    {
        float softRim = pow(1.0f - facing, 4.0f);
        result.rgb = color * softRim * intensity;
        result.a = 1.0f;
    }
    else if(effect == FX_SKY)
    {
        // gMiscFloat4.xyz = unit vector pointing at the sun, .w = daylight amount.
        float3 dir = normalize(pin.PosW - gEyePosW);
        float3 sunDir = normalize(gMiscFloat4.xyz);
        float daylight = saturate(gMiscFloat4.w);
        float dusk = exp(-pow((daylight - 0.5f) * 4.545f, 2.0f));
        float night = saturate(1.0f - daylight * 1.6f);

        float h = saturate(dir.y);
        float3 horizon = lerp(float3(0.030f, 0.045f, 0.090f),
                              float3(0.720f, 0.760f, 0.820f), daylight);
        float3 zenith = lerp(float3(0.008f, 0.012f, 0.035f),
                             float3(0.200f, 0.420f, 0.800f), daylight);
        float3 sky = lerp(horizon, zenith, pow(h, 0.55f));

        // Warm band hugging the horizon around dusk and dawn.
        sky += dusk * exp(-h * 6.0f) * float3(0.90f, 0.45f, 0.20f);

        // Sun disc and halo.
        float sunDot = dot(dir, sunDir);
        float sunDisc = smoothstep(0.99930f, 0.99970f, sunDot);
        float sunGlow = pow(saturate(sunDot), 220.0f) * 0.55f;
        sky += float3(1.0f, 0.95f, 0.80f) * (sunDisc * 3.0f + sunGlow) * saturate(daylight * 1.5f);

        // Moon opposite the sun, only visible once the light fades.
        float moonDot = dot(dir, -sunDir);
        float moonDisc = smoothstep(0.99900f, 0.99960f, moonDot);
        float moonGlow = pow(saturate(moonDot), 420.0f) * 0.35f;
        sky += float3(0.75f, 0.80f, 0.95f) * (moonDisc * 1.2f + moonGlow) * night;

        // Sparse stars in small 3D cells.
        float3 cellPos = dir * 300.0f;
        float3 cellId = floor(cellPos);
        float3 cellFrac = frac(cellPos) - 0.5f;
        float starSeed = Hash11(dot(cellId, float3(1.0f, 57.0f, 113.0f)));
        float starShape = smoothstep(0.17f, 0.0f, length(cellFrac));
        float twinkle = 0.7f + 0.3f * sin(time * (1.4f + starSeed * 2.6f) + starSeed * 6.2831f);
        float starMask = step(0.986f, starSeed) * starShape * smoothstep(0.02f, 0.30f, h);
        sky += lerp(float3(0.78f, 0.85f, 1.0f), float3(1.0f, 0.90f, 0.76f), starSeed)
             * starMask * twinkle * night * 1.7f;

        result = float4(sky, 1.0f);
        return result;
    }
    else if(effect == FX_SLASH)
    {
        // Ground-plane arc in front of the knight. The quad is scaled to the
        // melee reach; local +Y is the swing facing after the world rotation.
        float2 p = pin.LocalPos.xy * 2.0f;
        float r = length(p);
        float ang = atan2(p.x, p.y);
        float halfArc = 1.15f;
        float angMask = 1.0f - smoothstep(halfArc * 0.72f, halfArc, abs(ang));

        float sweep = lerp(-1.05f, 1.05f, progress);
        float band = exp(-pow((ang - sweep) * 2.6f, 2.0f));
        float radial = smoothstep(0.42f, 0.72f, r) * (1.0f - smoothstep(0.93f, 1.0f, r));
        float fade = 1.0f - saturate(progress);

        result.rgb = color * radial * angMask * (0.45f + 1.8f * band) *
                     intensity * (0.30f + fade);
        result.a = 1.0f;
    }
    else if(effect == FX_SHIELD)
    {
        // Vertical ward in front of the knight: a rippling luminous band.
        float2 p = pin.LocalPos.xy * 2.0f;
        float r = length(p);
        float band = smoothstep(0.52f, 0.70f, r) * (1.0f - smoothstep(0.92f, 1.0f, r));
        float ripple = 0.75f + 0.25f * sin(time * 10.0f + r * 8.0f);
        result.rgb = color * band * intensity * ripple * 1.35f;
        result.a = 1.0f;
    }
    else if(effect == FX_NOVA)
    {
        // Ground shockwave from the soul nova; progress drives the fade.
        float2 p = pin.LocalPos.xy * 2.0f;
        float r = length(p);
        float edge = smoothstep(0.82f, 0.93f, r) * (1.0f - smoothstep(0.96f, 1.0f, r));
        float fill = (1.0f - smoothstep(0.0f, 1.0f, r)) * 0.18f;
        float fade = 1.0f - saturate(progress);
        result.rgb = color * (edge * 2.2f + fill) * intensity * fade;
        result.a = 1.0f;
    }
    else if(effect == FX_LINE)
    {
        // Warden charge lane. Local +Y runs from the caster to the far end;
        // the quad is pre-stretched and pre-rotated along the charge vector.
        float2 p = pin.LocalPos.xy;
        float across = abs(p.x) * 2.0f;
        float along = p.y + 0.5f;

        float edge = smoothstep(0.62f, 0.95f, across) *
                     (1.0f - smoothstep(1.0f, 1.05f, across));
        float core = 1.0f - smoothstep(0.0f, 0.98f, across);
        float sweep = frac(time * 1.4f + seed);
        float band = exp(-pow((along - sweep) * 4.5f, 2.0f));
        float fill = core * (0.10f + 0.10f * progress);

        result.rgb = color * (edge * 0.85f + fill + band * core * 0.9f) * intensity;
        result.a = 1.0f;
    }
    else if(effect == FX_HEX)
    {
        // Curse circle. progress is the normalised lifetime (warn + active).
        const float warnFrac = 0.259f; // 1.4 s warn / 5.4 s total
        float2 p = pin.LocalPos.xy * 2.0f;
        float r = length(p);
        float ang = atan2(p.y, p.x);

        if(progress < warnFrac)
        {
            // Warning: a ring closes in while the border pulses.
            float t = saturate(progress / warnFrac);
            float warnRing = smoothstep(t * 0.92f - 0.05f, t * 0.92f, r) *
                             (1.0f - smoothstep(t * 0.92f, t * 0.92f + 0.06f, r));
            float outer = smoothstep(0.92f, 0.96f, r) * (1.0f - smoothstep(0.96f, 1.0f, r));
            float pulse = 0.55f + 0.45f * sin(time * 20.0f);
            result.rgb = color * (warnRing * 1.7f + outer * 0.45f) * intensity * pulse;
        }
        else
        {
            // Active: filled, swirling rune ring that slowly turns.
            float a = saturate((progress - warnFrac) / (1.0f - warnFrac));
            float fade = 1.0f - a * 0.35f;
            float outer = smoothstep(0.88f, 0.93f, r) * (1.0f - smoothstep(0.96f, 1.0f, r));
            float tick = frac(ang / 6.28318f * 8.0f - time * 0.18f);
            float rune = smoothstep(0.52f, 0.62f, r) * (1.0f - smoothstep(0.82f, 0.90f, r)) *
                         step(0.82f, tick);
            float fill = (1.0f - smoothstep(0.0f, 1.0f, r)) * 0.20f;
            float swirl = 0.75f + 0.25f * sin(ang * 3.0f + time * 2.2f);
            result.rgb = color * (outer * 1.1f + rune * 1.9f + fill * swirl) *
                         intensity * fade;
        }
        result.a = 1.0f;
    }
    else if(effect == FX_GROUND_GLOW)
    {
        // S4: soft additive pool of light on the ground under a lantern or
        // ritual pylon. gMiscFloat4.z selects the tint (0 warm, 1 cyan).
        float2 p = pin.LocalPos.xy * 2.0f;
        float r = length(p);
        float core = saturate(1.0f - r);
        float falloff = core * core;
        float flicker = 0.88f + 0.12f * sin(time * 7.0f + seed * 6.2831f);
        float3 tint = lerp(float3(1.0f, 0.58f, 0.22f), float3(0.35f, 0.85f, 1.0f),
                           saturate(progress));
        result.rgb = color * tint * falloff * intensity * flicker;
        result.a = 1.0f;
    }
    else // FX_TELEGRAPH
    {
        // The quad is in local XY [-0.5, 0.5]. r == 1 is the outer edge.
        float r = length(pin.LocalPos.xy) * 2.0f;
        float outerRing = smoothstep(0.90f, 0.94f, r) * (1.0f - smoothstep(0.965f, 1.0f, r));

        float sweep = frac(time * 1.6f + seed);
        float innerRadius = lerp(0.15f, 0.94f, sweep);
        float innerRing = smoothstep(innerRadius - 0.035f, innerRadius, r) *
                          (1.0f - smoothstep(innerRadius, innerRadius + 0.035f, r));

        float ring = saturate(outerRing * 1.25f + innerRing * 0.35f);
        float chargeGlow = 0.55f + 0.45f * progress;
        color = lerp(color, float3(1.0f, 0.72f, 0.24f), progress * 0.65f);
        result.rgb = color * ring * intensity * chargeGlow;
        result.a = 1.0f;
    }

    // Additive effects melt into the fog over distance as well.
    if(gFogEnabled)
    {
        float distToEye = length(gEyePosW - pin.PosW);
        float fogAmount = saturate((distToEye - gFogStart) / max(gFogRange - gFogStart, 0.0001f));
        result.rgb *= (1.0f - fogAmount);
    }

    return result;
}
