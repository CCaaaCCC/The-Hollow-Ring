#include "LitShapesApp.h"
#include "AppInternal.h"

#include "DirectXTK12/Inc/WICTextureLoader.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

#define NOMINMAX
#include <windows.h>
#include <imm.h>

using Microsoft::WRL::ComPtr;
using namespace DirectX;
using namespace DirectX::PackedVector;
using namespace appdetail;

// S1: stage a modulation texture with WIC inside the upload batch window.
// Missing/corrupt files are non-fatal and keep SrvIndex 0 (no texture).
void LitShapesApp::LoadTextureSet(const std::string& name)
{
    if (name.empty() || mTextureSets.count(name) != 0)
        return;

    TextureSrv srv;
    const std::string path = "Textures/" + name + ".png";
    if (std::filesystem::exists(path))
    {
        const std::wstring widePath = AnsiToWString(path);
        ComPtr<ID3D12Resource> resource;
        const HRESULT hr = DirectX::CreateWICTextureFromFile(
            md3dDevice.Get(), *mUploadBatch.get(), widePath.c_str(),
            &resource, /*generateMips*/ true);
        if (SUCCEEDED(hr) && resource != nullptr)
            srv.Resource = resource;
    }
    mTextureSets[name] = std::move(srv);
}

void LitShapesApp::RegisterTextureSrvs()
{
    CbvSrvUavHeap& heap = CbvSrvUavHeap::Get();
    for (auto& entry : mTextureSets)
    {
        TextureSrv& srv = entry.second;
        if (srv.Resource == nullptr || srv.SrvIndex != 0)
            continue;

        srv.SrvIndex = heap.NextFreeIndex();
        const D3D12_RESOURCE_DESC desc = srv.Resource->GetDesc();
        CreateSrv2d(md3dDevice.Get(), srv.Resource.Get(), desc.Format,
                    desc.MipLevels, heap.CpuHandle(srv.SrvIndex));
    }
}

int LitShapesApp::TextureIndexFor(const std::string& name) const
{
    if (name.empty())
        return 0;
    const auto it = mTextureSets.find(name);
    return it != mTextureSets.end() ? (int)it->second.SrvIndex : 0;
}

