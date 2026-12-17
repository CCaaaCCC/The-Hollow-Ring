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

void LitShapesApp::OnKeyboardInput(float& inputX, float& inputZ)
{
    inputX = 0.0f;
    inputZ = 0.0f;

    if (mGame.GetState() != SurvivalGame::RunState::Playing)
        return;
    if (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureKeyboard)
        return;

    float forward = 0.0f;
    float right = 0.0f;
    if (d3dUtil::IsKeyDown('W') || d3dUtil::IsKeyDown(VK_UP))
        forward += 1.0f;
    if (d3dUtil::IsKeyDown('S') || d3dUtil::IsKeyDown(VK_DOWN))
        forward -= 1.0f;
    if (d3dUtil::IsKeyDown('D') || d3dUtil::IsKeyDown(VK_RIGHT))
        right += 1.0f;
    if (d3dUtil::IsKeyDown('A') || d3dUtil::IsKeyDown(VK_LEFT))
        right -= 1.0f;

    const float camForwardX = std::sin(mCameraYaw);
    const float camForwardZ = std::cos(mCameraYaw);
    const float camRightX = std::cos(mCameraYaw);
    const float camRightZ = -std::sin(mCameraYaw);

    inputX = camForwardX * forward + camRightX * right;
    inputZ = camForwardZ * forward + camRightZ * right;

    const float length = std::sqrt(inputX * inputX + inputZ * inputZ);
    if (length > 1.0f)
    {
        inputX /= length;
        inputZ /= length;
    }
}

