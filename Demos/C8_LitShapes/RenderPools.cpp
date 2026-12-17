#include "LitShapesApp.h"
#include "AppInternal.h"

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

RenderItem* LitShapesApp::AddRenderItem(RenderLayer layer, Material* mat, MeshGeometry* geo,
                                       SubmeshGeometry& drawArgs, bool visible)
{
    auto ritem = std::make_unique<RenderItem>();
    ritem->Mat = mat;
    ritem->Geo = geo;
    ritem->PrimitiveType = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    ritem->IndexCount = drawArgs.IndexCount;
    ritem->StartIndexLocation = drawArgs.StartIndexLocation;
    ritem->BaseVertexLocation = drawArgs.BaseVertexLocation;
    ritem->BoundsCenter = drawArgs.Bounds.Center;
    ritem->BoundsExtents = drawArgs.Bounds.Extents;
    // S4: only lit opaque meshes with valid bounds take part in CPU culling.
    ritem->Cullable = layer == RenderLayer::Opaque &&
        (drawArgs.Bounds.Extents.x > 0.0f || drawArgs.Bounds.Extents.y > 0.0f ||
         drawArgs.Bounds.Extents.z > 0.0f);
    ritem->Visible = visible;
    ritem->FxType = mat != nullptr ? (uint32_t)mat->SurfaceType : 0;
    // S1: BasicLit self-emissive strength travels through FxParams.x; non-
    // emissive materials must not keep the default 1.0 value.
    if (mat != nullptr)
        ritem->FxParams.x = mat->EmissiveStrength;

    RenderItem* result = ritem.get();
    mAllRitems.push_back(std::move(ritem));
    mRitemLayer[(int)layer].push_back(result);
    return result;
}

void LitShapesApp::DrawRenderItems(ID3D12GraphicsCommandList* cmdList,
                                  const std::vector<RenderItem*>& ritems,
                                  bool shadowPass)
{
    const XMMATRIX cullViewProj = shadowPass
        ? XMLoadFloat4x4(&mShadowViewProj)
        : XMMatrixMultiply(XMLoadFloat4x4(&mView), XMLoadFloat4x4(&mProj));

    for (RenderItem* ri : ritems)
    {
        if (!ri->Visible)
            continue;

        // S4: conservative CPU frustum culling; both the main camera and the
        // shadow pass use their own view-projection.
        if (ri->Cullable &&
            AabbOutsideClip(ri->BoundsCenter, ri->BoundsExtents,
                            XMLoadFloat4x4(&ri->World), cullViewProj))
        {
            continue;
        }

        cmdList->IASetVertexBuffers(0, 1, &ri->Geo->VertexBufferView());
        cmdList->IASetIndexBuffer(&ri->Geo->IndexBufferView());
        cmdList->IASetPrimitiveTopology(ri->PrimitiveType);
        cmdList->SetGraphicsRootConstantBufferView(
            GFX_ROOT_ARG_OBJECT_CBV, ri->MemHandleToObjectCB.GpuAddress());
        // S3: bind the actor's bone palette right before its skinned draw.
        if (ri->UsesBones)
        {
            cmdList->SetGraphicsRootConstantBufferView(
                GFX_ROOT_ARG_BONES_CBV, ri->MemHandleToBonesCB.GpuAddress());
        }
        cmdList->DrawIndexedInstanced(
            ri->IndexCount, 1, ri->StartIndexLocation, ri->BaseVertexLocation, 0);

        // S0: read-only draw statistics (main + shadow passes both call here).
        ++mStatDrawCalls;
        ++mStatVisibleItems;
        mStatTriangles += (uint64_t)(ri->IndexCount / 3);
    }
}