void LitShapesApp::BuildMaterials()
{
    int materialIndex = 0;

    auto addMaterial = [&](const std::string& name,
                           const XMFLOAT4& diffuse,
                           const XMFLOAT3& fresnel,
                           float roughness,
                           int surfaceType = 0,
                           float emissive = 0.0f,
                           int albedoBindlessIndex = 0)
    {
        auto material = std::make_unique<Material>();
        material->Name = name;
        material->MatIndex = materialIndex++;
        material->DiffuseAlbedo = diffuse;
        material->FresnelR0 = fresnel;
        material->Roughness = roughness;
        material->SurfaceType = surfaceType;
        material->EmissiveStrength = emissive;
        material->AlbedoBindlessIndex = albedoBindlessIndex;
        material->NumFramesDirty = gNumFrameResources;
        mMaterials[name] = std::move(material);
    };

    addMaterial("ground", XMFLOAT4(0.260f, 0.270f, 0.300f, 1.0f),
                XMFLOAT3(0.030f, 0.034f, 0.048f), 0.92f);
    addMaterial("earth", XMFLOAT4(0.190f, 0.172f, 0.128f, 1.0f),
                XMFLOAT3(0.022f, 0.020f, 0.016f), 0.95f);
    addMaterial("wood", XMFLOAT4(0.180f, 0.138f, 0.108f, 1.0f),
                XMFLOAT3(0.020f, 0.015f, 0.012f), 0.94f, 13);
    addMaterial("hill", XMFLOAT4(0.100f, 0.118f, 0.150f, 1.0f),
                XMFLOAT3(0.010f, 0.012f, 0.018f), 1.0f);
    addMaterial("stone", XMFLOAT4(0.300f, 0.305f, 0.340f, 1.0f),
                XMFLOAT3(0.045f, 0.048f, 0.062f), 0.88f, 12);
    addMaterial("enemyBone", XMFLOAT4(0.55f, 0.52f, 0.45f, 1.0f),
                XMFLOAT3(0.06f, 0.06f, 0.055f), 0.75f, 15);
    addMaterial("enemyCharge", XMFLOAT4(0.95f, 0.43f, 0.13f, 1.0f),
                XMFLOAT3(0.18f, 0.07f, 0.02f), 0.35f);
    addMaterial("decorBone", XMFLOAT4(0.34f, 0.32f, 0.28f, 1.0f),
                XMFLOAT3(0.035f, 0.035f, 0.035f), 0.9f, 15);
    addMaterial("ghostBody", XMFLOAT4(0.190f, 0.330f, 0.410f, 1.0f),
                XMFLOAT3(0.14f, 0.24f, 0.30f), 0.62f);
    addMaterial("ghostHood", XMFLOAT4(0.150f, 0.270f, 0.340f, 1.0f),
                XMFLOAT3(0.12f, 0.21f, 0.27f), 0.7f);
    addMaterial("ghostFace", XMFLOAT4(0.002f, 0.003f, 0.005f, 1.0f),
                XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f);
    addMaterial("ghostHit", XMFLOAT4(0.55f, 0.035f, 0.025f, 1.0f),
                XMFLOAT3(0.2f, 0.02f, 0.01f), 0.35f);
    addMaterial("ghostAura", XMFLOAT4(0.10f, 0.45f, 0.60f, 1.0f),
                XMFLOAT3(0.05f, 0.2f, 0.3f), 0.4f);
    addMaterial("eyeGlow", XMFLOAT4(0.60f, 0.95f, 1.0f, 1.0f),
                XMFLOAT3(1.0f, 1.0f, 1.0f), 0.2f);
    addMaterial("fireCore", XMFLOAT4(1.0f, 0.52f, 0.12f, 1.0f),
                XMFLOAT3(1.0f, 0.4f, 0.05f), 0.2f);
    addMaterial("fireHalo", XMFLOAT4(1.0f, 0.30f, 0.055f, 1.0f),
                XMFLOAT3(1.0f, 0.2f, 0.03f), 0.3f);
    addMaterial("fireTrail", XMFLOAT4(1.0f, 0.38f, 0.07f, 1.0f),
                XMFLOAT3(1.0f, 0.25f, 0.04f), 0.3f);
    // Lich ghost fire is green so it reads apart from skull fire.
    addMaterial("lichFire", XMFLOAT4(0.45f, 0.95f, 0.55f, 1.0f),
                XMFLOAT3(0.25f, 1.0f, 0.35f), 0.25f);
    addMaterial("lichHalo", XMFLOAT4(0.20f, 0.80f, 0.38f, 1.0f),
                XMFLOAT3(0.15f, 0.8f, 0.3f), 0.3f);
    addMaterial("hexZone", XMFLOAT4(0.48f, 0.16f, 0.68f, 1.0f),
                XMFLOAT3(0.35f, 0.10f, 0.55f), 0.45f);
    addMaterial("chargeGlow", XMFLOAT4(1.0f, 0.72f, 0.24f, 1.0f),
                XMFLOAT3(1.0f, 0.6f, 0.2f), 0.2f);
    addMaterial("telegraph", XMFLOAT4(0.95f, 0.16f, 0.06f, 1.0f),
                XMFLOAT3(1.0f, 0.1f, 0.03f), 0.4f);
    addMaterial("sigil", XMFLOAT4(0.24f, 0.08f, 0.38f, 1.0f),
                XMFLOAT3(0.2f, 0.05f, 0.3f), 0.5f);
    addMaterial("sky", XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f),
                XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f);
    addMaterial("playerHit", XMFLOAT4(0.60f, 0.05f, 0.03f, 1.0f),
                XMFLOAT3(0.20f, 0.02f, 0.01f), 0.35f);
    addMaterial("zombieSkin", XMFLOAT4(0.20f, 0.28f, 0.16f, 1.0f),
                XMFLOAT3(0.030f, 0.040f, 0.020f), 0.90f);
    addMaterial("zombieRag", XMFLOAT4(0.14f, 0.12f, 0.10f, 1.0f),
                XMFLOAT3(0.020f, 0.020f, 0.020f), 0.95f);
    addMaterial("zombieEye", XMFLOAT4(0.55f, 0.95f, 0.45f, 1.0f),
                XMFLOAT3(1.0f, 1.0f, 1.0f), 0.20f);
    addMaterial("soulTrail", XMFLOAT4(0.25f, 0.85f, 1.0f, 1.0f),
                XMFLOAT3(0.10f, 0.40f, 0.60f), 0.30f);
    addMaterial("soulCore", XMFLOAT4(0.55f, 0.96f, 1.0f, 1.0f),
                XMFLOAT3(0.60f, 1.0f, 1.0f), 0.20f);
    addMaterial("soulHalo", XMFLOAT4(0.16f, 0.52f, 0.95f, 1.0f),
                XMFLOAT3(0.20f, 0.55f, 1.0f), 0.30f);
    addMaterial("pylonRing", XMFLOAT4(0.25f, 0.85f, 0.95f, 1.0f),
                XMFLOAT3(0.20f, 0.80f, 1.0f), 0.40f);
    addMaterial("pylonScorch", XMFLOAT4(0.055f, 0.050f, 0.045f, 1.0f),
                XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f);
    // S4: unlit white source for additive ground glow pools (tint via FxParams.z).
    addMaterial("fxGlow", XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f),
                XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f);

    // One material per colour group of the loaded player model. S1: manifest
    // metadata (surface/emissive/tex) wins; old 5-column models keep metal.
    for (size_t i = 0; i < mPlayerParts.size(); ++i)
    {
        const TxtModelPart& part = mPlayerParts[i];
        const std::string name = "playerPart" + std::to_string(i);
        const int surface = part.SurfaceType >= 0 ? part.SurfaceType : 14;
        const float emissive = part.Emissive > 0.0f ? part.Emissive : 0.0f;
        const int texIndex = part.TextureSet.empty() ? 0 : TextureIndexFor(part.TextureSet);
        addMaterial(name, part.DiffuseAlbedo,
                    XMFLOAT3(0.05f, 0.05f, 0.05f), part.Roughness,
                    surface, emissive, texIndex);
        mPlayerPartMats.push_back(mMaterials[name].get());
    }

    // Same treatment for every Blender-authored prop and the risen.
    auto surfaceTypeFor = [](const std::string& setName) -> int
    {
        if (setName == "tree")
            return 13;
        if (setName == "fence" || setName == "lantern")
            return 14;
        if (setName == "zombie")
            return 0;
        return 12;
    };

    auto addModelMaterials = [&](const std::string& setName, PropSet& set)
    {
        const int fallbackSurface = surfaceTypeFor(setName);
        for (size_t i = 0; i < set.Parts.size(); ++i)
        {
            const TxtModelPart& part = set.Parts[i];
            const std::string name = setName + "_part" + std::to_string(i);
            const int surface = part.SurfaceType >= 0 ? part.SurfaceType : fallbackSurface;
            const float emissive = part.Emissive > 0.0f ? part.Emissive : 0.0f;
            const int texIndex = part.TextureSet.empty() ? 0 : TextureIndexFor(part.TextureSet);
            const XMFLOAT3 fresnel = emissive > 0.0f
                ? XMFLOAT3(1.0f, 1.0f, 1.0f)
                : XMFLOAT3(0.05f, 0.05f, 0.05f);
            addMaterial(name, part.DiffuseAlbedo, fresnel, part.Roughness,
                        surface, emissive, texIndex);
            set.Mats.push_back(mMaterials[name].get());
        }
    };

    for (auto& entry : mPropTypes)
        addModelMaterials(entry.first, entry.second);
    addModelMaterials("zombie", mZombieModel);

    // Warden/lich groups use material details chosen per colour group (metal
    // armour, cloth robes, bone). S1: explicit emissive metadata drives the
    // BasicLit emissive term; models without metadata keep the IsGlowPart FX
    // heuristic and stay on the FX layer.
    auto addNewEnemyMaterials = [&](const std::string& setName, PropSet& set)
    {
        for (size_t i = 0; i < set.Parts.size(); ++i)
        {
            const TxtModelPart& part = set.Parts[i];
            const std::string name = setName + "_part" + std::to_string(i);
            const bool legacyGlow = part.SurfaceType < 0 && part.Emissive <= 0.0f &&
                                    IsGlowPart(part);
            const bool emissivePart = part.Emissive > 0.0f;
            const int surface = part.SurfaceType >= 0 ? part.SurfaceType
                : (legacyGlow ? 0 : DetailSurfaceForPart(part, setName));
            const float emissive = emissivePart ? part.Emissive : 0.0f;
            const int texIndex = part.TextureSet.empty() ? 0 : TextureIndexFor(part.TextureSet);
            const XMFLOAT3 fresnel = (legacyGlow || emissivePart)
                ? XMFLOAT3(1.0f, 1.0f, 1.0f)
                : XMFLOAT3(0.05f, 0.05f, 0.05f);
            addMaterial(name, part.DiffuseAlbedo, fresnel, part.Roughness,
                        surface, emissive, texIndex);
            set.Mats.push_back(mMaterials[name].get());
        }
    };
    addNewEnemyMaterials("warden", mWardenModel);
    addNewEnemyMaterials("wardenSkinned", mWardenSkinnedModel);
    addNewEnemyMaterials("lich", mLichModel);
    addNewEnemyMaterials("boss", mBossModel);

    // Boss phase cores and its crimson fire. S4 moves the core onto BasicLit
    // self-emissive, so the phase materials carry an emissive strength too.
    const int crystalTex = TextureIndexFor("crystal_detail");
    addMaterial("bossCore1", XMFLOAT4(0.95f, 0.16f, 0.30f, 1.0f),
                XMFLOAT3(1.0f, 0.2f, 0.35f), 0.25f, 0, 2.4f, crystalTex);
    addMaterial("bossCore2", XMFLOAT4(0.80f, 0.20f, 0.95f, 1.0f),
                XMFLOAT3(0.9f, 0.25f, 1.0f), 0.25f, 0, 2.4f, crystalTex);
    addMaterial("bossCore3", XMFLOAT4(0.65f, 0.85f, 1.00f, 1.0f),
                XMFLOAT3(0.7f, 0.9f, 1.0f), 0.25f, 0, 2.4f, crystalTex);
    addMaterial("bossFire", XMFLOAT4(0.95f, 0.20f, 0.45f, 1.0f),
                XMFLOAT3(1.0f, 0.25f, 0.45f), 0.25f);
    addMaterial("bossHalo", XMFLOAT4(0.70f, 0.10f, 0.85f, 1.0f),
                XMFLOAT3(0.7f, 0.1f, 1.0f), 0.3f);
}

