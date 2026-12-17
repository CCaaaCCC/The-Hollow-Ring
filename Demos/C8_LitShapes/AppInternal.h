#pragma once

// Internal helpers shared by the split LitShapesApp translation units
// (M9-1). Everything here used to live in one anonymous namespace inside
// LitShapesApp.cpp; the methods themselves stay members of LitShapesApp, so no
// encapsulation changed.

#include "LitShapesApp.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#define NOMINMAX
#include <windows.h>

using Microsoft::WRL::ComPtr;
using namespace DirectX;
using namespace DirectX::PackedVector;

// gNumFrameResources is declared extern in Common/d3dUtil.h and defined once in
// LitShapesApp.cpp.
inline constexpr UINT CBV_SRV_UAV_HEAP_CAPACITY = 16384;

namespace appdetail
{
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float TwoPi = 6.28318530717958647692f;
    constexpr float PlayerSwingDuration = 0.4f;

    // The only non-deterministic seed source: a fresh run gets a fresh seed.
    inline uint32_t GenerateRunSeed()
    {
        std::random_device rd;
        return ((uint32_t)rd() << 16) ^ (uint32_t)rd() ^ (uint32_t)GetTickCount();
    }

    inline float Clampf(float value, float low, float high)
    {
        return value < low ? low : (value > high ? high : value);
    }

    inline float SmoothStep01(float value)
    {
        value = Clampf(value, 0.0f, 1.0f);
        return value * value * (3.0f - 2.0f * value);
    }

    // The Blender converter merges colour groups in an unspecified order, so
    // glowing parts are detected by look (bright, low roughness), not index.
    inline bool IsGlowPart(const TxtModelPart& part)
    {
        // Saturated, very low roughness groups are the authored glow bits
        // (warden runes, lich eye/orb runes, boss core). Luminance alone would
        // miss the crimson boss core and wrongly light up the brass crown.
        const float maxChannel = std::max({ part.DiffuseAlbedo.x,
                                            part.DiffuseAlbedo.y,
                                            part.DiffuseAlbedo.z });
        const float minChannel = std::min({ part.DiffuseAlbedo.x,
                                            part.DiffuseAlbedo.y,
                                            part.DiffuseAlbedo.z });
        const float saturation = maxChannel > 0.0f
            ? (maxChannel - minChannel) / maxChannel
            : 0.0f;
        return part.Roughness <= 0.32f && maxChannel >= 0.55f &&
               saturation >= 0.50f;
    }

    inline int DetailSurfaceForPart(const TxtModelPart& part, const std::string& setName)
    {
        const float lum = 0.2126f * part.DiffuseAlbedo.x +
                          0.7152f * part.DiffuseAlbedo.y +
                          0.0722f * part.DiffuseAlbedo.z;

        if (setName == "warden" || setName == "wardenSkinned")
            return part.Roughness >= 0.85f ? 16 : 14; // cloth / metal

        if (setName == "lich")
        {
            if (part.Roughness >= 0.85f)
                return lum >= 0.12f ? 13 : 16; // staff wood / robe cloth
            return lum >= 0.45f ? 15 : 13;     // bone face / staff
        }

        // Boss: bone body, cloth rags, brass crown.
        if (part.Roughness >= 0.90f && lum < 0.12f)
            return 16; // cloth
        if (part.Roughness < 0.45f && lum >= 0.45f)
            return 14; // crown
        return 15;     // bone / boneDark
    }