void LitShapesApp::DrawSkullInstances(ID3D12GraphicsCommandList* cmdList)
{
    if (mSkullInstances.empty())
        return;

    MeshGeometry* geo = mGeometries["skullGeo"].get();
    SubmeshGeometry& drawArgs = geo->DrawArgs["skull"];

    // Instanced draws still need a valid object CB: the pixel shader reads the
    // material-detail flags from it. The per-instance material comes from the
    // instance buffer instead.
    PerObjectCB constants = {};
    constants.gWorld = MathHelper::Identity4x4();
    constants.gTexTransform = MathHelper::Identity4x4();
    constants.gMaterialIndex = 0;
    constants.gMiscUint4 = XMUINT4(15, mProceduralMaterials ? 1u : 0u, 0, 0);
    constants.gMiscFloat4 = XMFLOAT4(1.0f, 0.0f, 0.0f, 0.0f);
    auto handle = mLinearAllocator->AllocateConstant(constants);

    cmdList->IASetVertexBuffers(0, 1, &geo->VertexBufferView());
    cmdList->IASetIndexBuffer(&geo->IndexBufferView());
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->SetGraphicsRootConstantBufferView(
        GFX_ROOT_ARG_OBJECT_CBV, handle.GpuAddress());
    cmdList->DrawIndexedInstanced(
        drawArgs.IndexCount, (UINT)mSkullInstances.size(),
        drawArgs.StartIndexLocation, drawArgs.BaseVertexLocation, 0);

    // S0: one instanced draw; triangles scale with the instance count.
    ++mStatDrawCalls;
    ++mStatVisibleItems;
    mStatTriangles += (uint64_t)(drawArgs.IndexCount / 3) *
                      (uint64_t)mSkullInstances.size();
}

void LitShapesApp::BuildSkullInstances()
{
    mSkullInstances.clear();

    const uint32_t boneMaterial = (uint32_t)mMaterials["enemyBone"]->MatIndex;
    const uint32_t chargeMaterial = (uint32_t)mMaterials["enemyCharge"]->MatIndex;
    // Skulls turn faint phantoms in daylight and solid at night.
    const float skullAlpha = 1.0f - 0.65f * Clampf(mGame.GetDaylightFactor(), 0.0f, 1.0f);

    auto appendInstance = [&](const XMMATRIX& world, uint32_t materialIndex, float alpha)
    {
        if (mSkullInstances.size() >= MaxSkullInstances)
            return;

        InstanceData data = {};
        XMStoreFloat4x4(&data.World, XMMatrixTranspose(world));
        XMStoreFloat4x4(&data.TexTransform, XMMatrixTranspose(XMMatrixIdentity()));
        data.MaterialIndex = materialIndex;
        data.CubeMapIndex = 0;
        data.Alpha = alpha;
        mSkullInstances.push_back(data);
    };

    for (int i = 0; i < mGame.GetActiveEnemyCount(); ++i)
    {
        const SurvivalGame::Enemy enemy = mGame.GetEnemyRender(i);
        if (!enemy.Active)
            continue;

        float spawnScale = 1.0f;
        if (enemy.Phase == SurvivalGame::EnemyPhase::Spawning)
            spawnScale = SmoothStep01(enemy.SpawnTimer / 1.5f);

        const float scale = std::max(0.008f, 0.24f * spawnScale);
        const float bob = 0.07f * std::sin(mVisualTime * 2.5f + (float)i * 1.7f);
        const float height = 0.25f + 0.5f * spawnScale + bob;

        XMMATRIX world =
            XMMatrixScaling(scale, scale, scale) *
            XMMatrixRotationY(enemy.Yaw) *
            XMMatrixTranslation(enemy.X, height, enemy.Z);

        const uint32_t material =
            enemy.Phase == SurvivalGame::EnemyPhase::Windup ? chargeMaterial : boneMaterial;
        const float hitAlpha = enemy.HitFlash > 0.0f ? 0.60f : 1.0f;
        appendInstance(world, material, skullAlpha * hitAlpha);
    }

    for (const InstanceData& decor : mDecorSkullInstances)
    {
        if (mSkullInstances.size() >= MaxSkullInstances)
            break;
        mSkullInstances.push_back(decor);
    }
}