void LitShapesApp::BuildArena()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();

    RenderItem* ground = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ground"].get(), shapeGeo, shapeGeo->DrawArgs["grid"]);
    XMMATRIX groundWorld = XMMatrixScaling(2.4f, 1.0f, 1.6f);
    StoreWorld(ground, groundWorld);
    ground->FxType = 10;

    constexpr int pillarCount = 16;
    const bool usePillarModel = mPropTypes.count("pillar") > 0;
    for (int i = 0; i < pillarCount; ++i)
    {
        const float angle = TwoPi * (float)i / (float)pillarCount;
        const float radius = SurvivalGame::ArenaRadius + 1.3f;

        if (usePillarModel)
        {
            const bool broken = (i % 3 == 2) && mPropTypes.count("pillar_broken") > 0;
            const float scale = 1.0f + 0.05f * (float)(i % 2);
            AddModelInstance(broken ? "pillar_broken" : "pillar",
                             XMMatrixScaling(scale, scale, scale) *
                             XMMatrixRotationY(angle) *
                             XMMatrixTranslation(std::cos(angle) * radius, 0.0f,
                                                 std::sin(angle) * radius));
            AddStaticCollider(std::cos(angle) * radius, std::sin(angle) * radius,
                              mPropTuning.Pillar);
            continue;
        }

        const float sx = 0.52f + 0.14f * (float)(i % 3);
        const float sy = 1.05f + 0.22f * (float)(i % 4);
        const float sz = 0.52f + 0.10f * (float)((i + 1) % 3);

        RenderItem* pillar = AddRenderItem(
            RenderLayer::Opaque, mMaterials["stone"].get(), shapeGeo, shapeGeo->DrawArgs["cylinder"]);
        XMMATRIX world =
            XMMatrixScaling(sx, sy, sz) *
            XMMatrixRotationY(angle) *
            XMMatrixTranslation(std::cos(angle) * radius, 1.5f * sy, std::sin(angle) * radius);
        StoreWorld(pillar, world);
        AddStaticCollider(std::cos(angle) * radius, std::sin(angle) * radius,
                          mPropTuning.Pillar);
    }

    RenderItem* sigil = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["sigil"].get(), shapeGeo, shapeGeo->DrawArgs["quad"]);
    XMMATRIX sigilWorld =
        XMMatrixScaling(7.0f, 7.0f, 1.0f) *
        XMMatrixRotationX(XM_PIDIV2) *
        XMMatrixTranslation(0.0f, 0.012f, 0.0f);
    StoreWorld(sigil, sigilWorld);
    sigil->FxType = 3;
    sigil->FxParams = XMFLOAT4(0.13f, 0.63f, 0.0f, 0.0f);

    RenderItem* boundary = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["sigil"].get(), shapeGeo, shapeGeo->DrawArgs["quad"]);
    XMMATRIX boundaryWorld =
        XMMatrixScaling(43.0f, 43.0f, 1.0f) *
        XMMatrixRotationX(XM_PIDIV2) *
        XMMatrixTranslation(0.0f, 0.010f, 0.0f);
    StoreWorld(boundary, boundaryWorld);
    boundary->FxType = 3;
    boundary->FxParams = XMFLOAT4(0.10f, 0.91f, 0.0f, 0.0f);
}

