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

using Microsoft::WRL::ComPtr;
using namespace DirectX;
using namespace DirectX::PackedVector;
using namespace appdetail;

void LitShapesApp::UpdateEnemyVisuals()
{
    for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
    {
        const SurvivalGame::Enemy enemy = mGame.GetEnemyRender(i);
        const bool charging = enemy.Active &&
            enemy.Phase == SurvivalGame::EnemyPhase::Windup;

        mChargeItems[i]->Visible = charging;
        mTelegraphItems[i]->Visible = charging;
        if (!charging)
            continue;

        const float forwardX = -std::sin(enemy.Yaw);
        const float forwardZ = -std::cos(enemy.Yaw);
        const float chargeScale = 0.32f + 0.30f * enemy.ChargeProgress;

        XMMATRIX chargeWorld =
            XMMatrixScaling(chargeScale, chargeScale, chargeScale) *
            XMMatrixTranslation(enemy.X + forwardX * 0.95f, 1.23f, enemy.Z + forwardZ * 0.95f);
        StoreWorld(mChargeItems[i], chargeWorld);

        // A finished charge can wait for the global fire interval. Pulse it so the
        // player reads "about to fire" instead of "stuck at full charge".
        const float readyPulse = (enemy.ChargeProgress >= 1.0f)
            ? 0.85f + 0.55f * (0.5f + 0.5f * std::sin(mVisualTime * 26.0f))
            : 1.0f;
        mChargeItems[i]->FxParams.x = readyPulse;
        mChargeItems[i]->FxParams.z = enemy.ChargeProgress;

        XMMATRIX telegraphWorld =
            XMMatrixScaling(4.6f, 4.6f, 1.0f) *
            XMMatrixRotationX(XM_PIDIV2) *
            XMMatrixTranslation(enemy.AimX, 0.018f, enemy.AimZ);
        StoreWorld(mTelegraphItems[i], telegraphWorld);
        mTelegraphItems[i]->FxParams.x = 0.9f * readyPulse;
        mTelegraphItems[i]->FxParams.z = enemy.ChargeProgress;
    }
}

void LitShapesApp::UpdateZombieVisuals(float dt)
{
    const int activeCount = mGame.GetActiveZombieCount();

    for (int i = 0; i < SurvivalGame::MaxZombies; ++i)
    {
        ZombieActor& actor = mZombieActors[(size_t)i];
        const SurvivalGame::Zombie zombie = mGame.GetZombieRender(i);
        const bool active = i < activeCount && zombie.Active;

        auto hideActor = [&]()
        {
            for (RenderItem* item : actor.Parts)
                item->Visible = false;
            for (int e = 0; e < 2; ++e)
                actor.Eyes[e]->Visible = false;
        };

        auto placeBody = [&](const XMMATRIX& root)
        {
            if (mUseZombieModel)
            {
                for (RenderItem* item : actor.Parts)
                {
                    item->Visible = true;
                    StoreWorld(item, root);
                }
            }
            else
            {
                // Torso, head, left leg, right leg (primitive fallback layout).
                for (size_t p = 0; p < actor.Parts.size(); ++p)
                {
                    XMMATRIX local;
                    switch (p)
                    {
                    case 0:
                        local = XMMatrixScaling(0.42f, 0.55f, 0.30f) *
                                XMMatrixTranslation(0.0f, 1.10f, 0.0f);
                        break;
                    case 1:
                        local = XMMatrixScaling(0.22f, 0.24f, 0.22f) *
                                XMMatrixTranslation(0.0f, 1.55f, 0.10f);
                        break;
                    case 2:
                        local = XMMatrixScaling(0.14f, 0.62f, 0.16f) *
                                XMMatrixTranslation(-0.12f, 0.32f, 0.0f);
                        break;
                    default:
                        local = XMMatrixScaling(0.14f, 0.62f, 0.16f) *
                                XMMatrixTranslation(0.12f, 0.32f, 0.0f);
                        break;
                    }
                    actor.Parts[p]->Visible = true;
                    StoreWorld(actor.Parts[p], local * root);
                }
            }
        };

        if (!active)
        {
            if (actor.DeathTimer <= 0.0f)
            {
                hideActor();
                continue;
            }

            // Reverse of the rise-out-of-the-ground spawn animation: the body
            // sinks back under the soil while its eyes go dark.
            actor.DeathTimer = std::max(0.0f, actor.DeathTimer - dt);
            const float progress = 1.0f - actor.DeathTimer;
            const float sink = -1.7f * SmoothStep01(progress);

            const XMMATRIX root =
                XMMatrixRotationZ(0.20f * progress) *
                XMMatrixRotationX(0.12f + 0.45f * progress) *
                XMMatrixRotationY(actor.DeathYaw) *
                XMMatrixTranslation(actor.DeathX, sink, actor.DeathZ);
            placeBody(root);

            const float eyeLocalX[2] = { -0.052f, 0.052f };
            for (int e = 0; e < 2; ++e)
            {
                RenderItem* eye = actor.Eyes[e];
                if (progress >= 0.8f)
                {
                    eye->Visible = false;
                    continue;
                }

                XMMATRIX eyeWorld =
                    XMMatrixScaling(0.070f, 0.048f, 0.048f) *
                    XMMatrixTranslation(eyeLocalX[e], 1.462f, 0.372f) *
                    root;
                eye->Visible = true;
                StoreWorld(eye, eyeWorld);
                eye->FxParams.x = 2.2f * (1.0f - progress);
            }
            continue;
        }

        actor.DeathTimer = 0.0f;

        // The risen claw their way up out of the soil during the spawn phase.
        float rise = 0.0f;
        if (zombie.Phase == SurvivalGame::ZombiePhase::Spawning)
        {
            const float t = Clampf(zombie.SpawnTimer / SurvivalGame::ZombieSpawnTime,
                                   0.0f, 1.0f);
            rise = -1.7f * (1.0f - SmoothStep01(t));
        }

        float deltaYaw = zombie.Yaw - actor.SmoothYaw;
        while (deltaYaw > Pi)
            deltaYaw -= TwoPi;
        while (deltaYaw < -Pi)
            deltaYaw += TwoPi;
        actor.SmoothYaw += deltaYaw * (1.0f - std::exp(-10.0f * std::max(dt, 0.0f)));

        const float speed = std::sqrt(zombie.VelX * zombie.VelX + zombie.VelZ * zombie.VelZ);
        const float walkT = Clampf(speed / 4.0f, 0.0f, 1.0f);
        const float bob = walkT * 0.05f * std::fabs(std::sin(mVisualTime * 6.0f + (float)i * 2.0f)) +
                          (1.0f - walkT) * 0.012f * std::sin(mVisualTime * 2.0f + (float)i);
        const float tilt = 0.06f * std::sin(mVisualTime * 7.0f + (float)i * 1.7f) * walkT;

        const XMMATRIX root =
            XMMatrixRotationZ(tilt) *
            XMMatrixRotationX(0.12f) *
            XMMatrixRotationY(actor.SmoothYaw) *
            XMMatrixTranslation(zombie.X, rise + bob, zombie.Z);

        placeBody(root);

        // Glowing eyes sit on the (hunched) face, slightly proud of the skull.
        const float eyeLocalX[2] = { -0.052f, 0.052f };
        const float flash = zombie.HitFlash > 0.0f
            ? zombie.HitFlash / 0.15f
            : 0.0f;
        for (int e = 0; e < 2; ++e)
        {
            XMMATRIX eyeWorld =
                XMMatrixScaling(0.070f, 0.048f, 0.048f) *
                XMMatrixTranslation(eyeLocalX[e], 1.462f, 0.372f) *
                root;
            RenderItem* eye = actor.Eyes[e];
            eye->Visible = true;
            StoreWorld(eye, eyeWorld);
            eye->FxParams.x = 2.2f + 7.0f * flash;
        }
    }
}