void LitShapesApp::UpdateFollowCamera(float dt)
{
    const SurvivalGame::Player player = mGame.GetPlayerRender();

    XMVECTOR target = XMVectorSet(player.X, 1.2f, player.Z, 1.0f);
    const float cosPitch = std::cos(mCameraPitch);
    const float sinPitch = std::sin(mCameraPitch);

    XMVECTOR forward = XMVectorSet(std::sin(mCameraYaw), 0.0f, std::cos(mCameraYaw), 0.0f);
    XMVECTOR desired = XMVectorAdd(
        target,
        XMVectorAdd(
            XMVectorScale(forward, -mCameraDistance * cosPitch),
            XMVectorSet(0.0f, mCameraDistance * sinPitch, 0.0f, 0.0f)));

    XMFLOAT3 desiredPos = {};
    XMStoreFloat3(&desiredPos, desired);
    desiredPos.y = std::max(desiredPos.y, 0.55f);

    XMVECTOR eye = XMLoadFloat3(&desiredPos);
    if (mCameraSnap)
    {
        XMStoreFloat3(&mEyePos, eye);
        mCameraSnap = false;
    }
    else
    {
        const float blend = 1.0f - std::exp(-9.0f * dt);
        XMVECTOR currentEye = XMLoadFloat3(&mEyePos);
        XMStoreFloat3(&mEyePos, XMVectorLerp(currentEye, eye, blend));
    }

    eye = XMLoadFloat3(&mEyePos);

    // Impact shake: a short decaying jolt on the eye and the look target. The
    // smoothed camera position itself is untouched.
    if (mShakeTime > 0.0f && mShakeDuration > 0.0f)
    {
        const float falloff = mShakeTime / mShakeDuration;
        const float k = mShakeStrength * falloff * falloff;
        const XMVECTOR offset = XMVectorSet(
            std::sin(mVisualTime * 61.7f) * k,
            std::sin(mVisualTime * 53.3f + 1.3f) * k * 0.8f,
            std::sin(mVisualTime * 47.9f + 2.1f) * k,
            0.0f);
        eye = XMVectorAdd(eye, offset);
        target = XMVectorAdd(target, XMVectorScale(offset, 0.65f));
    }

    XMMATRIX view = XMMatrixLookAtLH(
        eye, target, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    XMStoreFloat4x4(&mView, view);

    // Dash kick widens the lens briefly; the projection is cheap to rebuild.
    const float fov = mBaseFovDegrees + mFovKick;
    XMMATRIX proj = XMMatrixPerspectiveFovLH(
        XMConvertToRadians(fov), AspectRatio(), 0.1f, 300.0f);
    XMStoreFloat4x4(&mProj, proj);
}

void LitShapesApp::UpdatePerObjectCB(const GameTimer& gt)
{
    (void)gt;

    for (auto& ri : mAllRitems)
    {
        if (!ri->Visible)
            continue;

        PerObjectCB constants = {};
        XMStoreFloat4x4(&constants.gWorld, XMMatrixTranspose(XMLoadFloat4x4(&ri->World)));
        XMStoreFloat4x4(&constants.gTexTransform, XMMatrixTranspose(XMLoadFloat4x4(&ri->TexTransform)));
        constants.gMaterialIndex = (uint32_t)ri->Mat->MatIndex;
        constants.gCubeMapIndex = 0;
        const bool emissive = ri->Mat != nullptr && ri->Mat->EmissiveStrength > 0.0f;
        // S1: .x surface/FX type, .y procedural materials, .z emissive flag,
        // .w Texture Detail toggle (F1); gMiscFloat4 carries FxParams / emissive.
        constants.gMiscUint4 = XMUINT4(ri->FxType, mProceduralMaterials ? 1u : 0u,
                                       emissive ? 1u : 0u,
                                       mTextureDetailEnabled ? 1u : 0u);
        constants.gMiscFloat4 = ri->FxParams;

        ri->MemHandleToObjectCB = mLinearAllocator->AllocateConstant(constants);
    }
}

void LitShapesApp::UpdateSkullInstanceBuffer()
{
    if (mSkullInstances.empty())
        return;

    const UINT count = (UINT)std::min<size_t>(mSkullInstances.size(), MaxSkullInstances);
    mCurrFrameResource->InstanceBuffer->CopyData(mSkullInstances.data(), count);
}

void LitShapesApp::UpdateMaterialBuffer()
{
    auto currMaterialBuffer = mCurrFrameResource->MaterialBuffer.get();
    for (auto& entry : mMaterials)
    {
        Material* mat = entry.second.get();
        if (mat->NumFramesDirty <= 0)
            continue;

        MaterialData matData = {};
        matData.DiffuseAlbedo = mat->DiffuseAlbedo;
        matData.FresnelR0 = mat->FresnelR0;
        matData.Roughness = mat->Roughness;
        matData.DisplacementScale = mat->DisplacementScale;
        // S1: bindless modulation texture index (0 = none). Normal/ORM stay 0.
        matData.DiffuseMapIndex = mat->AlbedoBindlessIndex > 0
            ? (uint32_t)mat->AlbedoBindlessIndex : 0u;
        matData.NormalMapIndex = 0;
        matData.GlossHeightAoMapIndex = 0;
        XMStoreFloat4x4(&matData.MatTransform, XMMatrixTranspose(XMLoadFloat4x4(&mat->MatTransform)));
        matData.TransparencyWeight = mat->TransparencyWeight;
        matData.IndexOfRefraction = mat->IndexOfRefraction;

        currMaterialBuffer->CopyData(mat->MatIndex, matData);
        mat->NumFramesDirty--;
    }
}

void LitShapesApp::UpdateMainPassCB(const GameTimer& gt)
{
    ZeroMemory(&mMainPassCB, sizeof(mMainPassCB));

    XMMATRIX view = XMLoadFloat4x4(&mView);
    XMMATRIX proj = XMLoadFloat4x4(&mProj);
    XMMATRIX viewProj = XMMatrixMultiply(view, proj);
    XMMATRIX invView = XMMatrixInverse(&XMMatrixDeterminant(view), view);
    XMMATRIX invProj = XMMatrixInverse(&XMMatrixDeterminant(proj), proj);
    XMMATRIX invViewProj = XMMatrixInverse(&XMMatrixDeterminant(viewProj), viewProj);

    XMStoreFloat4x4(&mMainPassCB.gView, XMMatrixTranspose(view));
    XMStoreFloat4x4(&mMainPassCB.gInvView, XMMatrixTranspose(invView));
    XMStoreFloat4x4(&mMainPassCB.gProj, XMMatrixTranspose(proj));
    XMStoreFloat4x4(&mMainPassCB.gInvProj, XMMatrixTranspose(invProj));
    XMStoreFloat4x4(&mMainPassCB.gViewProj, XMMatrixTranspose(viewProj));
    XMStoreFloat4x4(&mMainPassCB.gInvViewProj, XMMatrixTranspose(invViewProj));

    mMainPassCB.gEyePosW = mEyePos;
    mMainPassCB.gRenderTargetSize = XMFLOAT2((float)mClientWidth, (float)mClientHeight);
    mMainPassCB.gInvRenderTargetSize = XMFLOAT2(1.0f / mClientWidth, 1.0f / mClientHeight);
    mMainPassCB.gNearZ = 0.1f;
    mMainPassCB.gFarZ = 300.0f;
    mMainPassCB.gTotalTime = mVisualTime;
    mMainPassCB.gDeltaTime = gt.DeltaTime();

    const float daylight = mDaylight;
    const float dusk = std::exp(-std::pow(
        (daylight - 0.5f) / mDayKeys.DuskWidth, 2.0f));

    XMVECTOR ambient = XMVectorLerp(XMLoadFloat4(&mDayKeys.AmbientNight),
                                    XMLoadFloat4(&mDayKeys.AmbientDay), daylight);
    XMStoreFloat4(&mMainPassCB.gAmbientLight, ambient);

    // Daylight comes from the sun; at night the mirrored moon takes over so the
    // directional light keeps coming from above the horizon.
    XMVECTOR toSun = XMVector3Normalize(XMLoadFloat3(&mToSun));
    XMVECTOR toMoon = XMVectorSetY(toSun, -XMVectorGetY(toSun));
    XMVECTOR toLight = XMVector3Normalize(XMVectorLerp(toMoon, toSun, daylight));
    XMStoreFloat3(&mMainPassCB.gLights[0].Direction, XMVectorNegate(toLight));

    XMVECTOR lightStrength = XMVectorLerp(XMLoadFloat4(&mDayKeys.DirNight),
                                          XMLoadFloat4(&mDayKeys.DirDay), daylight);
    lightStrength = XMVectorLerp(lightStrength, XMLoadFloat4(&mDayKeys.DirDuskTint),
                                 dusk * mDayKeys.DuskLightBlend);
    XMStoreFloat3(&mMainPassCB.gLights[0].Strength, lightStrength);
    mMainPassCB.gNumDirLights = 1;

    int pointLightIndex = 1;
    auto addPointLight = [&](const XMFLOAT3& position, const XMFLOAT3& strength,
                             float falloffStart, float falloffEnd)
    {
        if (pointLightIndex >= MaxLights)
            return;

        Light& light = mMainPassCB.gLights[pointLightIndex++];
        light.Position = position;
        light.Strength = strength;
        light.FalloffStart = falloffStart;
        light.FalloffEnd = falloffEnd;
    };

    const SurvivalGame::Player& player = mGame.GetPlayer();
    addPointLight(mGhostLanternPos,
                  XMFLOAT3(0.55f, 0.95f, 1.15f), 0.5f, 8.0f);

    int chargeLights = 0;
    for (int i = 0; i < mGame.GetActiveEnemyCount() && chargeLights < 2; ++i)
    {
        const SurvivalGame::Enemy& enemy = mGame.GetEnemy(i);
        if (!enemy.Active || enemy.Phase != SurvivalGame::EnemyPhase::Windup)
            continue;

        const float strength = 0.35f + 1.0f * enemy.ChargeProgress;
        addPointLight(XMFLOAT3(enemy.X, 1.3f, enemy.Z),
                      XMFLOAT3(1.1f * strength, 0.38f * strength, 0.08f * strength),
                      1.0f, 9.0f);
        ++chargeLights;
    }

    struct NearbyLight
    {
        float DistanceSq;
        int Slot;
    };
    NearbyLight nearby[SurvivalGame::MaxFireballs];
    int nearbyCount = 0;
    for (int i = 0; i < SurvivalGame::MaxFireballs; ++i)
    {
        const SurvivalGame::Fireball& fireball = mGame.GetFireball(i);
        if (!fireball.Active)
            continue;

        const float dx = fireball.X - player.X;
        const float dz = fireball.Z - player.Z;
        nearby[nearbyCount++] = { dx * dx + dz * dz, i };
    }

    std::sort(nearby, nearby + nearbyCount, [](const NearbyLight& a, const NearbyLight& b)
    {
        return a.DistanceSq < b.DistanceSq;
    });

    const int fireballLightCount = std::min(nearbyCount, 4);
    for (int i = 0; i < fireballLightCount; ++i)
    {
        const SurvivalGame::Fireball& fireball = mGame.GetFireball(nearby[i].Slot);
        addPointLight(XMFLOAT3(fireball.X, 1.1f, fireball.Z),
                      XMFLOAT3(0.9f, 0.32f, 0.07f), 0.75f, 5.0f);
    }

    // S4: nearby warm lanterns and cyan ritual pylons share one candidate pool.
    // Only the nearest four (by player distance) become point lights; their
    // strength fades in daylight so night keeps the warm/cold contrast. Total
    // lights stay well inside MaxLights (1 dir + up to 11 point).
    struct LocalLightCandidate
    {
        float DistanceSq;
        int Kind;   // 0 = lantern, 1 = pylon
        int Index;
    };
    LocalLightCandidate localLights[32];
    int localLightCount = 0;
    const int pylonTotal = mGame.GetPylonCount();
    for (size_t li = 0; li < mLanternPositions.size() && localLightCount < 32; ++li)
    {
        const XMFLOAT2& spot = mLanternPositions[li];
        const float dx = spot.x - player.X;
        const float dz = spot.y - player.Z;
        localLights[localLightCount++] = { dx * dx + dz * dz, 0, (int)li };
    }
    for (int i = 0; i < pylonTotal && i < SurvivalGame::MaxPylons &&
         localLightCount < 32; ++i)
    {
        const SurvivalGame::Pylon& pylon = mGame.GetPylon(i);
        if (!pylon.InUse || !pylon.Alive)
            continue;
        const float dx = pylon.X - player.X;
        const float dz = pylon.Z - player.Z;
        localLights[localLightCount++] = { dx * dx + dz * dz, 1, i };
    }
    std::sort(localLights, localLights + localLightCount,
              [](const LocalLightCandidate& a, const LocalLightCandidate& b)
    {
        return a.DistanceSq < b.DistanceSq;
    });
    const float nightWeight = 1.0f - daylight;
    const float localScale = 0.18f + 0.82f * nightWeight;
    const int localGlowCount = std::min(localLightCount, 4);
    for (int i = 0; i < localGlowCount; ++i)
    {
        const LocalLightCandidate& c = localLights[i];
        if (c.Kind == 0)
        {
            const XMFLOAT2& spot = mLanternPositions[(size_t)c.Index];
            addPointLight(XMFLOAT3(spot.x, 1.25f, spot.y),
                          XMFLOAT3(1.15f * localScale, 0.58f * localScale, 0.20f * localScale),
                          0.6f, 9.0f);
        }
        else
        {
            const SurvivalGame::Pylon& pylon = mGame.GetPylon(c.Index);
            addPointLight(XMFLOAT3(pylon.X, 2.4f, pylon.Z),
                          XMFLOAT3(0.45f * localScale, 0.85f * localScale, 1.05f * localScale),
                          1.0f, 12.0f);
        }
    }

    mMainPassCB.gNumPointLights = pointLightIndex - 1;
    mMainPassCB.gNumSpotLights = 0;

    XMVECTOR fog = XMVectorLerp(XMLoadFloat4(&mDayKeys.FogNight),
                                XMLoadFloat4(&mDayKeys.FogDay), daylight);
    fog = XMVectorLerp(fog, XMLoadFloat4(&mDayKeys.FogDusk),
                       dusk * mDayKeys.DuskFogBlend);

    // Every destroyed ritual pylon drags the fog one step toward a pale dawn.
    const float purify = pylonTotal > 0
        ? Clampf((float)mGame.GetDestroyedPylonCount() / (float)pylonTotal, 0.0f, 1.0f)
        : 0.0f;
    fog = XMVectorLerp(fog, XMLoadFloat4(&mDayKeys.FogPurify),
                       mDayKeys.PurifyFogBlend * purify);

    XMStoreFloat4(&mMainPassCB.gFogColor, fog);
    mMainPassCB.gFogStart = mDayKeys.FogStartBase +
                            mDayKeys.FogStartDay * daylight +
                            mDayKeys.FogStartPurify * purify;
    mMainPassCB.gFogRange = mDayKeys.FogRangeBase +
                            mDayKeys.FogRangeDay * daylight +
                            mDayKeys.FogRangePurify * purify;
    mMainPassCB.gFogEnabled = 1;

    // The clear colour doubles as the far fog colour so the sky dome and the
    // horizon never show a seam.
    mClearColor = mMainPassCB.gFogColor;

    mMainPassCB.gNormalMapsEnabled = 0;
    mMainPassCB.gReflectionsEnabled = 0;
    mMainPassCB.gSsaoEnabled = 0;

    // The shadow map follows the player: an orthographic light frustum covers
    // the nearby graveyard with ~4 cm per texel at 2048.
    XMVECTOR shadowToLight = XMVector3Normalize(XMLoadFloat3(&mMainPassCB.gLights[0].Direction));
    shadowToLight = XMVectorNegate(shadowToLight);
    const SurvivalGame::Player shadowPlayer = mGame.GetPlayerRender();
    XMVECTOR shadowCenter = XMVectorSet(shadowPlayer.X, 0.0f, shadowPlayer.Z, 1.0f);
    XMVECTOR shadowUp = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    if (std::fabs(XMVectorGetY(shadowToLight)) > 0.98f)
        shadowUp = XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);

    constexpr float shadowExtent = 40.0f;
    XMVECTOR shadowEye = XMVectorAdd(shadowCenter, XMVectorScale(shadowToLight, 70.0f));
    XMMATRIX lightView = XMMatrixLookAtLH(shadowEye, shadowCenter, shadowUp);

    // Snap the frustum centre to the texel grid to suppress edge shimmering.
    const float texelWorld = (2.0f * shadowExtent) / (float)mShadowMapSize;
    XMVECTOR centerLS = XMVector3TransformCoord(shadowCenter, lightView);
    centerLS = XMVectorSet(
        std::round(XMVectorGetX(centerLS) / texelWorld) * texelWorld,
        std::round(XMVectorGetY(centerLS) / texelWorld) * texelWorld,
        XMVectorGetZ(centerLS), 1.0f);
    shadowCenter = XMVector3TransformCoord(
        centerLS, XMMatrixInverse(nullptr, lightView));
    shadowEye = XMVectorAdd(shadowCenter, XMVectorScale(shadowToLight, 70.0f));
    lightView = XMMatrixLookAtLH(shadowEye, shadowCenter, shadowUp);

    XMMATRIX lightProj = XMMatrixOrthographicLH(
        2.0f * shadowExtent, 2.0f * shadowExtent, 1.0f, 160.0f);
    XMMATRIX lightViewProj = XMMatrixMultiply(lightView, lightProj);

    // NDC [-1,1] -> texture UV [0,1] with the usual Y flip. The shadow depth
    // pass keeps the raw clip transform; only the receiver matrix gets this.
    const XMMATRIX shadowScaleBias = XMMatrixSet(
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, -0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.5f, 0.5f, 0.0f, 1.0f);
    XMMATRIX shadowTransform = XMMatrixMultiply(lightViewProj, shadowScaleBias);

    XMStoreFloat4x4(&mMainPassCB.gShadowTransform, XMMatrixTranspose(shadowTransform));
    // S4: CPU-side light view-projection for shadow-pass frustum culling.
    XMStoreFloat4x4(&mShadowViewProj, lightViewProj);
    mMainPassCB.gSunShadowMapIndex = mShadowMapSrv;
    mMainPassCB.gShadowsEnabled = (mShadowsEnabled && mShadowMapSrv != 0) ? 1u : 0u;

    mCurrFrameResource->PassCB->CopyData(0, mMainPassCB);

    PerPassCB shadowPass = mMainPassCB;
    XMStoreFloat4x4(&shadowPass.gViewProj, XMMatrixTranspose(lightViewProj));
    mCurrFrameResource->PassCB->CopyData(1, shadowPass);
}