void LitShapesApp::BuildZombies()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    mZombieActors.clear();
    mZombieActors.resize(SurvivalGame::MaxZombies);

    mUseZombieModel = !mZombieModel.Parts.empty() &&
        mZombieModel.Mats.size() == mZombieModel.Parts.size();

    for (int i = 0; i < SurvivalGame::MaxZombies; ++i)
    {
        ZombieActor& actor = mZombieActors[(size_t)i];

        if (mUseZombieModel)
        {
            for (size_t p = 0; p < mZombieModel.Parts.size(); ++p)
            {
                MeshGeometry* geo = mZombieModel.Parts[p].Geometry.get();
                RenderItem* item = AddRenderItem(RenderLayer::Opaque, mZombieModel.Mats[p],
                                                 geo, geo->DrawArgs["model"], false);
                actor.Parts.push_back(item);
            }
        }
        else
        {
            // Primitive stand-in keeps the risen visible if the model is missing.
            Material* skin = mMaterials["zombieSkin"].get();
            Material* rag = mMaterials["zombieRag"].get();
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, skin, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, skin, shapeGeo,
                                                shapeGeo->DrawArgs["sphere"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, rag, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, rag, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
        }

        for (int e = 0; e < 2; ++e)
        {
            actor.Eyes[e] = AddRenderItem(RenderLayer::FxOpaque, mMaterials["zombieEye"].get(),
                                          shapeGeo, shapeGeo->DrawArgs["sphere"], false);
            actor.Eyes[e]->FxType = 5;
            actor.Eyes[e]->FxParams = XMFLOAT4(2.2f, 0.27f + 0.43f * (float)e, 0.0f, 0.0f);
        }
    }
}

void LitShapesApp::BuildWardens()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    mWardenActors.clear();
    mWardenActors.resize(SurvivalGame::MaxWardens);

    // S3 fallback chain: skinned warden -> static Models/warden -> primitives.
    mUseSkinnedWarden = mUseSkinnedWarden && !mWardenSkinnedModel.Parts.empty() &&
        mWardenSkinnedModel.Mats.size() == mWardenSkinnedModel.Parts.size();
    mUseWardenModel = !mUseSkinnedWarden && !mWardenModel.Parts.empty() &&
        mWardenModel.Mats.size() == mWardenModel.Parts.size();

    for (int i = 0; i < SurvivalGame::MaxWardens; ++i)
    {
        ModelActor& actor = mWardenActors[(size_t)i];

        if (mUseSkinnedWarden)
        {
            for (size_t p = 0; p < mWardenSkinnedModel.Parts.size(); ++p)
            {
                MeshGeometry* geo = mWardenSkinnedModel.Parts[p].Geometry.get();
                RenderItem* item = AddRenderItem(
                    RenderLayer::Skinned, mWardenSkinnedModel.Mats[p],
                    geo, geo->DrawArgs["model"], false);
                actor.Parts.push_back(item);
            }
            // The skinned model carries emissive rune/eye groups; no FX eyes.
            continue;
        }

        if (mUseWardenModel)
        {
            for (size_t p = 0; p < mWardenModel.Parts.size(); ++p)
            {
                const TxtModelPart& part = mWardenModel.Parts[p];
                MeshGeometry* geo = part.Geometry.get();
                // S1/S4: explicit emissive metadata stays on the lit layer;
                // legacy models keep the IsGlowPart FX heuristic.
                const bool legacyGlow = part.SurfaceType < 0 && part.Emissive <= 0.0f &&
                                        IsGlowPart(part);
                RenderItem* item = AddRenderItem(
                    legacyGlow ? RenderLayer::FxOpaque : RenderLayer::Opaque,
                    mWardenModel.Mats[p], geo, geo->DrawArgs["model"], false);
                if (legacyGlow)
                {
                    item->FxType = 5;
                    item->FxParams = XMFLOAT4(1.8f, 0.33f * (float)p, 0.0f, 0.0f);
                }
                actor.Parts.push_back(item);
            }
        }
        else
        {
            // Primitive stand-in keeps the elite visible if the model is missing.
            Material* bone = mMaterials["enemyBone"].get();
            Material* metal = mMaterials["stone"].get();
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, metal, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, metal, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
        }

        for (int e = 0; e < 2; ++e)
        {
            actor.Eyes[e] = AddRenderItem(RenderLayer::FxOpaque, mMaterials["chargeGlow"].get(),
                                          shapeGeo, shapeGeo->DrawArgs["sphere"], false);
            actor.Eyes[e]->FxType = 5;
            actor.Eyes[e]->FxParams = XMFLOAT4(2.5f, 0.61f + 0.07f * (float)e, 0.0f, 0.0f);
        }
    }
}