// S3: advances a skinned warden's clip state machine and uploads its per-actor
// bone palette. SkinnedData::GetFinalTransforms already returns transposed
// matrices for the shader, so they are copied without another transpose.
void LitShapesApp::UpdateSkinnedWardenAnim(int index, ModelActor& actor,
                                           const SurvivalGame::Warden* warden,
                                           bool dying, float deathProgress,
                                           float animDt)
{
    if (!mUseSkinnedWarden || !mWardenSkin.HasClip("Stalk"))
        return;

    WardenAnimState& anim = mWardenAnim[(size_t)index];
    std::string targetClip;
    float targetTime = 0.0f;

    if (dying)
    {
        targetClip = "Death";
        const float duration = mWardenSkin.GetClipDuration("Death");
        targetTime = Clampf(deathProgress, 0.0f, 1.0f) * duration;
        anim.HitTimer = 0.0f;
    }
    else
    {
        // A fresh hit (HitFlash rising edge) plays the one-shot Hit clip.
        if (warden != nullptr)
        {
            if (warden->HitFlash > anim.PrevHitFlash + 1e-4f && mWardenSkin.HasClip("Hit"))
                anim.HitTimer = mWardenSkin.GetClipDuration("Hit");
            anim.PrevHitFlash = warden->HitFlash;
        }
        anim.HitTimer = std::max(0.0f, anim.HitTimer - animDt);
        anim.StalkTime += animDt;

        const float hitDuration = mWardenSkin.GetClipDuration("Hit");
        if (anim.HitTimer > 0.0f && hitDuration > 0.0f)
        {
            targetClip = "Hit";
            targetTime = Clampf(hitDuration - anim.HitTimer, 0.0f, hitDuration);
        }
        else if (warden != nullptr)
        {
            switch (warden->Phase)
            {
            case SurvivalGame::WardenPhase::Spawning:
                targetClip = "Spawn";
                targetTime = Clampf(warden->SpawnTimer, 0.0f,
                                    mWardenSkin.GetClipDuration("Spawn"));
                break;
            case SurvivalGame::WardenPhase::Windup:
                targetClip = "Windup";
                targetTime = Clampf(warden->PhaseTimer, 0.0f,
                                    mWardenSkin.GetClipDuration("Windup"));
                break;
            case SurvivalGame::WardenPhase::Charge:
                targetClip = "Charge";
                targetTime = Clampf(warden->PhaseTimer, 0.0f,
                                    mWardenSkin.GetClipDuration("Charge"));
                break;
            case SurvivalGame::WardenPhase::Recover:
                targetClip = "Recover";
                // Wall recover lasts 1.7 s: hold the last frame until it ends.
                targetTime = Clampf(warden->PhaseTimer, 0.0f,
                                    mWardenSkin.GetClipDuration("Recover"));
                break;
            case SurvivalGame::WardenPhase::Stalk:
            default:
            {
                targetClip = "Stalk";
                const float duration = mWardenSkin.GetClipDuration("Stalk");
                targetTime = duration > 0.0f ? std::fmod(anim.StalkTime, duration) : 0.0f;
                break;
            }
            }
        }
        if (targetClip.empty() || !mWardenSkin.HasClip(targetClip))
            targetClip = "Stalk";
    }

    if (targetClip != anim.Clip)
    {
        anim.PrevClip = anim.Clip;
        anim.PrevTime = anim.Time;
        anim.Clip = targetClip;
        anim.Time = targetTime;
        anim.Fade = 0.0f;
    }
    else
    {
        anim.Time = targetTime;
    }
    if (anim.Fade < 1.0f)
        anim.Fade = std::min(1.0f, anim.Fade + (animDt > 0.0f ? animDt / 0.10f : 0.0f));

    std::vector<AnimationSample> samples;
    samples.reserve(2);
    const bool hasPrev = anim.Fade < 1.0f && !anim.PrevClip.empty() &&
                         mWardenSkin.HasClip(anim.PrevClip);
    if (hasPrev)
    {
        samples.push_back({ anim.Clip, anim.Time, anim.Fade });
        samples.push_back({ anim.PrevClip, anim.PrevTime, 1.0f - anim.Fade });
    }
    else
    {
        samples.push_back({ anim.Clip, anim.Time, 1.0f });
    }

    mWardenSkin.GetFinalTransforms(samples, mWardenBoneMats);

    SkinnedCB boneCB = {};
    const size_t boneCount = std::min<size_t>(mWardenBoneMats.size(), 96);
    for (size_t b = 0; b < boneCount; ++b)
        boneCB.gBoneTransforms[b] = mWardenBoneMats[b];
    const DirectX::SharedGraphicsResource handle(
        mLinearAllocator->AllocateConstant(boneCB));
    for (RenderItem* item : actor.Parts)
    {
        item->MemHandleToBonesCB = handle;
        item->UsesBones = true;
    }
}