void LitShapesApp::UpdateTrailParticles(float dt)
{
    for (int i = 0; i < MaxTrailParticles; ++i)
    {
        TrailParticle& particle = mTrailParticles[(size_t)i];
        RenderItem* item = mTrailItems[i];

        if (particle.Age < particle.Lifetime)
        {
            particle.Age += dt;
            particle.Position.x += particle.Velocity.x * dt;
            particle.Position.y += particle.Velocity.y * dt;
            particle.Position.z += particle.Velocity.z * dt;
            particle.Velocity.y -= 0.9f * dt;
        }

        if (particle.Age >= particle.Lifetime)
        {
            item->Visible = false;
            continue;
        }

        item->Visible = true;
        const float lifeT = Clampf(particle.Age / particle.Lifetime, 0.0f, 1.0f);
        const float scale = particle.Size * (1.0f - lifeT * 0.65f);
        XMMATRIX world =
            XMMatrixScaling(scale, scale, scale) *
            XMMatrixTranslation(particle.Position.x, particle.Position.y, particle.Position.z);
        StoreWorld(item, world);
        item->FxParams.x = (1.0f - lifeT) * 1.4f;
    }

    if (mGame.GetState() != SurvivalGame::RunState::Playing || dt <= 0.0f)
        return;

    // S4: a slow trickle of soul-fire embers drifting up from the soul lantern.
    mEmberAccumulator += dt * 5.0f;
    while (mEmberAccumulator >= 1.0f)
    {
        mEmberAccumulator -= 1.0f;
        int slot = -1;
        for (int i = 0; i < MaxTrailParticles; ++i)
        {
            if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
            {
                slot = i;
                break;
            }
        }
        if (slot < 0)
            break;

        TrailParticle& particle = mTrailParticles[(size_t)slot];
        particle.Position = XMFLOAT3(
            mGhostLanternPos.x + MathHelper::RandF(-0.08f, 0.08f),
            mGhostLanternPos.y + MathHelper::RandF(-0.05f, 0.05f),
            mGhostLanternPos.z + MathHelper::RandF(-0.08f, 0.08f));
        particle.Velocity = XMFLOAT3(
            MathHelper::RandF(-0.25f, 0.25f),
            MathHelper::RandF(0.9f, 1.4f),
            MathHelper::RandF(-0.25f, 0.25f));
        particle.Age = 0.0f;
        particle.Lifetime = MathHelper::RandF(0.45f, 0.75f);
        particle.Size = MathHelper::RandF(0.035f, 0.060f);
        particle.Seed = MathHelper::RandF(0.0f, 1.0f);

        RenderItem* item = mTrailItems[slot];
        item->Mat = mMaterials["soulTrail"].get();
        item->FxParams.y = particle.Seed;
        item->Visible = true;
    }

    // Soul-fire wake while dashing: cyan embers shed behind the knight.
    if (mGame.IsDashing())
    {
        const SurvivalGame::Player& player = mGame.GetPlayer();
        for (int n = 0; n < 3; ++n)
        {
            int slot = -1;
            for (int i = 0; i < MaxTrailParticles; ++i)
            {
                if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
                {
                    slot = i;
                    break;
                }
            }

            if (slot < 0)
                break;

            TrailParticle& particle = mTrailParticles[(size_t)slot];
            particle.Position = XMFLOAT3(
                player.X - player.DashDirX * 0.35f + MathHelper::RandF(-0.25f, 0.25f),
                MathHelper::RandF(0.30f, 1.10f),
                player.Z - player.DashDirZ * 0.35f + MathHelper::RandF(-0.25f, 0.25f));
            particle.Velocity = XMFLOAT3(
                -player.DashDirX * 3.0f + MathHelper::RandF(-1.4f, 1.4f),
                MathHelper::RandF(0.3f, 1.4f),
                -player.DashDirZ * 3.0f + MathHelper::RandF(-1.4f, 1.4f));
            particle.Age = 0.0f;
            particle.Lifetime = MathHelper::RandF(0.28f, 0.55f);
            particle.Size = MathHelper::RandF(0.10f, 0.18f);
            particle.Seed = MathHelper::RandF(0.0f, 1.0f);

            RenderItem* item = mTrailItems[slot];
            item->Mat = mMaterials["soulTrail"].get();
            item->FxParams.y = particle.Seed;
            item->Visible = true;
        }
    }

    // Cyan soul-fire wake behind every player bolt, sharing the particle pool.
    const int activeBolts = mGame.GetActiveBoltCount();
    if (activeBolts > 0)
    {
        mBoltTrailAccumulator += dt * 18.0f * (float)activeBolts;
        while (mBoltTrailAccumulator >= 1.0f)
        {
            mBoltTrailAccumulator -= 1.0f;

            int boltSlot = -1;
            for (int offset = 0; offset < SurvivalGame::MaxBolts; ++offset)
            {
                const int candidate = (mTrailBoltCursor + offset) % SurvivalGame::MaxBolts;
                if (mGame.GetBolt(candidate).Active)
                {
                    boltSlot = candidate;
                    mTrailBoltCursor = (candidate + 1) % SurvivalGame::MaxBolts;
                    break;
                }
            }

            if (boltSlot < 0)
                break;

            int particleSlot = -1;
            for (int i = 0; i < MaxTrailParticles; ++i)
            {
                if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
                {
                    particleSlot = i;
                    break;
                }
            }

            if (particleSlot < 0)
                break;

            const SurvivalGame::Bolt& bolt = mGame.GetBolt(boltSlot);
            TrailParticle& particle = mTrailParticles[(size_t)particleSlot];
            particle.Position = XMFLOAT3(
                bolt.X + MathHelper::RandF(-0.10f, 0.10f),
                1.02f + MathHelper::RandF(-0.10f, 0.12f),
                bolt.Z + MathHelper::RandF(-0.10f, 0.10f));
            particle.Velocity = XMFLOAT3(
                -bolt.VelX * 0.08f + MathHelper::RandF(-1.0f, 1.0f),
                MathHelper::RandF(0.0f, 0.5f),
                -bolt.VelZ * 0.08f + MathHelper::RandF(-1.0f, 1.0f));
            particle.Age = 0.0f;
            particle.Lifetime = MathHelper::RandF(0.25f, 0.55f);
            particle.Size = MathHelper::RandF(0.08f, 0.16f);
            particle.Seed = MathHelper::RandF(0.0f, 1.0f);

            mTrailItems[particleSlot]->Mat = mMaterials["soulTrail"].get();
            mTrailItems[particleSlot]->FxParams.y = particle.Seed;
            mTrailItems[particleSlot]->Visible = true;
        }
    }
    else
    {
        mBoltTrailAccumulator = 0.0f;
    }

    const int activeFireballs = mGame.GetActiveFireballCount();
    if (activeFireballs <= 0)
    {
        mTrailAccumulator = 0.0f;
        return;
    }

    mTrailAccumulator += dt * 14.0f * (float)activeFireballs;
    while (mTrailAccumulator >= 1.0f)
    {
        mTrailAccumulator -= 1.0f;

        int fireballSlot = -1;
        for (int offset = 0; offset < SurvivalGame::MaxFireballs; ++offset)
        {
            const int candidate = (mTrailFireballCursor + offset) % SurvivalGame::MaxFireballs;
            if (mGame.GetFireball(candidate).Active)
            {
                fireballSlot = candidate;
                mTrailFireballCursor = (candidate + 1) % SurvivalGame::MaxFireballs;
                break;
            }
        }

        if (fireballSlot < 0)
            break;

        int particleSlot = -1;
        for (int i = 0; i < MaxTrailParticles; ++i)
        {
            if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
            {
                particleSlot = i;
                break;
            }
        }

        if (particleSlot < 0)
            break;

        const SurvivalGame::Fireball& fireball = mGame.GetFireball(fireballSlot);
        TrailParticle& particle = mTrailParticles[(size_t)particleSlot];
        particle.Position = XMFLOAT3(
            fireball.X + MathHelper::RandF(-0.12f, 0.12f),
            1.10f + MathHelper::RandF(-0.12f, 0.15f),
            fireball.Z + MathHelper::RandF(-0.12f, 0.12f));
        particle.Velocity = XMFLOAT3(
            -fireball.VelX * 0.10f + MathHelper::RandF(-1.3f, 1.3f),
            MathHelper::RandF(0.0f, 0.7f),
            -fireball.VelZ * 0.10f + MathHelper::RandF(-1.3f, 1.3f));
        particle.Age = 0.0f;
        particle.Lifetime = MathHelper::RandF(0.35f, 0.7f);
        particle.Size = MathHelper::RandF(0.10f, 0.20f);
        particle.Seed = MathHelper::RandF(0.0f, 1.0f);

        mTrailItems[particleSlot]->Mat = mMaterials["fireTrail"].get();
        mTrailItems[particleSlot]->FxParams.y = particle.Seed;
        mTrailItems[particleSlot]->Visible = true;
    }
}