void LitShapesApp::BuildLiches()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    mLichActors.clear();
    mLichActors.resize(SurvivalGame::MaxLiches);

    mUseLichModel = !mLichModel.Parts.empty() &&
        mLichModel.Mats.size() == mLichModel.Parts.size();

    for (int i = 0; i < SurvivalGame::MaxLiches; ++i)
    {
        ModelActor& actor = mLichActors[(size_t)i];

        if (mUseLichModel)
        {
            for (size_t p = 0; p < mLichModel.Parts.size(); ++p)
            {
                const TxtModelPart& part = mLichModel.Parts[p];
                MeshGeometry* geo = part.Geometry.get();
                const bool legacyGlow = part.SurfaceType < 0 && part.Emissive <= 0.0f &&
                                        IsGlowPart(part);
                RenderItem* item = AddRenderItem(
                    legacyGlow ? RenderLayer::FxOpaque : RenderLayer::Opaque,
                    mLichModel.Mats[p], geo, geo->DrawArgs["model"], false);
                if (legacyGlow)
                {
                    item->FxType = 5;
                    item->FxParams = XMFLOAT4(1.6f, 0.47f * (float)p, 0.0f, 0.0f);
                }
                actor.Parts.push_back(item);
            }
        }
        else
        {
            Material* robe = mMaterials["ghostBody"].get();
            Material* dark = mMaterials["ghostHood"].get();
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, robe, shapeGeo,
                                                shapeGeo->DrawArgs["cylinder"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, dark, shapeGeo,
                                                shapeGeo->DrawArgs["sphere"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, dark, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, robe, shapeGeo,
                                                shapeGeo->DrawArgs["sphere"], false));
        }

        for (int e = 0; e < 2; ++e)
        {
            actor.Eyes[e] = AddRenderItem(RenderLayer::FxOpaque, mMaterials["zombieEye"].get(),
                                          shapeGeo, shapeGeo->DrawArgs["sphere"], false);
            actor.Eyes[e]->FxType = 5;
            actor.Eyes[e]->FxParams = XMFLOAT4(2.0f, 0.71f + 0.09f * (float)e, 0.0f, 0.0f);
        }
    }
}

void LitShapesApp::BuildBoss()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    mBossActor = {};
    mBossCoreParts.clear();

    mUseBossModel = !mBossModel.Parts.empty() &&
        mBossModel.Mats.size() == mBossModel.Parts.size();

    if (mUseBossModel)
    {
        for (size_t p = 0; p < mBossModel.Parts.size(); ++p)
        {
            const TxtModelPart& part = mBossModel.Parts[p];
            MeshGeometry* geo = part.Geometry.get();
            const bool legacyGlow = part.SurfaceType < 0 && part.Emissive <= 0.0f &&
                                    IsGlowPart(part);
            const bool emissivePart = part.Emissive > 0.0f;
            RenderItem* item = AddRenderItem(
                legacyGlow ? RenderLayer::FxOpaque : RenderLayer::Opaque,
                legacyGlow ? mMaterials["bossCore1"].get() : mBossModel.Mats[p],
                geo, geo->DrawArgs["model"], false);
            if (legacyGlow)
            {
                item->FxType = 5;
                item->FxParams = XMFLOAT4(1.9f, 0.43f * (float)p, 0.0f, 0.0f);
                mBossCoreParts.push_back(item);
            }
            else if (emissivePart)
            {
                // S4: metadata emissive core stays lit (BasicLit self-emissive)
                // and still swaps phase materials in UpdateBossVisuals.
                mBossCoreParts.push_back(item);
            }
            mBossActor.Parts.push_back(item);
        }
    }
    else
    {
        Material* bone = mMaterials["enemyBone"].get();
        Material* metal = mMaterials["stone"].get();
        mBossActor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                 shapeGeo->DrawArgs["box"], false));
        mBossActor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                 shapeGeo->DrawArgs["box"], false));
        mBossActor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, metal, shapeGeo,
                                                 shapeGeo->DrawArgs["box"], false));
        mBossActor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                 shapeGeo->DrawArgs["box"], false));
        RenderItem* core = AddRenderItem(RenderLayer::FxOpaque,
                                         mMaterials["bossCore1"].get(), shapeGeo,
                                         shapeGeo->DrawArgs["sphere"], false);
        core->FxType = 5;
        core->FxParams = XMFLOAT4(2.0f, 0.37f, 0.0f, 0.0f);
        mBossCoreParts.push_back(core);
        mBossActor.Parts.push_back(core);
    }

    for (int e = 0; e < 2; ++e)
    {
        mBossActor.Eyes[e] = AddRenderItem(RenderLayer::FxOpaque,
                                           mMaterials["bossCore1"].get(), shapeGeo,
                                           shapeGeo->DrawArgs["sphere"], false);
        mBossActor.Eyes[e]->FxType = 5;
        mBossActor.Eyes[e]->FxParams = XMFLOAT4(2.6f, 0.57f + 0.07f * (float)e, 0.0f, 0.0f);
    }
}