void LitShapesApp::UpdateWardenVisuals(float dt)
{
    const int activeCount = mGame.GetActiveWardenCount();
    const float animDt = (mGame.GetState() == SurvivalGame::RunState::Paused) ? 0.0f : dt;

    for (int i = 0; i < SurvivalGame::MaxWardens; ++i)
    {
        ModelActor& actor = mWardenActors[(size_t)i];
        const SurvivalGame::Warden warden = mGame.GetWardenRender(i);
        const bool active = i < activeCount && warden.Active;

        auto hideActor = [&]()
        {
            for (RenderItem* item : actor.Parts)
                item->Visible = false;
            for (int e = 0; e < 2; ++e)
            {
                if (actor.Eyes[e] != nullptr)
                    actor.Eyes[e]->Visible = false;
            }
        };

        auto placeBody = [&](const XMMATRIX& root)
        {
            if (mUseWardenModel || mUseSkinnedWarden)
            {
                for (RenderItem* item : actor.Parts)
                {
                    item->Visible = true;
                    StoreWorld(item, root);
                }
            }
            else
            {
                for (size_t p = 0; p < actor.Parts.size(); ++p)
                {
                    XMMATRIX local;
                    switch (p)
                    {
                    case 0:
                        local = XMMatrixScaling(0.95f, 1.50f, 0.60f) *
                                XMMatrixTranslation(0.0f, 1.75f, 0.0f);
                        break;
                    case 1:
                        local = XMMatrixScaling(0.50f, 0.55f, 0.50f) *
                                XMMatrixTranslation(0.0f, 3.05f, 0.0f);
                        break;
                    case 2:
                        local = XMMatrixScaling(0.10f, 2.40f, 0.10f) *
                                XMMatrixTranslation(0.80f, 1.35f, 0.0f);
                        break;
                    default:
                        local = XMMatrixScaling(1.05f, 1.00f, 0.75f) *
                                XMMatrixTranslation(0.0f, 0.55f, 0.0f);
                        break;
                    }
                    actor.Parts[p]->Visible = true;
                    StoreWorld(actor.Parts[p], local * root);
                }
            }
        };

        // Ground telegraph: a stretched quad along the locked charge line.
        RenderItem* telegraph = mWardenTelegraphs[i];
        const bool warning = active &&
            (warden.Phase == SurvivalGame::WardenPhase::Windup ||
             warden.Phase == SurvivalGame::WardenPhase::Charge);
        telegraph->Visible = warning;
        if (warning)
        {
            // Matches the real 14.4 m warden charge travel (16 m/s * 0.9 s).
            constexpr float length = 14.5f;
            const float dirX = warden.ChargeDirX;
            const float dirZ = warden.ChargeDirZ;
            const float yaw = std::atan2(dirX, dirZ);
            StoreWorld(telegraph,
                       XMMatrixScaling(1.7f, length, 1.0f) *
                       XMMatrixRotationX(XM_PIDIV2) *
                       XMMatrixRotationY(yaw) *
                       XMMatrixTranslation(warden.X + dirX * (length * 0.5f), 0.025f,
                                           warden.Z + dirZ * (length * 0.5f)));
            const bool charging = warden.Phase == SurvivalGame::WardenPhase::Charge;
            telegraph->FxParams.x = charging ? 1.35f : 0.9f;
            telegraph->FxParams.z = charging ? 1.0f
                : Clampf(warden.PhaseTimer / SurvivalGame::WardenWindupTime,
                         0.0f, 1.0f);
        }

        if (!active)
        {
            if (actor.DeathTimer <= 0.0f)
            {
                hideActor();
                continue;
            }

            actor.DeathTimer = std::max(0.0f, actor.DeathTimer - dt);
            const float progress = 1.0f - actor.DeathTimer;
            const float sink = -2.4f * SmoothStep01(progress);

            const XMMATRIX root =
                XMMatrixRotationZ(0.18f * progress) *
                XMMatrixRotationX(0.10f + 0.40f * progress) *
                XMMatrixRotationY(actor.DeathYaw) *
                XMMatrixTranslation(actor.DeathX, sink, actor.DeathZ);
            placeBody(root);
            if (mUseSkinnedWarden)
                UpdateSkinnedWardenAnim(i, actor, nullptr, true, progress, animDt);
            for (int e = 0; e < 2; ++e)
            {
                if (actor.Eyes[e] != nullptr)
                    actor.Eyes[e]->Visible = false;
            }
            continue;
        }

        actor.DeathTimer = 0.0f;

        float rise = 0.0f;
        if (warden.Phase == SurvivalGame::WardenPhase::Spawning)
        {
            const float t = Clampf(warden.SpawnTimer / SurvivalGame::WardenSpawnTime,
                                   0.0f, 1.0f);
            rise = -2.4f * (1.0f - SmoothStep01(t));
        }

        float deltaYaw = warden.Yaw - actor.SmoothYaw;
        while (deltaYaw > Pi)
            deltaYaw -= TwoPi;
        while (deltaYaw < -Pi)
            deltaYaw += TwoPi;
        actor.SmoothYaw += deltaYaw * (1.0f - std::exp(-9.0f * std::max(dt, 0.0f)));

        const float speed = std::sqrt(warden.VelX * warden.VelX + warden.VelZ * warden.VelZ);
        const float walkT = Clampf(speed / SurvivalGame::WardenStalkSpeed, 0.0f, 1.0f);
        const float bob = walkT * 0.06f * std::fabs(std::sin(mVisualTime * 5.0f + (float)i * 1.9f));
        const float lean = warden.Phase == SurvivalGame::WardenPhase::Charge ? 0.32f
                          : (warden.Phase == SurvivalGame::WardenPhase::Windup ? 0.18f : 0.06f);

        const XMMATRIX root =
            XMMatrixRotationX(lean) *
            XMMatrixRotationY(actor.SmoothYaw) *
            XMMatrixTranslation(warden.X, rise + bob, warden.Z);
        placeBody(root);

        const float flash = warden.HitFlash > 0.0f ? warden.HitFlash / 0.15f : 0.0f;
        if (mUseSkinnedWarden)
        {
            UpdateSkinnedWardenAnim(i, actor, &warden, false, 0.0f, animDt);

            // Emissive rune/eye parts pulse during windup/charge and on hit.
            const bool chargingPhase =
                warden.Phase == SurvivalGame::WardenPhase::Windup ||
                warden.Phase == SurvivalGame::WardenPhase::Charge;
            const float chargePulse = chargingPhase
                ? 0.65f + 0.35f * std::sin(mVisualTime * 10.0f + (float)i * 1.3f)
                : 0.0f;
            for (RenderItem* item : actor.Parts)
            {
                if (item->Mat == nullptr || item->Mat->EmissiveStrength <= 0.0f)
                    continue;
                item->FxParams.x = item->Mat->EmissiveStrength * (1.0f + 0.8f * chargePulse) +
                                   6.0f * flash;
            }
            continue;
        }

        const float chargeGlow =
            (warden.Phase == SurvivalGame::WardenPhase::Windup ||
             warden.Phase == SurvivalGame::WardenPhase::Charge) ? 1.8f : 0.0f;
        for (int e = 0; e < 2; ++e)
        {
            XMMATRIX eyeWorld =
                XMMatrixScaling(0.095f, 0.060f, 0.050f) *
                XMMatrixTranslation(-0.13f + 0.26f * (float)e, 3.03f, 0.27f) *
                root;
            RenderItem* eye = actor.Eyes[e];
            if (eye == nullptr)
                continue;
            eye->Visible = true;
            StoreWorld(eye, eyeWorld);
            eye->FxParams.x = 2.4f + chargeGlow + 6.0f * flash;
        }
    }
}