void LitShapesApp::AddCameraShake(float duration, float strength)
{
    // Overlapping shakes keep whichever hit harder.
    if (mShakeTime <= 0.0f || strength >= mShakeStrength)
    {
        mShakeDuration = std::max(duration, 0.001f);
        mShakeStrength = strength;
    }
    mShakeTime = std::max(mShakeTime, duration);
}

void LitShapesApp::EmitBurst(float x, float z, int count, Material* material, float y)
{
    for (int n = 0; n < count; ++n)
    {
        int slot = -1;
        for (int i = 0; i < MaxTrailParticles; ++i)
        {
            if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
            {
                slot = i;
                break;
            }
        }

        if (slot < 0)
            return;

        const float angle = MathHelper::RandF(0.0f, TwoPi);
        const float speed = MathHelper::RandF(2.0f, 5.0f);

        TrailParticle& particle = mTrailParticles[(size_t)slot];
        particle.Position = XMFLOAT3(
            x + MathHelper::RandF(-0.20f, 0.20f),
            y + MathHelper::RandF(-0.10f, 0.20f),
            z + MathHelper::RandF(-0.20f, 0.20f));
        particle.Velocity = XMFLOAT3(
            std::cos(angle) * speed,
            MathHelper::RandF(1.0f, 3.0f),
            std::sin(angle) * speed);
        particle.Age = 0.0f;
        particle.Lifetime = MathHelper::RandF(0.30f, 0.60f);
        particle.Size = MathHelper::RandF(0.12f, 0.24f);
        particle.Seed = MathHelper::RandF(0.0f, 1.0f);

        RenderItem* item = mTrailItems[slot];
        item->Mat = material != nullptr ? material : mMaterials["fireTrail"].get();
        item->FxParams.y = particle.Seed;
        item->Visible = true;
    }
}