void LitShapesApp::BuildPlayerAvatar()
{
    if (!mPlayerParts.empty())
    {
        // Skinned parts go to their own layer/PSO; the legacy static knight
        // stays on the opaque layer as a fallback.
        mUseKnightModel = !mUseSkinnedPlayer;
        const RenderLayer layer = mUseSkinnedPlayer ? RenderLayer::Skinned : RenderLayer::Opaque;
        for (size_t i = 0; i < mPlayerParts.size(); ++i)
        {
            MeshGeometry* geo = mPlayerParts[i].Geometry.get();
            RenderItem* item = AddRenderItem(
                layer, mPlayerPartMats[i], geo, geo->DrawArgs["model"]);
            mPlayerPartItems.push_back(item);
        }
    }

    BuildPlayerGhost();

    if (mUseKnightModel || mUseSkinnedPlayer)
    {
        // The knight replaces the assembled ghost; only its soul flame remains.
        RenderItem* ghostParts[] = {
            mGhostBody, mGhostHood, mGhostFace, mGhostShoulders,
            mGhostEyes[0], mGhostEyes[1],
            mGhostRags[0], mGhostRags[1], mGhostRags[2], mGhostAura
        };
        for (RenderItem* item : ghostParts)
        {
            if (item != nullptr)
                item->Visible = false;
        }
    }
}