void LitShapesApp::UpdateLichVisuals(float dt)
{
    const int activeCount = mGame.GetActiveLichCount();

    for (int i = 0; i < SurvivalGame::MaxLiches; ++i)
    {
        ModelActor& actor = mLichActors[(size_t)i];
        const SurvivalGame::Lich lich = mGame.GetLichRender(i);
        const bool active = i < activeCount && lich.Active;

        auto hideActor = [&]()
        {
            for (RenderItem* item : actor.Parts)
                item->Visible = false;
            for (int e = 0; e < 2; ++e)
                actor.Eyes[e]->Visible = false;
        };

        auto placeBody = [&](const XMMATRIX& root)
        {
            if (mUseLichModel)
            {
                for (RenderItem* item : actor.Parts)
                {
                    item->Visible = true;
                    StoreWorld(item, root);
                }
            }
            else
            {
                for (size_t p = 0; p < actor.Parts.size(); ++p)
                {
                    XMMATRIX local;
                    switch (p)
                    {
                    case 0:
                        local = XMMatrixScaling(0.35f, 1.60f, 0.35f) *
                                XMMatrixTranslation(0.0f, 0.80f, 0.0f);
                        break;
                    case 1:
                        local = XMMatrixScaling(0.28f, 0.25f, 0.28f) *
                                XMMatrixTranslation(0.0f, 1.90f, 0.0f);
                        break;
                    case 2:
                        local = XMMatrixScaling(0.06f, 1.90f, 0.06f) *
                                XMMatrixTranslation(0.45f, 1.00f, 0.10f);
                        break;
                    default:
                        local = XMMatrixScaling(0.16f, 0.16f, 0.16f) *
                                XMMatrixTranslation(0.45f, 2.05f, 0.10f);
                        break;
                    }
                    actor.Parts[p]->Visible = true;
                    StoreWorld(actor.Parts[p], local * root);
                }
            }
        };

        if (!active)
        {
            if (actor.DeathTimer <= 0.0f)
            {
                hideActor();
                continue;
            }

            actor.DeathTimer = std::max(0.0f, actor.DeathTimer - dt);
            const float progress = 1.0f - actor.DeathTimer;
            const float sink = -2.2f * SmoothStep01(progress);

            const XMMATRIX root =
                XMMatrixRotationZ(0.22f * progress) *
                XMMatrixRotationX(0.35f * progress) *
                XMMatrixRotationY(actor.DeathYaw) *
                XMMatrixTranslation(actor.DeathX, 0.45f + sink, actor.DeathZ);
            placeBody(root);
            for (int e = 0; e < 2; ++e)
                actor.Eyes[e]->Visible = false;
            continue;
        }

        actor.DeathTimer = 0.0f;

        float rise = 0.0f;
        if (lich.Phase == SurvivalGame::LichPhase::Spawning)
        {
            const float t = Clampf(lich.SpawnTimer / SurvivalGame::LichSpawnTime,
                                   0.0f, 1.0f);
            rise = -2.2f * (1.0f - SmoothStep01(t));
        }

        float deltaYaw = lich.Yaw - actor.SmoothYaw;
        while (deltaYaw > Pi)
            deltaYaw -= TwoPi;
        while (deltaYaw < -Pi)
            deltaYaw += TwoPi;
        actor.SmoothYaw += deltaYaw * (1.0f - std::exp(-8.0f * std::max(dt, 0.0f)));

        const float hover = 0.45f + 0.06f * std::sin(mVisualTime * 1.7f + (float)i * 2.3f);
        const float sway = 0.035f * std::sin(mVisualTime * 1.3f + (float)i);

        const XMMATRIX root =
            XMMatrixRotationZ(sway) *
            XMMatrixRotationY(actor.SmoothYaw) *
            XMMatrixTranslation(lich.X, hover + rise, lich.Z);
        placeBody(root);

        const float flash = lich.HitFlash > 0.0f ? lich.HitFlash / 0.15f : 0.0f;
        for (int e = 0; e < 2; ++e)
        {
            XMMATRIX eyeWorld =
                XMMatrixScaling(0.060f, 0.046f, 0.040f) *
                XMMatrixTranslation(-0.085f + 0.17f * (float)e, 2.02f, 0.22f) *
                root;
            RenderItem* eye = actor.Eyes[e];
            eye->Visible = true;
            StoreWorld(eye, eyeWorld);
            eye->FxParams.x = 2.0f + 6.0f * flash;
        }
    }
}