void LitShapesApp::SyncGameToRenderItems(float dt)
{
    // Day/night is resolved once per frame; the sky, lights and fog all read it.
    mDaylight = mGame.GetDaylightFactor();
    const float azimuth = 0.25f * Pi +
        (mGame.GetDayTime() / SurvivalGame::DayCycleLength) * Pi;
    // Sun elevation: below the horizon at night (the moon then shows opposite),
    // high enough at noon to be seen when the camera looks toward the horizon.
    const float elevation = XMConvertToRadians(-12.0f + 34.0f * mDaylight);
    mToSun = XMFLOAT3(std::cos(elevation) * std::sin(azimuth),
                      std::sin(elevation),
                      std::cos(elevation) * std::cos(azimuth));

    UpdateSkyVisuals();
    UpdateLanternGlows();
    UpdatePlayerVisuals(dt);
    UpdateEnemyVisuals();
    UpdateZombieVisuals(dt);
    UpdateWardenVisuals(dt);
    UpdateLichVisuals(dt);
    UpdateBossVisuals(dt);
    UpdateHexVisuals();
    UpdatePickupVisuals();
    UpdateFireballVisuals();
    UpdateBoltVisuals();
    UpdatePylonVisuals();
    UpdateSlashVisual();
    UpdateDefenseVisuals();
    // Let existing sparks finish dissipating after death/victory instead of
    // freezing mid-air with the simulation (P9).
    UpdateTrailParticles(mGame.GetState() == SurvivalGame::RunState::Paused ? 0.0f : dt);
    BuildSkullInstances();
}