void LitShapesApp::BuildGraveyard()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    SubmeshGeometry& box = shapeGeo->DrawArgs["box"];
    SubmeshGeometry& sphere = shapeGeo->DrawArgs["sphere"];
    SubmeshGeometry& cylinder = shapeGeo->DrawArgs["cylinder"];
    SubmeshGeometry& grid = shapeGeo->DrawArgs["grid"];

    Material* stone = mMaterials["stone"].get();
    Material* earth = mMaterials["earth"].get();
    Material* wood = mMaterials["wood"].get();
    Material* hill = mMaterials["hill"].get();

    // Outside the ritual ring the arena becomes open graveyard soil.
    RenderItem* soil = AddRenderItem(RenderLayer::Opaque, earth, shapeGeo, grid);
    StoreWorld(soil, XMMatrixScaling(16.0f, 1.0f, 16.0f) * XMMatrixTranslation(0.0f, -0.03f, 0.0f));
    soil->FxType = 11;

    std::mt19937 rng(20261120u);
    auto randomRange = [&rng](float a, float b)
    {
        std::uniform_real_distribution<float> dist(a, b);
        return dist(rng);
    };

    std::vector<XMFLOAT2> used;
    auto pickSpot = [&](float minRadius, float maxRadius, float minSpacing = 2.5f) -> XMFLOAT2
    {
        // Fixed seed plus rejection sampling keeps the layout stable between runs
        // while avoiding overlapping props.
        for (int attempt = 0; attempt < 24; ++attempt)
        {
            const float angle = randomRange(0.0f, TwoPi);
            const float radius = randomRange(minRadius, maxRadius);
            const XMFLOAT2 spot(std::cos(angle) * radius, std::sin(angle) * radius);

            bool blocked = false;
            for (const XMFLOAT2& other : used)
            {
                const float dx = spot.x - other.x;
                const float dz = spot.y - other.y;
                if (dx * dx + dz * dz < minSpacing * minSpacing)
                {
                    blocked = true;
                    break;
                }
            }

            if (!blocked)
            {
                used.push_back(spot);
                return spot;
            }
        }

        const float angle = randomRange(0.0f, TwoPi);
        const float radius = randomRange(minRadius, maxRadius);
        const XMFLOAT2 spot(std::cos(angle) * radius, std::sin(angle) * radius);
        used.push_back(spot);
        return spot;
    };

    auto placeProp = [&](const char* type, const XMFLOAT2& spot, float yaw,
                         float scale, float lean) -> bool
    {
        const XMMATRIX world =
            XMMatrixScaling(scale, scale, scale) *
            XMMatrixRotationZ(lean) *
            XMMatrixRotationY(yaw) *
            XMMatrixTranslation(spot.x, 0.0f, spot.y);
        return AddModelInstance(type, world);
    };

    // Crypts go in first: they are the widest pieces and need clear ground.
    for (int i = 0; i < 3; ++i)
    {
        const XMFLOAT2 spot = pickSpot(30.0f, 55.0f, 7.0f);
        if (placeProp("crypt", spot, randomRange(0.0f, TwoPi), randomRange(0.9f, 1.1f), 0.0f))
            AddStaticCollider(spot.x, spot.y, mPropTuning.Crypt);
    }

    // Dead trees, falling back to the old trunk-and-branch build if the model
    // is missing.
    constexpr int treeCount = 10;
    for (int i = 0; i < treeCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(26.0f, 62.0f, 4.0f);
        if (placeProp("tree", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.8f, 1.3f), randomRange(-0.04f, 0.04f)))
        {
            AddStaticCollider(spot.x, spot.y, mPropTuning.Tree);
            continue;
        }

        const float height = randomRange(3.0f, 5.0f);
        const float trunkRadius = randomRange(0.16f, 0.22f);

        RenderItem* trunk = AddRenderItem(RenderLayer::Opaque, wood, shapeGeo, cylinder);
        StoreWorld(trunk, XMMatrixScaling(trunkRadius, height / 3.0f, trunkRadius) *
                          XMMatrixTranslation(spot.x, height * 0.5f, spot.y));

        constexpr int branchCount = 3;
        for (int b = 0; b < branchCount; ++b)
        {
            const float branchYaw = randomRange(0.0f, TwoPi);
            const float branchPitch = randomRange(0.55f, 1.05f);
            const float branchLength = randomRange(0.9f, 1.6f);
            const float attachHeight = height * randomRange(0.55f, 0.9f);

            RenderItem* branch = AddRenderItem(RenderLayer::Opaque, wood, shapeGeo, cylinder);
            XMMATRIX world =
                XMMatrixScaling(0.05f, branchLength / 3.0f, 0.05f) *
                XMMatrixTranslation(0.0f, branchLength * 0.5f, 0.0f) *
                XMMatrixRotationX(branchPitch) *
                XMMatrixRotationY(branchYaw) *
                XMMatrixTranslation(spot.x, attachHeight, spot.y);
            StoreWorld(branch, world);
        }
        AddStaticCollider(spot.x, spot.y, mPropTuning.Tree);
    }

    // Headstones: two silhouettes, some leaning with age.
    constexpr int headstoneCount = 36;
    for (int i = 0; i < headstoneCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 68.0f);
        const char* type = (i % 2 == 0) ? "headstone_a" : "headstone_b";
        if (placeProp(type, spot, randomRange(0.0f, TwoPi),
                      randomRange(0.85f, 1.20f), randomRange(-0.08f, 0.08f)))
        {
            AddStaticCollider(spot.x, spot.y, mPropTuning.Headstone);
            continue;
        }

        const float w = randomRange(0.50f, 0.80f);
        const float h = randomRange(0.80f, 1.40f);
        RenderItem* stoneItem = AddRenderItem(RenderLayer::Opaque, stone, shapeGeo, box);
        StoreWorld(stoneItem, XMMatrixScaling(w, h, 0.15f) *
                              XMMatrixRotationZ(randomRange(-0.10f, 0.10f)) *
                              XMMatrixRotationY(randomRange(0.0f, TwoPi)) *
                              XMMatrixTranslation(spot.x, h * 0.5f, spot.y));
        AddStaticCollider(spot.x, spot.y, mPropTuning.Headstone);
    }

    // Celtic crosses.
    constexpr int crossCount = 8;
    for (int i = 0; i < crossCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(25.0f, 60.0f);
        if (placeProp("cross", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.9f, 1.15f), randomRange(-0.03f, 0.03f)))
        {
            AddStaticCollider(spot.x, spot.y, mPropTuning.Cross);
            continue;
        }

        const float yaw = randomRange(0.0f, TwoPi);
        const float height = randomRange(1.5f, 2.1f);
        RenderItem* post = AddRenderItem(RenderLayer::Opaque, wood, shapeGeo, box);
        StoreWorld(post, XMMatrixScaling(0.12f, height, 0.12f) *
                         XMMatrixRotationY(yaw) *
                         XMMatrixTranslation(spot.x, height * 0.5f, spot.y));
        RenderItem* bar = AddRenderItem(RenderLayer::Opaque, wood, shapeGeo, box);
        StoreWorld(bar, XMMatrixScaling(0.80f, 0.12f, 0.10f) *
                         XMMatrixRotationY(yaw) *
                         XMMatrixTranslation(spot.x, height * 0.72f, spot.y));
        AddStaticCollider(spot.x, spot.y, mPropTuning.Cross);
    }

    // Iron fences, obelisks and stone lanterns fill the close ring.
    for (int i = 0; i < 8; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 46.0f, 3.5f);
        if (placeProp("fence", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.9f, 1.1f), randomRange(-0.03f, 0.03f)))
            AddStaticCollider(spot.x, spot.y, mPropTuning.Fence);
    }

    for (int i = 0; i < 5; ++i)
    {
        const XMFLOAT2 spot = pickSpot(25.0f, 50.0f, 4.0f);
        if (placeProp("obelisk", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.85f, 1.15f), randomRange(-0.06f, 0.06f)))
            AddStaticCollider(spot.x, spot.y, mPropTuning.Obelisk);
    }

    mLanternPositions.clear();
    mLanternGlows.clear();
    for (int i = 0; i < 6; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 40.0f, 3.0f);
        if (placeProp("lantern", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.9f, 1.1f), 0.0f))
        {
            AddStaticCollider(spot.x, spot.y, mPropTuning.Lantern);
            mLanternPositions.push_back(spot);
            // S4: soft additive warm pool on the ground under each lantern.
            RenderItem* glow = AddRenderItem(RenderLayer::FxAdditive,
                mMaterials["fxGlow"].get(), shapeGeo, shapeGeo->DrawArgs["quad"], true);
            glow->FxType = 13;
            glow->FxParams = XMFLOAT4(0.20f, 0.13f * (float)mLanternGlows.size(),
                                      0.0f, 0.0f);
            mLanternGlows.push_back(glow);
        }
    }

    // Grave mounds.
    constexpr int moundCount = 10;
    for (int i = 0; i < moundCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 58.0f);
        RenderItem* mound = AddRenderItem(RenderLayer::Opaque, earth, shapeGeo, sphere);
        const float sx = randomRange(0.9f, 1.5f);
        const float sz = randomRange(0.7f, 1.1f);
        StoreWorld(mound, XMMatrixScaling(sx, randomRange(0.22f, 0.34f), sz) *
                          XMMatrixRotationY(randomRange(0.0f, TwoPi)) *
                          XMMatrixTranslation(spot.x, 0.02f, spot.y));
    }

    // Distant hills close the horizon; the fog eats most of them anyway.
    constexpr int hillCount = 6;
    for (int i = 0; i < hillCount; ++i)
    {
        const float angle = TwoPi * (float)i / (float)hillCount + 0.4f;
        const float radius = randomRange(130.0f, 170.0f);
        RenderItem* hillItem = AddRenderItem(RenderLayer::Opaque, hill, shapeGeo, sphere);
        StoreWorld(hillItem, XMMatrixScaling(randomRange(26.0f, 38.0f), randomRange(6.0f, 10.0f),
                                            randomRange(26.0f, 38.0f)) *
                             XMMatrixTranslation(std::cos(angle) * radius, -1.0f, std::sin(angle) * radius));
    }

    // Decorative skulls now litter the graves instead of ringing the arena.
    const uint32_t decorMaterial = (uint32_t)mMaterials["decorBone"]->MatIndex;
    constexpr int decorCount = 12;
    for (int i = 0; i < decorCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 44.0f);
        const float scale = randomRange(0.10f, 0.16f);

        XMMATRIX world =
            XMMatrixScaling(scale, scale, scale) *
            XMMatrixRotationY(randomRange(0.0f, TwoPi)) *
            XMMatrixTranslation(spot.x, 0.0f, spot.y);

        InstanceData data = {};
        XMStoreFloat4x4(&data.World, XMMatrixTranspose(world));
        XMStoreFloat4x4(&data.TexTransform, XMMatrixTranspose(XMMatrixIdentity()));
        data.MaterialIndex = decorMaterial;
        data.CubeMapIndex = 0;
        data.Alpha = 1.0f;
        mDecorSkullInstances.push_back(data);
    }
}