void LitShapesApp::UpdateBossVisuals(float dt)
{
    const SurvivalGame::Boss boss = mGame.GetBossRender();
    const bool active = boss.Active;

    const bool chargeWarn = active &&
        (boss.State == SurvivalGame::BossState::ChargeWindup ||
         boss.State == SurvivalGame::BossState::Charge);
    mBossTelegraph->Visible = chargeWarn;
    if (chargeWarn)
    {
        // Matches the real 12.75 m boss charge travel (15 m/s * 0.85 s).
        constexpr float length = 12.8f;
        const float dirX = boss.ChargeDirX;
        const float dirZ = boss.ChargeDirZ;
        const float yaw = std::atan2(dirX, dirZ);
        StoreWorld(mBossTelegraph,
                   XMMatrixScaling(2.6f, length, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixRotationY(yaw) *
                   XMMatrixTranslation(boss.X + dirX * (length * 0.5f), 0.030f,
                                       boss.Z + dirZ * (length * 0.5f)));
        const bool charging = boss.State == SurvivalGame::BossState::Charge;
        mBossTelegraph->FxParams.x = charging ? 1.6f : 1.1f;
        mBossTelegraph->FxParams.z = charging ? 1.0f
            : Clampf(boss.StateTimer / SurvivalGame::BossChargeWindup, 0.0f, 1.0f);
    }

    if (active && boss.State == SurvivalGame::BossState::NovaWindup)
    {
        // Ground warning disc at the true 14 m damage diameter; FxParams.z
        // fills over the 1.2 s charge and the ring brightens with it.
        const float progress = Clampf(
            boss.StateTimer / SurvivalGame::BossNovaWindup, 0.0f, 1.0f);
        mBossNovaRing->Visible = true;
        mBossNovaRing->FxType = 3; // FX_TELEGRAPH
        StoreWorld(mBossNovaRing,
                   XMMatrixScaling(SurvivalGame::BossNovaRadius * 2.0f,
                                   SurvivalGame::BossNovaRadius * 2.0f, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixTranslation(boss.X, 0.045f, boss.Z));
        mBossNovaRing->FxParams.x = 1.0f + 1.1f * progress;
        mBossNovaRing->FxParams.z = progress;
    }
    else if (mBossNovaTimer > 0.0f)
    {
        mBossNovaTimer = std::max(0.0f, mBossNovaTimer - dt);
        const float progress = Clampf(1.0f - mBossNovaTimer / 0.80f, 0.0f, 1.0f);
        const float radius = 2.0f +
            progress * (SurvivalGame::BossNovaRadius - 2.0f);
        mBossNovaRing->Visible = true;
        mBossNovaRing->FxType = 10; // FX_NOVA
        StoreWorld(mBossNovaRing,
                   XMMatrixScaling(radius * 2.0f, radius * 2.0f, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixTranslation(mBossNovaX, 0.045f, mBossNovaZ));
        mBossNovaRing->FxParams.x = 2.4f * (1.0f - progress);
        mBossNovaRing->FxParams.z = progress;
    }
    else
    {
        mBossNovaRing->Visible = false;
    }

    auto hideActor = [&]()
    {
        for (RenderItem* item : mBossActor.Parts)
            item->Visible = false;
        for (int e = 0; e < 2; ++e)
            mBossActor.Eyes[e]->Visible = false;
    };

    auto placeBody = [&](const XMMATRIX& root)
    {
        if (mUseBossModel)
        {
            for (RenderItem* item : mBossActor.Parts)
            {
                item->Visible = true;
                StoreWorld(item, root);
            }
            return;
        }

        for (size_t p = 0; p < mBossActor.Parts.size(); ++p)
        {
            XMMATRIX local;
            switch (p)
            {
            case 0:
                local = XMMatrixScaling(2.20f, 2.40f, 1.10f) *
                        XMMatrixTranslation(0.0f, 2.10f, 0.0f);
                break;
            case 1:
                local = XMMatrixScaling(1.00f, 0.90f, 0.90f) *
                        XMMatrixTranslation(0.0f, 3.80f, 0.0f);
                break;
            case 2:
                local = XMMatrixScaling(1.30f, 0.50f, 0.90f) *
                        XMMatrixTranslation(0.0f, 4.45f, 0.0f);
                break;
            case 3:
                local = XMMatrixScaling(1.40f, 0.80f, 0.90f) *
                        XMMatrixTranslation(0.0f, 0.70f, 0.0f);
                break;
            default:
                local = XMMatrixScaling(0.45f, 0.45f, 0.45f) *
                        XMMatrixTranslation(0.0f, 2.50f, 0.35f);
                break;
            }
            mBossActor.Parts[p]->Visible = true;
            StoreWorld(mBossActor.Parts[p], local * root);
        }
    };

    if (!active)
    {
        if (mBossActor.DeathTimer <= 0.0f)
        {
            hideActor();
            return;
        }

        mBossActor.DeathTimer = std::max(0.0f, mBossActor.DeathTimer - dt);
        const float progress = 1.0f - mBossActor.DeathTimer;
        const float sink = -4.0f * SmoothStep01(progress);

        const XMMATRIX root =
            XMMatrixRotationZ(0.25f * progress) *
            XMMatrixRotationX(0.30f + 0.55f * progress) *
            XMMatrixRotationY(mBossActor.DeathYaw) *
            XMMatrixTranslation(mBossActor.DeathX, sink, mBossActor.DeathZ);
        placeBody(root);
        for (int e = 0; e < 2; ++e)
            mBossActor.Eyes[e]->Visible = false;
        return;
    }

    mBossActor.DeathTimer = 0.0f;

    float deltaYaw = boss.Yaw - mBossActor.SmoothYaw;
    while (deltaYaw > Pi)
        deltaYaw -= TwoPi;
    while (deltaYaw < -Pi)
        deltaYaw += TwoPi;
    mBossActor.SmoothYaw += deltaYaw *
        (1.0f - std::exp(-6.0f * std::max(dt, 0.0f)));

    const float spawnT = Clampf(boss.SpawnTimer / SurvivalGame::BossRiseTime,
                                0.0f, 1.0f);
    const float rise = -3.4f * (1.0f - SmoothStep01(spawnT));
    const float bob = 0.05f * std::sin(mVisualTime * 1.8f);
    const float lean = boss.State == SurvivalGame::BossState::Charge ? 0.30f
                      : (boss.State == SurvivalGame::BossState::ChargeWindup ? 0.16f
                      : (boss.State == SurvivalGame::BossState::NovaWindup ? -0.10f
                      : (boss.State == SurvivalGame::BossState::WallStagger ? 0.44f : 0.04f)));

    const XMMATRIX root =
        XMMatrixRotationX(lean) *
        XMMatrixRotationY(mBossActor.SmoothYaw) *
        XMMatrixTranslation(boss.X, rise + bob, boss.Z);

    Material* core = boss.Phase >= 3 ? mMaterials["bossCore3"].get()
                    : (boss.Phase == 2 ? mMaterials["bossCore2"].get()
                                       : mMaterials["bossCore1"].get());
    const float corePulse = boss.State == SurvivalGame::BossState::WallStagger
        ? 1.9f + 2.4f * (0.5f + 0.5f * std::sin(mVisualTime * 30.0f))
        : 1.9f;
    for (RenderItem* part : mBossCoreParts)
    {
        part->Mat = core;
        part->FxParams.x = corePulse;
    }

    placeBody(root);

    const float flash = boss.HitFlash > 0.0f ? boss.HitFlash / 0.15f : 0.0f;
    // During a wall stagger the core flickers rapidly to advertise the opening.
    const float staggerFlicker = boss.State == SurvivalGame::BossState::WallStagger
        ? 1.8f * (0.5f + 0.5f * std::sin(mVisualTime * 30.0f))
        : 0.0f;
    const float novaGlow = boss.State == SurvivalGame::BossState::NovaWindup ? 2.5f : 0.0f;
    for (int e = 0; e < 2; ++e)
    {
        XMMATRIX eyeWorld =
            XMMatrixScaling(0.16f, 0.09f, 0.07f) *
            XMMatrixTranslation(-0.24f + 0.48f * (float)e, 3.82f, 0.42f) *
            root;
        RenderItem* eye = mBossActor.Eyes[e];
        eye->Mat = core;
        eye->Visible = true;
        StoreWorld(eye, eyeWorld);
        eye->FxParams.x = 2.5f + novaGlow + staggerFlicker + 6.0f * flash;
    }
}

void LitShapesApp::UpdateHexVisuals()
{
    constexpr float totalLifetime = SurvivalGame::HexWarnTime + SurvivalGame::HexActiveTime;

    for (int i = 0; i < SurvivalGame::MaxHexes; ++i)
    {
        const SurvivalGame::HexZone& hex = mGame.GetHex(i);
        RenderItem* item = mHexItems[i];

        item->Visible = hex.Active;
        if (!hex.Active)
            continue;

        const float size = SurvivalGame::HexRadius * 2.0f;
        StoreWorld(item,
                   XMMatrixScaling(size, size, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixTranslation(hex.X, 0.030f, hex.Z));

        const bool warning = hex.Age < SurvivalGame::HexWarnTime;
        item->FxParams.x = warning ? 0.90f : 1.30f;
        item->FxParams.z = Clampf(hex.Age / totalLifetime, 0.0f, 1.0f);
    }
}

void LitShapesApp::UpdatePickupVisuals()
{
    for (int i = 0; i < SurvivalGame::MaxPickups; ++i)
    {
        const SurvivalGame::Pickup pickup = mGame.GetPickup(i);
        RenderItem* core = mPickupCores[i];
        RenderItem* halo = mPickupHalos[i];

        bool visible = pickup.Active;
        if (visible && pickup.Age > SurvivalGame::PickupLifetime - 2.0f)
        {
            // Blink out during the last two seconds before it fades.
            const float blink = std::fmod(pickup.Age * 6.0f, 1.0f);
            visible = blink < 0.6f;
        }

        core->Visible = visible;
        halo->Visible = visible;
        if (!visible)
            continue;

        const float bob = 0.06f * std::sin(mVisualTime * 3.0f + (float)i * 1.3f);
        StoreWorld(core,
                   XMMatrixScaling(0.11f, 0.11f, 0.11f) *
                   XMMatrixTranslation(pickup.X, 0.55f + bob, pickup.Z));
        StoreWorld(halo,
                   XMMatrixScaling(0.30f, 0.30f, 0.30f) *
                   XMMatrixTranslation(pickup.X, 0.55f + bob, pickup.Z));

        core->FxParams.x = 1.6f + 0.35f * std::sin(mVisualTime * 5.0f + (float)i);
        halo->FxParams.x = 0.70f + 0.15f * std::sin(mVisualTime * 4.0f + (float)i);
    }
}

void LitShapesApp::UpdateFireballVisuals()
{
    for (int i = 0; i < SurvivalGame::MaxFireballs; ++i)
    {
        const SurvivalGame::Fireball fireball = mGame.GetFireballRender(i);
        RenderItem* core = mFireballCores[i];
        RenderItem* halo = mFireballHalos[i];

        core->Visible = fireball.Active;
        halo->Visible = fireball.Active;
        if (!fireball.Active)
            continue;

        // Lich ghost fire burns green, boss fire crimson; parried shots revert
        // to the default soul-fire look.
        Material* coreMat = mMaterials["fireCore"].get();
        Material* haloMat = mMaterials["fireHalo"].get();
        if (!fireball.Reflected && fireball.OwnerKind == 1)
        {
            coreMat = mMaterials["lichFire"].get();
            haloMat = mMaterials["lichHalo"].get();
        }
        else if (!fireball.Reflected && fireball.OwnerKind == 2)
        {
            coreMat = mMaterials["bossFire"].get();
            haloMat = mMaterials["bossHalo"].get();
        }
        core->Mat = coreMat;
        halo->Mat = haloMat;

        XMMATRIX coreWorld =
            XMMatrixScaling(0.55f, 0.55f, 0.55f) *
            XMMatrixTranslation(fireball.X, 1.10f, fireball.Z);
        StoreWorld(core, coreWorld);

        XMMATRIX haloWorld =
            XMMatrixScaling(1.35f, 1.35f, 1.35f) *
            XMMatrixTranslation(fireball.X, 1.10f, fireball.Z);
        StoreWorld(halo, haloWorld);
    }
}

void LitShapesApp::UpdateBoltVisuals()
{
    for (int i = 0; i < SurvivalGame::MaxBolts; ++i)
    {
        const SurvivalGame::Bolt bolt = mGame.GetBoltRender(i);
        RenderItem* core = mBoltCores[i];
        RenderItem* halo = mBoltHalos[i];

        core->Visible = bolt.Active;
        halo->Visible = bolt.Active;
        if (!bolt.Active)
            continue;

        StoreWorld(core, XMMatrixScaling(0.48f, 0.48f, 0.48f) *
                          XMMatrixTranslation(bolt.X, 1.02f, bolt.Z));
        StoreWorld(halo, XMMatrixScaling(1.05f, 1.05f, 1.05f) *
                          XMMatrixTranslation(bolt.X, 1.02f, bolt.Z));
    }
}

void LitShapesApp::UpdatePylonVisuals()
{
    const int pylonCount = mGame.GetPylonCount();

    for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
    {
        PylonActor& actor = mPylonActors[(size_t)i];
        const SurvivalGame::Pylon& pylon = mGame.GetPylon(i);
        const bool inUse = i < pylonCount && pylon.InUse;
        const bool alive = inUse && pylon.Alive;

        for (RenderItem* item : actor.Parts)
            item->Visible = alive;

        if (actor.Crystal == nullptr || actor.Ring == nullptr || actor.Scorch == nullptr)
            continue;

        actor.Crystal->Visible = alive;
        actor.Ring->Visible = alive;
        actor.Scorch->Visible = inUse && !alive;
        if (actor.GroundGlow != nullptr)
            actor.GroundGlow->Visible = alive;

        if (!alive)
            continue;

        const float healthRatio = pylon.MaxHealth > 0
            ? Clampf((float)pylon.Health / (float)pylon.MaxHealth, 0.0f, 1.0f)
            : 0.0f;
        const float hitFlash = pylon.HitFlash > 0.0f
            ? pylon.HitFlash / 0.15f
            : 0.0f;
        const float guardFlash = Clampf(mPylonFlash[i] / 1.2f, 0.0f, 1.0f);

        // Resonant pylon: the crystal pulses at 14 Hz and grows; the ground
        // ring doubles in brightness to call for the follow-up blade.
        const bool resonant = pylon.ResonanceTimer > 0.0f;
        const float resonancePulse = resonant
            ? (0.5f + 0.5f * std::sin(mVisualTime * 2.0f * Pi * 14.0f))
            : 0.0f;
        const float crystalPulse = 0.9f + 1.4f * healthRatio +
                                   2.2f * hitFlash + 1.6f * guardFlash +
                                   (resonant ? 2.0f + 2.2f * resonancePulse : 0.0f);
        actor.Crystal->FxParams.x = crystalPulse;
        const float crystalScale = resonant ? (1.0f + 0.24f * resonancePulse) : 1.0f;
        StoreWorld(actor.Crystal,
                   XMMatrixScaling((0.30f + 0.05f * hitFlash) * crystalScale,
                                   (0.44f + 0.07f * hitFlash) * crystalScale,
                                   (0.30f + 0.05f * hitFlash) * crystalScale) *
                   XMMatrixTranslation(pylon.X, 3.16f, pylon.Z));

        actor.Ring->FxParams.x = (0.55f + 0.35f * hitFlash + 0.5f * guardFlash) *
                                 (resonant ? 2.0f : 1.0f) +
                                 (resonant ? 0.5f * resonancePulse : 0.0f);
        actor.Ring->FxParams.z = healthRatio;
        StoreWorld(actor.Ring,
                   XMMatrixScaling(5.4f, 5.4f, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixTranslation(pylon.X, 0.020f, pylon.Z));

        if (actor.GroundGlow != nullptr)
        {
            actor.GroundGlow->Visible = true;
            actor.GroundGlow->FxParams = XMFLOAT4(
                0.16f + 0.16f * healthRatio + 0.30f * hitFlash +
                    (resonant ? 0.22f + 0.18f * resonancePulse : 0.0f),
                0.17f * (float)i, 1.0f, 0.0f);
        }
    }
}

void LitShapesApp::UpdateSlashVisual()
{
    if (mSlashArc == nullptr)
        return;

    const bool visible = mSwingTimer > 0.12f && mSwingTimer <= PlayerSwingDuration;
    mSlashArc->Visible = visible;
    if (!visible)
        return;

    const SurvivalGame::Player& player = mGame.GetPlayer();
    const float progress = Clampf(
        1.0f - (mSwingTimer - 0.12f) / (PlayerSwingDuration - 0.12f), 0.0f, 1.0f);
    // WIDE ARC upgrades grow the visible slash arc with the true hit fan.
    const float slashScale = 5.0f *
        (mGame.GetMeleeRange() / SurvivalGame::MeleeRange);

    StoreWorld(mSlashArc,
               XMMatrixScaling(slashScale, slashScale, 1.0f) *
               XMMatrixRotationX(XM_PIDIV2) *
               XMMatrixRotationY(player.AttackYaw) *
               XMMatrixTranslation(player.X, 0.040f, player.Z));
    mSlashArc->FxParams.x = 1.5f * (1.0f - 0.35f * progress);
    mSlashArc->FxParams.z = progress;
}

void LitShapesApp::UpdateDefenseVisuals()
{
    const SurvivalGame::Player player = mGame.GetPlayerRender();

    if (mShieldArc != nullptr)
    {
        const bool blocking = mGame.IsBlocking();
        mShieldArc->Visible = blocking;
        if (blocking)
        {
            StoreWorld(mShieldArc,
                       XMMatrixScaling(2.9f, 2.4f, 1.0f) *
                       XMMatrixRotationY(player.Yaw) *
                       XMMatrixTranslation(player.X, 1.15f, player.Z));
            const float pulse = 0.85f + 0.15f * std::sin(mVisualTime * 16.0f);
            mShieldArc->FxParams.x = pulse;
            mShieldArc->FxParams.y = mGame.GetBlockCharge01();
        }
    }

    if (mNovaRing != nullptr)
    {
        if (mNovaTimer > 0.0f)
        {
            const float progress = Clampf(1.0f - mNovaTimer / 0.70f, 0.0f, 1.0f);
            const float radius = 3.0f + progress * (SurvivalGame::UltimateRadius - 3.0f);
            mNovaRing->Visible = true;
            StoreWorld(mNovaRing,
                       XMMatrixScaling(radius * 2.0f, radius * 2.0f, 1.0f) *
                       XMMatrixRotationX(XM_PIDIV2) *
                       XMMatrixTranslation(player.X, 0.05f, player.Z));
            mNovaRing->FxParams.x = 2.2f * (1.0f - progress);
            mNovaRing->FxParams.z = progress;
        }
        else
        {
            mNovaRing->Visible = false;
        }
    }
}