void LitShapesApp::UpdateSkyVisuals()
{
    if (mSkyDome == nullptr)
        return;

    const SurvivalGame::Player player = mGame.GetPlayerRender();
    StoreWorld(mSkyDome, XMMatrixScaling(220.0f, 220.0f, 220.0f) *
                          XMMatrixTranslation(player.X, 0.0f, player.Z));
    mSkyDome->FxParams = XMFLOAT4(mToSun.x, mToSun.y, mToSun.z, mDaylight);
}

void LitShapesApp::UpdateLanternGlows()
{
    // S4: soft additive pools under the stone lanterns, stronger at night.
    const float night = 1.0f - mDaylight;
    const float intensity = 0.20f + 0.36f * night;
    for (size_t i = 0; i < mLanternGlows.size() && i < mLanternPositions.size(); ++i)
    {
        RenderItem* item = mLanternGlows[i];
        if (item == nullptr)
            continue;
        const XMFLOAT2& spot = mLanternPositions[i];
        item->Visible = true;
        item->FxType = 13; // FX_GROUND_GLOW
        StoreWorld(item, XMMatrixScaling(6.8f, 6.8f, 1.0f) *
                          XMMatrixRotationX(XM_PIDIV2) *
                          XMMatrixTranslation(spot.x, 0.022f, spot.y));
        item->FxParams = XMFLOAT4(intensity, 0.13f * (float)i, 0.0f, 0.0f);
    }
}

void LitShapesApp::UpdatePlayerVisuals(float dt)
{
    const SurvivalGame::Player player = mGame.GetPlayerRender();
    const float bob = 0.055f * std::sin(mVisualTime * 2.2f);
    const float yaw = player.Yaw;
    const float px = player.X;
    const float pz = player.Z;

    // The floating soul flame follows both the knight and the fallback ghost.
    {
        const float sway = 0.03f * std::sin(mVisualTime * 1.8f);
        const float localX = 0.50f + sway;
        const float localZ = -0.10f;
        const float cosYaw = std::cos(yaw);
        const float sinYaw = std::sin(yaw);
        mGhostLanternPos = XMFLOAT3(
            px + localX * cosYaw + localZ * sinYaw,
            1.28f + bob * 0.7f,
            pz - localX * sinYaw + localZ * cosYaw);

        XMMATRIX lanternWorld =
            XMMatrixScaling(0.09f, 0.12f, 0.09f) *
            XMMatrixTranslation(mGhostLanternPos.x, mGhostLanternPos.y, mGhostLanternPos.z);
        StoreWorld(mGhostLanternCore, lanternWorld);

        XMMATRIX lanternHaloWorld =
            XMMatrixScaling(0.22f, 0.22f, 0.22f) *
            XMMatrixTranslation(mGhostLanternPos.x, mGhostLanternPos.y, mGhostLanternPos.z);
        StoreWorld(mGhostLanternHalo, lanternHaloWorld);
        // Riposte Seal: the soul lantern pulses bright while the next swing
        // is armed by a perfect parry.
        const float riposteGlow = mGame.GetRiposteRemaining() > 0.0f
            ? 0.55f + 0.25f * std::sin(mVisualTime * 16.0f)
            : 0.0f;
        mGhostLanternHalo->FxParams.x =
            0.34f + 0.06f * std::sin(mVisualTime * 4.0f) + riposteGlow;
    }

    if (mUseSkinnedPlayer)
    {
        UpdateSkinnedPlayerVisuals(player, dt);
        return;
    }

    if (mUseKnightModel)
    {
        UpdateKnightVisuals(player, dt);
        return;
    }

    // Softer ~3.5 Hz invulnerability pulse instead of a hard 10 Hz square wave.
    const float invulnPulse = 0.5f + 0.5f * std::sin(mVisualTime * 22.0f);
    const bool blink = mGame.GetInvulnerableRemaining() > 0.0f &&
                       !mGame.IsDashing() && invulnPulse > 0.55f;
    Material* bodyMaterial = blink ? mMaterials["ghostHit"].get() : mMaterials["ghostBody"].get();
    Material* hoodMaterial = blink ? mMaterials["ghostHit"].get() : mMaterials["ghostHood"].get();

    auto setPart = [&](RenderItem* item, const XMFLOAT3& localPos, const XMFLOAT3& scale,
                       float tiltZ, float localYaw)
    {
        XMMATRIX world =
            XMMatrixScaling(scale.x, scale.y, scale.z) *
            XMMatrixRotationZ(tiltZ) *
            XMMatrixRotationY(localYaw) *
            XMMatrixTranslation(localPos.x, localPos.y + bob, localPos.z) *
            XMMatrixRotationY(yaw) *
            XMMatrixTranslation(px, 0.0f, pz);
        StoreWorld(item, world);
    };

    mGhostBody->Mat = bodyMaterial;
    mGhostHood->Mat = hoodMaterial;
    mGhostShoulders->Mat = hoodMaterial;
    mGhostFace->Mat = mMaterials["ghostFace"].get();

    setPart(mGhostBody, XMFLOAT3(0.0f, 1.02f, 0.0f), XMFLOAT3(0.58f, 0.68f, 0.46f), 0.0f, 0.0f);
    setPart(mGhostShoulders, XMFLOAT3(0.0f, 1.57f, 0.0f), XMFLOAT3(0.76f, 0.24f, 0.56f), 0.0f, 0.0f);
    setPart(mGhostHood, XMFLOAT3(0.0f, 1.90f, 0.0f), XMFLOAT3(0.54f, 0.55f, 0.52f), 0.0f, 0.0f);
    setPart(mGhostFace, XMFLOAT3(0.0f, 1.85f, 0.29f), XMFLOAT3(0.31f, 0.36f, 0.15f), 0.0f, 0.0f);

    setPart(mGhostEyes[0], XMFLOAT3(-0.068f, 1.88f, 0.375f),
            XMFLOAT3(0.065f, 0.085f, 0.040f), 0.0f, 0.0f);
    setPart(mGhostEyes[1], XMFLOAT3(0.068f, 1.88f, 0.375f),
            XMFLOAT3(0.065f, 0.085f, 0.040f), 0.0f, 0.0f);

    for (int i = 0; i < 3; ++i)
    {
        const float side = (i == 0) ? -1.0f : (i == 1 ? 1.0f : 0.0f);
        const float offsetX = side * 0.22f;
        const float offsetZ = (i == 2) ? -0.22f : 0.10f;
        const float sway = 0.10f * std::sin(mVisualTime * 2.8f + (float)i * 1.7f);
        mGhostRags[i]->Mat = bodyMaterial;
        setPart(mGhostRags[i],
                XMFLOAT3(offsetX, 0.36f, offsetZ),
                XMFLOAT3(0.13f, 0.60f, 0.08f),
                side * 0.12f + sway, side * 0.14f);
    }

    XMMATRIX auraWorld =
        XMMatrixScaling(1.30f, 1.80f, 1.30f) *
        XMMatrixTranslation(px, 1.12f + bob, pz);
    StoreWorld(mGhostAura, auraWorld);
    mGhostAura->FxParams.x = 0.20f + 0.035f * std::sin(mVisualTime * 2.4f);
}