void LitShapesApp::BuildPlayerGhost()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();

    mGhostBody = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ghostBody"].get(), shapeGeo, shapeGeo->DrawArgs["cylinder"]);
    mGhostHood = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ghostHood"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostFace = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ghostFace"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostShoulders = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ghostHood"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);

    mGhostLanternCore = AddRenderItem(
        RenderLayer::FxOpaque, mMaterials["eyeGlow"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostLanternCore->FxType = 5;
    mGhostLanternCore->FxParams = XMFLOAT4(2.9f, 0.71f, 0.0f, 0.0f);

    mGhostLanternHalo = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["ghostAura"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostLanternHalo->FxType = 1;
    mGhostLanternHalo->FxParams = XMFLOAT4(0.55f, 0.33f, 0.0f, 0.0f);

    for (int i = 0; i < 2; ++i)
    {
        mGhostEyes[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["eyeGlow"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
        mGhostEyes[i]->FxType = 5;
        mGhostEyes[i]->FxParams = XMFLOAT4(2.6f, 0.17f + 0.31f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < 3; ++i)
    {
        mGhostRags[i] = AddRenderItem(
            RenderLayer::Opaque, mMaterials["ghostBody"].get(), shapeGeo, shapeGeo->DrawArgs["box"]);
    }

    mGhostAura = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["ghostAura"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostAura->FxType = 6;
    mGhostAura->FxParams = XMFLOAT4(0.34f, 0.41f, 0.0f, 0.0f);
}

void LitShapesApp::BuildEffectRenderPool()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();

    for (int i = 0; i < SurvivalGame::MaxFireballs; ++i)
    {
        mFireballCores[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["fireCore"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mFireballCores[i]->FxType = 0;
        mFireballCores[i]->FxParams = XMFLOAT4(1.15f, 0.37f * (float)i, 0.0f, 0.0f);

        mFireballHalos[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["fireHalo"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mFireballHalos[i]->FxType = 1;
        mFireballHalos[i]->FxParams = XMFLOAT4(1.0f, 0.29f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < SurvivalGame::MaxBolts; ++i)
    {
        mBoltCores[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["soulCore"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mBoltCores[i]->FxType = 0;
        mBoltCores[i]->FxParams = XMFLOAT4(1.15f, 0.11f * (float)i, 0.0f, 0.0f);

        mBoltHalos[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["soulHalo"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mBoltHalos[i]->FxType = 1;
        mBoltHalos[i]->FxParams = XMFLOAT4(0.95f, 0.17f * (float)i, 0.0f, 0.0f);
    }

    mSlashArc = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["soulTrail"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mSlashArc->FxType = 8;
    mSlashArc->FxParams = XMFLOAT4(1.5f, 0.41f, 0.0f, 0.0f);

    mShieldArc = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["soulHalo"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mShieldArc->FxType = 9;
    mShieldArc->FxParams = XMFLOAT4(1.0f, 0.0f, 0.0f, 0.0f);

    mNovaRing = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["eyeGlow"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mNovaRing->FxType = 10;
    mNovaRing->FxParams = XMFLOAT4(1.0f, 0.0f, 0.0f, 0.0f);

    for (int i = 0; i < MaxTrailParticles; ++i)
    {
        mTrailItems[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["fireTrail"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mTrailItems[i]->FxType = 4;
        mTrailItems[i]->FxParams = XMFLOAT4(1.0f, (float)i * 0.071f, 0.0f, 0.0f);
        mTrailParticles[(size_t)i].Age = 1.0f;
        mTrailParticles[(size_t)i].Lifetime = 1.0f;
    }

    for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
    {
        mChargeItems[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["chargeGlow"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mChargeItems[i]->FxType = 2;
        mChargeItems[i]->FxParams = XMFLOAT4(1.0f, 0.19f * (float)i, 0.0f, 0.0f);

        mTelegraphItems[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["telegraph"].get(), shapeGeo,
            shapeGeo->DrawArgs["quad"], false);
        mTelegraphItems[i]->FxType = 3;
        mTelegraphItems[i]->FxParams = XMFLOAT4(0.9f, 0.23f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < SurvivalGame::MaxWardens; ++i)
    {
        mWardenTelegraphs[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["telegraph"].get(), shapeGeo,
            shapeGeo->DrawArgs["quad"], false);
        mWardenTelegraphs[i]->FxType = 11; // FX_LINE
        mWardenTelegraphs[i]->FxParams = XMFLOAT4(1.0f, 0.31f + 0.17f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < SurvivalGame::MaxHexes; ++i)
    {
        mHexItems[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["hexZone"].get(), shapeGeo,
            shapeGeo->DrawArgs["quad"], false);
        mHexItems[i]->FxType = 12; // FX_HEX
        mHexItems[i]->FxParams = XMFLOAT4(1.0f, 0.19f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < SurvivalGame::MaxPickups; ++i)
    {
        mPickupCores[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["soulCore"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mPickupCores[i]->FxType = 5; // FX_EYE glow
        mPickupCores[i]->FxParams = XMFLOAT4(1.7f, 0.13f * (float)i, 0.0f, 0.0f);

        mPickupHalos[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["soulHalo"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mPickupHalos[i]->FxType = 1; // FX_FIRE_HALO rim
        mPickupHalos[i]->FxParams = XMFLOAT4(0.85f, 0.17f * (float)i, 0.0f, 0.0f);
    }

    mBossTelegraph = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["telegraph"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mBossTelegraph->FxType = 11; // FX_LINE
    mBossTelegraph->FxParams = XMFLOAT4(1.3f, 0.77f, 0.0f, 0.0f);

    mBossNovaRing = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["bossCore2"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mBossNovaRing->FxType = 10; // FX_NOVA
    mBossNovaRing->FxParams = XMFLOAT4(2.2f, 0.83f, 0.0f, 0.0f);
}