void LitShapesApp::BuildSkyDome()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();

    mSkyDome = AddRenderItem(
        RenderLayer::Sky, mMaterials["sky"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mSkyDome->FxType = 7;
}

void LitShapesApp::BuildPylons()
{
    GeneratePylonSpots(20261202u);

    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    Material* stone = mMaterials["stone"].get();
    Material* crystalMat = mMaterials["eyeGlow"].get();
    Material* ringMat = mMaterials["pylonRing"].get();
    Material* scorchMat = mMaterials["pylonScorch"].get();

    bool useModel = false;
    auto modelIt = mPropTypes.find("ritual_pylon");
    if (modelIt != mPropTypes.end())
    {
        PropSet& set = modelIt->second;
        useModel = !set.Parts.empty() && set.Parts.size() == set.Mats.size();
    }

    for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
    {
        PylonActor& actor = mPylonActors[(size_t)i];
        const float px = mPylonSpots[(size_t)i].X;
        const float pz = mPylonSpots[(size_t)i].Z;

        actor.Parts.clear();
        actor.PartLocals.clear();

        if (useModel)
        {
            PropSet& set = modelIt->second;
            for (size_t p = 0; p < set.Parts.size(); ++p)
            {
                MeshGeometry* geo = set.Parts[p].Geometry.get();
                RenderItem* item = AddRenderItem(
                    RenderLayer::Opaque, set.Mats[p], geo, geo->DrawArgs["model"], false);
                actor.Parts.push_back(item);
                actor.PartLocals.push_back(XMMatrixIdentity());
            }
        }
        else
        {
            // Primitive fallback keeps the objectives readable if the Blender
            // model is missing from bin/Models/props.
            RenderItem* base = AddRenderItem(RenderLayer::Opaque, stone, shapeGeo,
                                             shapeGeo->DrawArgs["box"], false);
            actor.Parts.push_back(base);
            actor.PartLocals.push_back(XMMatrixScaling(1.45f, 0.30f, 1.45f) *
                                       XMMatrixTranslation(0.0f, 0.15f, 0.0f));

            RenderItem* shaft = AddRenderItem(RenderLayer::Opaque, stone, shapeGeo,
                                              shapeGeo->DrawArgs["cylinder"], false);
            actor.Parts.push_back(shaft);
            actor.PartLocals.push_back(XMMatrixScaling(0.34f, 0.85f, 0.34f) *
                                       XMMatrixTranslation(0.0f, 1.55f, 0.0f));

            RenderItem* spire = AddRenderItem(RenderLayer::Opaque, crystalMat, shapeGeo,
                                              shapeGeo->DrawArgs["box"], false);
            actor.Parts.push_back(spire);
            actor.PartLocals.push_back(XMMatrixScaling(0.36f, 0.95f, 0.36f) *
                                       XMMatrixTranslation(0.0f, 2.95f, 0.0f));
        }

        for (size_t p = 0; p < actor.Parts.size(); ++p)
            StoreWorld(actor.Parts[p], actor.PartLocals[p] * XMMatrixTranslation(px, 0.0f, pz));

        actor.Crystal = AddRenderItem(RenderLayer::FxOpaque, crystalMat, shapeGeo,
                                      shapeGeo->DrawArgs["sphere"], false);
        actor.Crystal->FxType = 5;
        actor.Crystal->FxParams = XMFLOAT4(2.2f, 0.13f * (float)i, 0.0f, 0.0f);

        actor.Ring = AddRenderItem(RenderLayer::FxAdditive, ringMat, shapeGeo,
                                   shapeGeo->DrawArgs["quad"], false);
        actor.Ring->FxType = 3;
        actor.Ring->FxParams = XMFLOAT4(0.55f, 0.21f * (float)i, 1.0f, 0.0f);

        actor.Scorch = AddRenderItem(RenderLayer::Opaque, scorchMat, shapeGeo,
                                     shapeGeo->DrawArgs["quad"], false);
        actor.ScorchLocal = XMMatrixScaling(2.6f, 2.6f, 1.0f) *
                            XMMatrixRotationX(XM_PIDIV2) *
                            XMMatrixTranslation(0.0f, 0.016f, 0.0f);
        StoreWorld(actor.Scorch, actor.ScorchLocal * XMMatrixTranslation(px, 0.0f, pz));

        // S4: soft cyan pool of light on the ground under each living pylon.
        actor.GroundGlow = AddRenderItem(RenderLayer::FxAdditive, mMaterials["fxGlow"].get(),
                                         shapeGeo, shapeGeo->DrawArgs["quad"], false);
        actor.GroundGlow->FxType = 13;
        actor.GroundGlow->FxParams = XMFLOAT4(0.25f, 0.17f * (float)i, 1.0f, 0.0f);
        StoreWorld(actor.GroundGlow, XMMatrixScaling(7.0f, 7.0f, 1.0f) *
                                      XMMatrixRotationX(XM_PIDIV2) *
                                      XMMatrixTranslation(px, 0.021f, pz));
    }
}

void LitShapesApp::GeneratePylonSpots(uint32_t seed)
{
    mPylonSpots.clear();

    std::mt19937 rng(seed);
    auto randomRange = [&rng](float a, float b)
    {
        std::uniform_real_distribution<float> dist(a, b);
        return dist(rng);
    };

    auto clearOfColliders = [&](float x, float z, float clearance)
    {
        for (const SurvivalGame::CircleCollider& collider : mStaticColliders)
        {
            const float dx = x - collider.X;
            const float dz = z - collider.Z;
            const float minDist = collider.R + clearance;
            if (dx * dx + dz * dz < minDist * minDist)
                return false;
        }
        return true;
    };

    auto farFromOtherPylons = [&](float x, float z)
    {
        for (const SurvivalGame::PylonSpot& spot : mPylonSpots)
        {
            const float dx = x - spot.X;
            const float dz = z - spot.Z;
            if (dx * dx + dz * dz < 20.0f * 20.0f)
                return false;
        }
        return true;
    };

    for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
    {
        float bestX = 0.0f;
        float bestZ = 0.0f;
        bool found = false;

        for (int attempt = 0; attempt < 96; ++attempt)
        {
            const float angle = randomRange(0.0f, TwoPi);
            const float radius = randomRange(32.0f, 58.0f);
            const float x = std::cos(angle) * radius;
            const float z = std::sin(angle) * radius;

            if (!farFromOtherPylons(x, z) || !clearOfColliders(x, z, 4.0f))
                continue;

            bestX = x;
            bestZ = z;
            found = true;
            break;
        }

        if (!found)
        {
            // Deterministic fallback: a wide golden-angle ring guarantees six
            // valid, well-spaced spots even if rejection sampling gets unlucky.
            const float angle = TwoPi * (float)i / (float)SurvivalGame::MaxPylons + 0.37f;
            const float radius = 44.0f + 2.0f * (float)(i % 3);
            bestX = std::cos(angle) * radius;
            bestZ = std::sin(angle) * radius;

            for (int pass = 0; pass < 8; ++pass)
            {
                for (const SurvivalGame::CircleCollider& collider : mStaticColliders)
                {
                    float dx = bestX - collider.X;
                    float dz = bestZ - collider.Z;
                    float dist = std::sqrt(dx * dx + dz * dz);
                    const float minDist = collider.R + 4.0f;
                    if (dist >= minDist)
                        continue;
                    if (dist < 1e-4f)
                    {
                        dx = 1.0f;
                        dz = 0.0f;
                        dist = 1.0f;
                    }
                    bestX = collider.X + dx / dist * minDist;
                    bestZ = collider.Z + dz / dist * minDist;
                }
            }
        }

        mPylonSpots.push_back({ bestX, bestZ });
    }
}

void LitShapesApp::RepositionPylons(uint32_t seed)
{
    // The graveyard itself keeps its fixed layout (and colliders); only the
    // ritual pylons move per run.
    GeneratePylonSpots(seed);
    mGame.SetPylonSpots(mPylonSpots);

    for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
    {
        PylonActor& actor = mPylonActors[(size_t)i];
        const float px = mPylonSpots[(size_t)i].X;
        const float pz = mPylonSpots[(size_t)i].Z;
        const XMMATRIX origin = XMMatrixTranslation(px, 0.0f, pz);

        for (size_t p = 0; p < actor.Parts.size() && p < actor.PartLocals.size(); ++p)
            StoreWorld(actor.Parts[p], actor.PartLocals[p] * origin);

        if (actor.Scorch != nullptr)
            StoreWorld(actor.Scorch, actor.ScorchLocal * origin);
    }
}

bool LitShapesApp::AddModelInstance(const std::string& type, const XMMATRIX& world)
{
    auto it = mPropTypes.find(type);
    if (it == mPropTypes.end() || it->second.Mats.size() != it->second.Parts.size())
        return false;

    for (size_t i = 0; i < it->second.Parts.size(); ++i)
    {
        MeshGeometry* geo = it->second.Parts[i].Geometry.get();
        RenderItem* item = AddRenderItem(RenderLayer::Opaque, it->second.Mats[i], geo,
                                         geo->DrawArgs["model"]);
        StoreWorld(item, world);
    }
    return true;
}

void LitShapesApp::AddStaticCollider(float x, float z, float radius)
{
    mStaticColliders.push_back({ x, z, radius });
}