void LitShapesApp::UpdateKnightVisuals(const SurvivalGame::Player& player, float dt)
{
    const float speed = std::sqrt(player.VelX * player.VelX + player.VelZ * player.VelZ);
    const float moveT = Clampf(speed / SurvivalGame::PlayerSpeed, 0.0f, 1.0f);

    // Turn smoothing keeps the knight from snapping when the input direction flips.
    float deltaYaw = player.Yaw - mSmoothPlayerYaw;
    while (deltaYaw > Pi)
        deltaYaw -= TwoPi;
    while (deltaYaw < -Pi)
        deltaYaw += TwoPi;
    const float blend = 1.0f - std::exp(-12.0f * std::max(dt, 0.0f));
    mSmoothPlayerYaw += deltaYaw * blend;

    const float bobY = moveT * 0.045f * std::fabs(std::sin(mVisualTime * 9.0f)) +
                       (1.0f - moveT) * 0.020f * std::sin(mVisualTime * 2.2f);
    const float forwardLean = 0.06f * moveT;
    const float sideLean = Clampf(-deltaYaw * 0.6f, -0.06f, 0.06f);

    // A short procedural sword swing: the torso whips around and leans in while
    // the ground arc (FX_SLASH) sweeps across the same fan.
    const float swingT = mSwingTimer > 0.0f
        ? Clampf(1.0f - mSwingTimer / PlayerSwingDuration, 0.0f, 1.0f)
        : 0.0f;
    const float swingSweep = std::sin(swingT * Pi) * 0.95f;
    const float swingLean = std::sin(swingT * Pi) * 0.16f;

    const XMMATRIX world =
        XMMatrixRotationZ(sideLean) *
        XMMatrixRotationX(forwardLean + swingLean) *
        XMMatrixRotationY(mSmoothPlayerYaw + swingSweep) *
        XMMatrixTranslation(player.X, bobY, player.Z);

    const float invulnPulse = 0.5f + 0.5f * std::sin(mVisualTime * 22.0f);
    // Dash i-frames should read as a soul dash, not as taking damage.
    const bool blink = mGame.GetInvulnerableRemaining() > 0.0f &&
                       !mGame.IsDashing() && invulnPulse > 0.55f;
    Material* hitMaterial = mMaterials["playerHit"].get();

    for (size_t i = 0; i < mPlayerPartItems.size(); ++i)
    {
        mPlayerPartItems[i]->Mat = blink ? hitMaterial : mPlayerPartMats[i];
        StoreWorld(mPlayerPartItems[i], world);
    }
}