    // ImGui's Win32 backend reports a DPI-virtualized client rect while the
    // swap chain is presented at the physical resolution. Use the display mode
    // vs. logical screen size ratio so HUD layout can compensate for the scale.
    inline float UiLayoutScale()
    {
        DEVMODEW displayMode = {};
        displayMode.dmSize = sizeof(DEVMODEW);
        const int logicalWidth = GetSystemMetrics(SM_CXSCREEN);
        if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &displayMode) &&
            displayMode.dmPelsWidth > 0 && logicalWidth > 0)
        {
            return (float)logicalWidth / (float)displayMode.dmPelsWidth;
        }
        return 1.0f;
    }

    inline void StoreWorld(RenderItem* item, FXMMATRIX world)
    {
        // RenderItem stores row-major world matrices; UpdatePerObjectCB does the
        // single transpose when writing the GPU cbuffer.
        XMStoreFloat4x4(&item->World, world);
    }

    // S4: conservative CPU frustum check for an AABB transformed into clip
    // space. Returns true only when all 8 corners fall outside one clip plane,
    // so boxes that cross the camera or a plane are never culled.
    inline bool AabbOutsideClip(const DirectX::XMFLOAT3& center,
                                const DirectX::XMFLOAT3& extents,
                                FXMMATRIX world, FXMMATRIX viewProj)
    {
        const XMMATRIX m = XMMatrixMultiply(world, viewProj);
        bool outsideLeft = true;
        bool outsideRight = true;
        bool outsideBottom = true;
        bool outsideTop = true;
        bool outsideNear = true;
        bool outsideFar = true;

        for (int i = 0; i < 8; ++i)
        {
            const XMVECTOR corner = XMVectorSet(
                center.x + ((i & 1) ? extents.x : -extents.x),
                center.y + ((i & 2) ? extents.y : -extents.y),
                center.z + ((i & 4) ? extents.z : -extents.z), 1.0f);
            const XMVECTOR clip = XMVector4Transform(corner, m);
            const float x = XMVectorGetX(clip);
            const float y = XMVectorGetY(clip);
            const float z = XMVectorGetZ(clip);
            const float w = XMVectorGetW(clip);
            if (x >= -w) outsideLeft = false;
            if (x <= w) outsideRight = false;
            if (y >= -w) outsideBottom = false;
            if (y <= w) outsideTop = false;
            if (z >= 0.0f) outsideNear = false;
            if (z <= w) outsideFar = false;
            if (!outsideLeft && !outsideRight && !outsideBottom &&
                !outsideTop && !outsideNear && !outsideFar)
                return false;
        }
        return outsideLeft || outsideRight || outsideBottom ||
               outsideTop || outsideNear || outsideFar;
    }

    inline const char* RunStateName(SurvivalGame::RunState state)
    {
        switch (state)
        {
        case SurvivalGame::RunState::Ready: return "Ready";
        case SurvivalGame::RunState::Playing: return "Playing";
        case SurvivalGame::RunState::Paused: return "Paused";
        case SurvivalGame::RunState::GameOver: return "GameOver";
        case SurvivalGame::RunState::Victory: return "Victory";
        }
        return "Unknown";
    }

    inline const char* EnemyPhaseName(SurvivalGame::EnemyPhase phase)
    {
        switch (phase)
        {
        case SurvivalGame::EnemyPhase::Spawning: return "Spawning";
        case SurvivalGame::EnemyPhase::Reposition: return "Reposition";
        case SurvivalGame::EnemyPhase::Windup: return "Windup";
        case SurvivalGame::EnemyPhase::Recover: return "Recover";
        }
        return "Unknown";
    }

    inline const char* ZombiePhaseName(SurvivalGame::ZombiePhase phase)
    {
        switch (phase)
        {
        case SurvivalGame::ZombiePhase::Spawning: return "Rising";
        case SurvivalGame::ZombiePhase::Chase: return "Chase";
        case SurvivalGame::ZombiePhase::Recover: return "Stagger";
        }
        return "Unknown";
    }

    inline const char* WardenPhaseName(SurvivalGame::WardenPhase phase)
    {
        switch (phase)
        {
        case SurvivalGame::WardenPhase::Spawning: return "Spawning";
        case SurvivalGame::WardenPhase::Stalk: return "Stalk";
        case SurvivalGame::WardenPhase::Windup: return "Windup";
        case SurvivalGame::WardenPhase::Charge: return "Charge";
        case SurvivalGame::WardenPhase::Recover: return "Recover";
        }
        return "Unknown";
    }

    inline const char* PresetBlurb(SurvivalGame::DifficultyPreset preset)
    {
        switch (preset)
        {
        case SurvivalGame::DifficultyPreset::Relaxed:
            return "Fewer skulls, slower fire, the risen are few and late.";
        case SurvivalGame::DifficultyPreset::Nightmare:
            return "Tiers arrive sooner, aim is sharper, more risen hunger.";
        default:
            return "The intended ritual. Survive as long as you can.";
        }
    }
}