void LitShapesApp::UpdateSkinnedPlayerVisuals(const SurvivalGame::Player& player, float dt)
{
    const float animDt = (mGame.GetState() == SurvivalGame::RunState::Paused) ? 0.0f : dt;

    // Turn smoothing keeps the knight from snapping when the input direction flips.
    float deltaYaw = player.Yaw - mSmoothPlayerYaw;
    while (deltaYaw > Pi)
        deltaYaw -= TwoPi;
    while (deltaYaw < -Pi)
        deltaYaw += TwoPi;
    const float blend = 1.0f - std::exp(-12.0f * std::max(dt, 0.0f));
    mSmoothPlayerYaw += deltaYaw * blend;

    const float speed = std::sqrt(player.VelX * player.VelX + player.VelZ * player.VelZ);
    const float move01 = Clampf(speed / SurvivalGame::PlayerSpeed, 0.0f, 1.0f);

    // Advance every looping clip so blending stays continuous across states.
    auto advance = [&](float& time, const char* clip, float rate)
    {
        const float duration = mPlayerSkin.GetClipDuration(clip);
        if (duration <= 0.0f)
            return;
        time += animDt * rate;
        time = std::fmod(time, duration);
        if (time < 0.0f)
            time += duration;
    };

    advance(mPlayerAnim.IdleTime, "Idle", 1.0f);
    advance(mPlayerAnim.WalkTime, "Walk", Clampf(speed / 2.5f, 0.6f, 1.6f));
    advance(mPlayerAnim.RunTime, "Run", Clampf(speed / 8.0f, 0.7f, 1.4f));

    // S2: one-shot action layer. Death holds its last pose instead of fading.
    if (!mPlayerAnim.ActionClip.empty())
    {
        mPlayerAnim.ActionTime += animDt;
        if (mPlayerAnim.ActionHold)
        {
            mPlayerAnim.ActionTime = std::min(mPlayerAnim.ActionTime,
                                              mPlayerAnim.ActionDuration);
        }
        else if (mPlayerAnim.ActionTime >= mPlayerAnim.ActionDuration)
        {
            mPlayerAnim.ActionClip.clear();
        }
    }

    // S2: persistent guard layer polled from the simulation (~0.08 s fades).
    const bool wantsBlock = mGame.IsBlocking() && mPlayerSkin.HasClip("Block");
    const float blockTarget = wantsBlock ? 1.0f : 0.0f;
    const float blockStep = animDt > 0.0f ? animDt / 0.08f : 0.0f;
    if (mPlayerAnim.BlockWeight < blockTarget)
        mPlayerAnim.BlockWeight = std::min(blockTarget, mPlayerAnim.BlockWeight + blockStep);
    else if (mPlayerAnim.BlockWeight > blockTarget)
        mPlayerAnim.BlockWeight = std::max(blockTarget, mPlayerAnim.BlockWeight - blockStep);
    if (mPlayerAnim.BlockWeight > 0.0f)
        advance(mPlayerAnim.BlockTime, "Block", 1.0f);

    float walkWeight = 0.0f;
    float runWeight = 0.0f;
    if (move01 <= 0.5f)
    {
        walkWeight = move01 * 2.0f;
    }
    else
    {
        walkWeight = 2.0f - move01 * 2.0f;
        runWeight = move01 * 2.0f - 1.0f;
    }
    const float idleWeight = 1.0f - walkWeight - runWeight;

    float actionWeight = 0.0f;
    if (!mPlayerAnim.ActionClip.empty() && mPlayerAnim.ActionDuration > 0.0f)
    {
        const float fadeIn = Clampf(mPlayerAnim.ActionTime / 0.06f, 0.0f, 1.0f);
        const float fadeOut = mPlayerAnim.ActionHold ? 1.0f : Clampf(
            (mPlayerAnim.ActionDuration - mPlayerAnim.ActionTime) / 0.12f, 0.0f, 1.0f);
        actionWeight = std::min(fadeIn, fadeOut);
    }

    // Actions override Block, Block overrides the locomotion layers.
    const float actionScale = 1.0f - actionWeight;
    const float blockWeight = mPlayerAnim.BlockWeight * actionScale;
    const float baseScale = actionScale * (1.0f - mPlayerAnim.BlockWeight);
    std::vector<AnimationSample> samples;
    samples.reserve(5);
    if (idleWeight > 0.0f)
        samples.push_back({ "Idle", mPlayerAnim.IdleTime, idleWeight * baseScale });
    if (walkWeight > 0.0f)
        samples.push_back({ "Walk", mPlayerAnim.WalkTime, walkWeight * baseScale });
    if (runWeight > 0.0f)
        samples.push_back({ "Run", mPlayerAnim.RunTime, runWeight * baseScale });
    if (blockWeight > 0.0f)
        samples.push_back({ "Block", mPlayerAnim.BlockTime, blockWeight });
    if (actionWeight > 0.0f)
        samples.push_back({ mPlayerAnim.ActionClip, mPlayerAnim.ActionTime, actionWeight });

    mPlayerSkin.GetFinalTransforms(samples, mPlayerBoneMats);

    SkinnedCB boneCB = {};
    const size_t boneCount = std::min<size_t>(mPlayerBoneMats.size(), 96);
    for (size_t i = 0; i < boneCount; ++i)
        boneCB.gBoneTransforms[i] = mPlayerBoneMats[i];
    mPlayerBonesCB = mLinearAllocator->AllocateConstant(boneCB);
    // S3: bind this frame's palette per item (DrawRenderItems binds it).
    for (RenderItem* item : mPlayerPartItems)
    {
        item->MemHandleToBonesCB = mPlayerBonesCB;
        item->UsesBones = true;
    }

    const float invulnPulse = 0.5f + 0.5f * std::sin(mVisualTime * 22.0f);
    // Dash i-frames should read as a soul dash, not as taking damage.
    const bool blink = mGame.GetInvulnerableRemaining() > 0.0f &&
                       !mGame.IsDashing() && invulnPulse > 0.55f;
    Material* hitMaterial = mMaterials["playerHit"].get();

    // The clips animate in place; the simulation owns ground position and yaw.
    const XMMATRIX world =
        XMMatrixRotationY(mSmoothPlayerYaw) *
        XMMatrixTranslation(player.X, 0.0f, player.Z);

    for (size_t i = 0; i < mPlayerPartItems.size(); ++i)
    {
        mPlayerPartItems[i]->Mat = blink ? hitMaterial : mPlayerPartMats[i];
        StoreWorld(mPlayerPartItems[i], world);
    }
}

void LitShapesApp::TriggerPlayerAction(const std::string& clipName)
{
    if (!mUseSkinnedPlayer || !mPlayerSkin.HasClip(clipName))
        return;

    // S2 priority: Death > Hit > Attack > Dash > Cast.
    auto priority = [](const std::string& name) -> int
    {
        if (name == "Death")
            return 5;
        if (name == "Hit")
            return 4;
        if (name == "Attack")
            return 3;
        if (name == "Dash")
            return 2;
        if (name == "Cast")
            return 1;
        return 0;
    };

    // Death is terminal: it holds its last pose and nothing can interrupt it.
    if (mPlayerAnim.ActionClip == "Death" && clipName != "Death")
        return;

    if (!mPlayerAnim.ActionClip.empty())
    {
        // Hit reactions always interrupt (except Death); other actions never downgrade.
        if (clipName != "Hit" && priority(clipName) <= priority(mPlayerAnim.ActionClip))
            return;
    }

    mPlayerAnim.ActionClip = clipName;
    mPlayerAnim.ActionTime = 0.0f;
    mPlayerAnim.ActionDuration = mPlayerSkin.GetClipDuration(clipName);
    mPlayerAnim.ActionHold = clipName == "Death" && mPlayerAnim.ActionDuration > 0.0f;
    if (mPlayerAnim.ActionDuration <= 0.0f)
    {
        mPlayerAnim.ActionClip.clear();
        mPlayerAnim.ActionHold = false;
    }
}

void LitShapesApp::ResetPlayerAnimation()
{
    mPlayerAnim = PlayerAnimState{};
}
