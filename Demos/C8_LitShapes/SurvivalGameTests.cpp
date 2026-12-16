#include "SurvivalGameTests.h"
#include "SurvivalGame.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#define NOMINMAX
#include <windows.h>

namespace
{
    constexpr float TwoPi = 6.28318530717958647692f;

    float Clampf(float value, float low, float high)
    {
        return value < low ? low : (value > high ? high : value);
    }

    std::string CmdValue(const std::string& cmdLine, const char* key,
                         const std::string& fallback)
    {
        const std::string token(key);
        size_t pos = cmdLine.find(token);
        if (pos == std::string::npos)
            return fallback;

        pos += token.size();
        while (pos < cmdLine.size() && (cmdLine[pos] == '=' || cmdLine[pos] == ' '))
            ++pos;

        size_t end = pos;
        while (end < cmdLine.size() && cmdLine[end] != ' ')
            ++end;
        return cmdLine.substr(pos, end - pos);
    }

    // Targeted parry assertion: a frontal shot must be reflected without
    // damage, while a flank shot must still connect.
    bool RunBlockParryTest()
    {
        SurvivalGame game;
        game.SetStaticColliders({});
        game.SetPylonSpots({});
        game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
        game.SetSeed(424242u);
        game.ResetRun();
        game.StartRun();

        constexpr float dt = SurvivalGame::FixedDt;

        game.SpawnTestFireball(0.0f, 3.0f, 0.0f, -12.0f, -1);
        bool reflected = false;
        for (int i = 0; i < 240; ++i)
        {
            game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false, 0.0f, 1.0f);
            const SurvivalGame::Fireball& fireball = game.GetFireball(0);
            if (!fireball.Active)
                break;
            if (fireball.Reflected)
            {
                reflected = true;
                break;
            }
        }
        const bool tookNoDamage = game.GetHealth() == SurvivalGame::MaxHealth;

        // Wait out the guard cooldown before the flank test.
        for (int i = 0; i < 200; ++i)
            game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false, 0.0f, 1.0f);

        const int healthBefore = game.GetHealth();
        game.SpawnTestFireball(3.0f, 0.0f, -12.0f, 0.0f, -1);
        for (int i = 0; i < 240; ++i)
            game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false, 0.0f, 1.0f);
        const bool sideHit = game.GetHealth() < healthBefore;

        return reflected && tookNoDamage && sideHit;
    }

    // M5 regression: the warden must telegraph and connect a charge, and the
    // lich must drop a curse and lob ghost fire. Both are placed explicitly so
    // the check does not depend on how fast the bot finishes the run.
    bool RunEliteTest()
    {
        constexpr float dt = SurvivalGame::FixedDt;

        bool wardenOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(5150u);
            game.ResetRun();
            game.StartRun();
            game.SpawnTestWarden(0.0f, 5.0f);

            bool windup = false;
            bool charge = false;
            int playerHits = 0;
            for (int i = 0; i < 360; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    const SurvivalGame::Event& event = game.GetEvents()[e];
                    if (event.Type == SurvivalGame::EventType::WardenWindup)
                        windup = true;
                    else if (event.Type == SurvivalGame::EventType::WardenCharge)
                        charge = true;
                    else if (event.Type == SurvivalGame::EventType::PlayerHit)
                        ++playerHits;
                }
            }
            wardenOk = windup && charge && playerHits >= 1;
        }

        bool lichOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(6161u);
            game.ResetRun();
            game.StartRun();
            game.SpawnTestLich(0.0f, 15.0f);

            bool hex = false;
            bool bolt = false;
            for (int i = 0; i < 720; ++i) // 6 s
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    const SurvivalGame::Event& event = game.GetEvents()[e];
                    if (event.Type == SurvivalGame::EventType::HexSpawned)
                        hex = true;
                    else if (event.Type == SurvivalGame::EventType::LichBoltFired)
                        bolt = true;
                }
            }
            lichOk = hex && bolt;
        }

        return wardenOk && lichOk;
    }

    // Input regression: an edge-triggered melee request raised on a render
    // frame with no fixed step must survive until a step consumes it.
    bool RunInputLatchTest()
    {
        SurvivalGame game;
        game.SetStaticColliders({});
        game.SetPylonSpots({});
        game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
        game.SetSeed(31337u);
        game.ResetRun();
        game.StartRun();

        constexpr float dt = SurvivalGame::FixedDt;
        bool swung = false;
        for (int i = 0; i < 8; ++i)
        {
            // dt / 4 means most calls do not run a fixed step.
            game.Advance(dt * 0.25f, 0.0f, 0.0f, false, i == 0, false,
                         false, false, 0.0f, 1.0f);
            for (int e = 0; e < game.GetEventCount(); ++e)
            {
                if (game.GetEvents()[e].Type == SurvivalGame::EventType::MeleeSwung)
                    swung = true;
            }
        }
        return swung;
    }

    // M6/M7 regression: a broken pylon freezes the sim into the shop, and the
    // final pylon starts the boss whose health phases end in victory.
    int RunShopBossTest()
    {
        constexpr float dt = SurvivalGame::FixedDt;

        bool shopOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 3.0f }, { 40.0f, 40.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(7171u);
            game.ResetRun();
            game.StartRun();

            for (int i = 0; i < 600; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, true, false,
                             false, false, 0.0f, 1.0f);
                if (game.GetPhase() == SurvivalGame::GamePhase::Choosing)
                    break;
            }

            const bool opened =
                game.GetPhase() == SurvivalGame::GamePhase::Choosing;
            const float frozenTime = game.GetSurvivalTime();
            for (int i = 0; i < 120; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
            }
            const bool frozen = game.GetSurvivalTime() == frozenTime;
            game.ContinueShopping();
            const bool resumed =
                game.GetPhase() == SurvivalGame::GamePhase::Purify;
            shopOk = opened && frozen && resumed;
        }

        bool bossOk = false;
        bool interpOk = false;
        bool introClearOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 3.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(8181u);
            game.ResetRun();
            game.StartRun();

            bool introBoltInjected = false;
            for (int i = 0; i < 900; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, true, false,
                             false, false, 0.0f, 1.0f);
                if (game.GetPhase() == SurvivalGame::GamePhase::BossIntro &&
                    !introBoltInjected)
                {
                    // Zero velocity keeps it alive through the whole intro.
                    game.SpawnTestBolt(0.0f, -20.0f, 0.0f, 0.0f);
                    introBoltInjected = true;
                }
                if (game.GetPhase() == SurvivalGame::GamePhase::Choosing)
                    game.ContinueShopping();
                if (game.GetPhase() == SurvivalGame::GamePhase::BossFight &&
                    game.IsBossActive())
                {
                    break;
                }
                if (game.GetState() != SurvivalGame::RunState::Playing)
                    break;
            }

            const bool fighting =
                game.GetPhase() == SurvivalGame::GamePhase::BossFight &&
                game.IsBossActive();
            if (fighting)
            {
                bool boltsCleared = introBoltInjected;
                for (int i = 0; i < SurvivalGame::MaxBolts; ++i)
                {
                    if (game.GetBolt(i).Active)
                        boltsCleared = false;
                }
                introClearOk = boltsCleared;

                // Let the boss finish its 0.9 s rise before testing phases.
                for (int i = 0; i < 130; ++i)
                {
                    game.Advance(dt, 0.0f, 0.0f, false, false, false,
                                 false, false, 0.0f, 1.0f);
                }

                // QA-01: every fixed step must snapshot the boss so render
                // interpolation uses [previous, current], not [origin, current].
                // Move the knight so the idle boss has to stalk.
                for (int i = 0; i < 30; ++i)
                {
                    game.Advance(dt, 1.0f, 0.0f, false, false, false,
                                 false, false, 1.0f, 0.0f);
                }

                const SurvivalGame::Boss beforeStep = game.GetBoss();
                game.Advance(dt, 1.0f, 0.0f, false, false, false,
                             false, false, 1.0f, 0.0f);
                const SurvivalGame::Boss afterStep = game.GetBoss();
                const bool snapshotOk =
                    std::fabs(afterStep.PrevX - beforeStep.X) <= 1e-4f &&
                    std::fabs(afterStep.PrevZ - beforeStep.Z) <= 1e-4f;
                const bool bossMoved =
                    std::fabs(afterStep.X - afterStep.PrevX) +
                    std::fabs(afterStep.Z - afterStep.PrevZ) > 1e-4f;

                const auto renderMatches = [&](float alpha)
                {
                    const SurvivalGame::Boss raw = game.GetBoss();
                    const SurvivalGame::Boss render = game.GetBossRender();
                    const float renderAlpha =
                        Clampf(game.GetRenderAlpha(), 0.0f, 1.0f);
                    const float expectedX =
                        raw.PrevX + (raw.X - raw.PrevX) * renderAlpha;
                    const float expectedZ =
                        raw.PrevZ + (raw.Z - raw.PrevZ) * renderAlpha;
                    return std::fabs(render.X - expectedX) <= 1e-4f &&
                           std::fabs(render.Z - expectedZ) <= 1e-4f &&
                           std::fabs(renderAlpha - alpha) <= 1e-3f;
                };

                // alpha ~0.25 (low refresh) and ~0.9 (high refresh).
                game.Advance(dt * 0.25f, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                const bool lowAlphaOk = renderMatches(0.25f);
                game.Advance(dt * 0.75f, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                game.Advance(dt * 0.90f, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                const bool highAlphaOk = renderMatches(0.90f);
                interpOk = snapshotOk && bossMoved && lowAlphaOk && highAlphaOk;

                game.DamageTestBoss(11);
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                const bool phase2 = game.GetBoss().Phase == 2;

                game.DamageTestBoss(11);
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                const bool phase3 = game.GetBoss().Phase == 3;

                game.DamageTestBoss(20);
                const bool victory =
                    game.GetState() == SurvivalGame::RunState::Victory &&
                    game.GetPhase() == SurvivalGame::GamePhase::Done;
                bossOk = phase2 && phase3 && victory;
            }
        }

        return (shopOk ? 0 : 1) | (bossOk ? 0 : 2) | (interpOk ? 0 : 4) |
               (introClearOk ? 0 : 8);
    }

    // Phase G1 regression: aim-driven facing (swing + guard), parry grace,
    // windup timing/buffering/dash-cancel and boss wall-stagger bonus.
    // Bit 1 = facing/block, bit 2 = melee timing, bit 4 = boss stagger.
    int RunCombatTest()
    {
        constexpr float dt = SurvivalGame::FixedDt;
        int failures = 0;

        // 1) Stationary camera turn: move south (-Z) first, then aim +Z.
        //    Both a +Z pylon swing and a +Z guard parry must connect using
        //    the aim direction, and a chain shot inside ParryGrace must not hurt.
        bool facingOk = false;
        bool blockRadiusOk = false;
        bool graceOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 2.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9101u);
            game.ResetRun();
            game.StartRun();

            for (int i = 0; i < 20; ++i)
            {
                game.Advance(dt, 0.0f, -1.0f, false, false, false, false, false,
                             0.0f, 1.0f);
            }

            const int hpBefore = game.GetPylon(0).Health;
            // A real enemy straight ahead (+Z) must be cut by the aim-driven
            // swing even though the old movement facing was south.
            const SurvivalGame::Player& player = game.GetPlayer();
            // Offset diagonally so the pylon's static collider does not push
            // the skull into the knight while the fan still covers +Z.
            game.SpawnTestSkull(player.X + 1.2f, player.Z + 1.2f);
            game.Advance(dt, 0.0f, 0.0f, false, true, false, false, false,
                         0.0f, 1.0f);
            bool hit = false;
            bool enemyKilled = false;
            int hitStep = -1;
            for (int i = 0; i < 40; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    if (game.GetEvents()[e].Type ==
                        SurvivalGame::EventType::EnemyKilled)
                    {
                        enemyKilled = true;
                    }
                }
                if (game.GetPylon(0).Health < hpBefore)
                {
                    hit = true;
                    hitStep = i + 1;
                    break;
                }
            }
            // Active frames start at 0.07 s (step ~8); 0.16 s is step ~19.
            facingOk = hit && enemyKilled && hitStep >= 6 && hitStep <= 19;
        }
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9102u);
            game.ResetRun();
            game.StartRun();

            // Face -Z first, then guard while aiming +Z.
            for (int i = 0; i < 4; ++i)
            {
                game.Advance(dt, 0.0f, -1.0f, false, false, false, false, false,
                             0.0f, 1.0f);
            }
            game.SpawnTestFireball(0.0f, 3.0f, 0.0f, -12.0f, -1);
            bool reflected = false;
            bool reflectedOutsideBody = false;
            for (int i = 0; i < 60 && !reflected; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false,
                             0.0f, 1.0f);
                for (int f = 0; f < SurvivalGame::MaxFireballs; ++f)
                {
                    const SurvivalGame::Fireball& fireball = game.GetFireball(f);
                    if (fireball.Active && fireball.Reflected)
                    {
                        reflected = true;
                        const SurvivalGame::Player& player = game.GetPlayer();
                        const float dx = fireball.X - player.X;
                        const float dz = fireball.Z - player.Z;
                        // 1.9 m shield radius must catch it before the old
                        // 1.0 m body circle could have.
                        if (dx * dx + dz * dz > 1.3f * 1.3f)
                            reflectedOutsideBody = true;
                    }
                }
            }
            const bool noHurt = game.GetHealth() == SurvivalGame::MaxHealth;
            const float soulAfterReflect = game.GetSoulMeter01();
            blockRadiusOk = reflected && reflectedOutsideBody && noHurt;

            // Second overlapping frontal shot arrives inside the grace window
            // with the guard released: it must be defused without damage/soul.
            game.SpawnTestFireball(0.0f, 1.7f, 0.0f, -12.0f, -1);
            int secondSlot = -1;
            for (int f = 0; f < SurvivalGame::MaxFireballs; ++f)
            {
                const SurvivalGame::Fireball& fireball = game.GetFireball(f);
                if (fireball.Active && !fireball.Reflected)
                    secondSlot = f;
            }
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);
            bool secondDefused = false;
            if (secondSlot >= 0)
            {
                const SurvivalGame::Fireball& second = game.GetFireball(secondSlot);
                secondDefused = !second.Active && !second.Reflected;
            }
            graceOk = secondDefused &&
                      game.GetHealth() == SurvivalGame::MaxHealth &&
                      game.GetSoulMeter01() == soulAfterReflect;
        }
        if (!(facingOk && blockRadiusOk && graceOk))
            failures |= 1;

        // 2) Melee windup timing, buffer consumption and dash cancellation.
        bool windupOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 2.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9201u);
            game.ResetRun();
            game.StartRun();

            const int hp0 = game.GetPylon(0).Health;
            game.Advance(dt, 0.0f, 0.0f, false, true, false, false, false,
                         0.0f, 1.0f);
            const bool noEarlyHit = game.GetPylon(0).Health == hp0;
            int hitSteps = 0;
            int hpPrev = hp0;
            for (int i = 0; i < 40; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
                const int hp = game.GetPylon(0).Health;
                if (hp < hpPrev)
                {
                    ++hitSteps;
                    hpPrev = hp;
                }
            }
            windupOk = noEarlyHit && hitSteps == 1 && hpPrev == hp0 - 1;
        }
        bool bufferOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 2.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9202u);
            game.ResetRun();
            game.StartRun();

            game.Advance(dt, 0.0f, 0.0f, false, true, false, false, false,
                         0.0f, 1.0f);
            int guardSteps = 0;
            while (game.GetMeleeCooldownRemaining() > SurvivalGame::MeleeBufferWindow &&
                   guardSteps < 200)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
                ++guardSteps;
            }
            // Single-frame buffered press arrives in the last 0.14 s.
            game.Advance(dt, 0.0f, 0.0f, false, true, false, false, false,
                         0.0f, 1.0f);
            bool swungOnBufferPress = false;
            for (int e = 0; e < game.GetEventCount(); ++e)
            {
                if (game.GetEvents()[e].Type == SurvivalGame::EventType::MeleeSwung)
                    swungOnBufferPress = true;
            }

            int autoSwings = 0;
            const int hpBefore = game.GetPylon(0).Health;
            for (int i = 0; i < 140; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    if (game.GetEvents()[e].Type == SurvivalGame::EventType::MeleeSwung)
                        ++autoSwings;
                }
            }
            bufferOk = !swungOnBufferPress && autoSwings == 1 &&
                       game.GetPylon(0).Health == hpBefore - 1;
        }
        bool dashCancelOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 2.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9203u);
            game.ResetRun();
            game.StartRun();

            const int hp0 = game.GetPylon(0).Health;
            game.Advance(dt, 0.0f, 0.0f, false, true, false, false, false,
                         0.0f, 1.0f);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);
            // Dash during the windup: the swing is cancelled, no damage.
            game.Advance(dt, 0.0f, 0.0f, true, false, false, false, false,
                         0.0f, 1.0f);
            for (int i = 0; i < 60; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
            }
            dashCancelOk = game.GetPylon(0).Health == hp0 &&
                           game.GetMeleePhase() == SurvivalGame::MeleePhase::Idle;
        }
        if (!(windupOk && bufferOk && dashCancelOk))
            failures |= 2;

        // 3) Boss wall stagger: charge into a static collider triggers 2.2 s
        //    WallStagger + event, and melee damage is +1 during the stagger.
        bool staggerOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({ { 0.0f, 4.0f, 0.5f } });
            game.SetPylonSpots({ { 0.0f, 3.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9301u);
            game.ResetRun();
            game.StartRun();

            game.DamageTestPylon(0, 99);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);
            bool reachedIntro = game.GetPhase() == SurvivalGame::GamePhase::BossIntro;

            // Walk away from the centre during the intro so the charge path
            // toward +Z stays clear of the knight.
            for (int i = 0; i < 190; ++i)
            {
                game.Advance(dt, 1.0f, 0.0f, false, false, false, false, false,
                             1.0f, 0.0f);
            }
            const bool fighting =
                game.GetPhase() == SurvivalGame::GamePhase::BossFight &&
                game.IsBossActive();
            for (int i = 0; i < 110 && fighting; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             1.0f, 0.0f);
            }

            game.StartTestBossCharge(0.0f, 1.0f);
            bool staggered = false;
            bool staggerEvent = false;
            for (int i = 0; i < 120; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             1.0f, 0.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    if (game.GetEvents()[e].Type ==
                        SurvivalGame::EventType::BossStaggered)
                    {
                        staggerEvent = true;
                    }
                }
                if (game.GetBoss().State == SurvivalGame::BossState::WallStagger)
                {
                    staggered = true;
                    break;
                }
            }

            bool bonusOk = false;
            if (staggered)
            {
                const int hpBefore = game.GetBoss().Health;
                for (int i = 0; i < 220; ++i)
                {
                    const SurvivalGame::Boss& boss = game.GetBoss();
                    const SurvivalGame::Player& player = game.GetPlayer();
                    const float dx = boss.X - player.X;
                    const float dz = boss.Z - player.Z;
                    const float dist = std::sqrt(dx * dx + dz * dz);
                    if (dist > 3.5f)
                    {
                        game.Advance(dt, dx / dist, dz / dist, false, false,
                                     false, false, false, dx, dz);
                        continue;
                    }
                    game.Advance(dt, 0.0f, 0.0f, false, true, false, false, false,
                                 dx, dz);
                    for (int k = 0; k < 40; ++k)
                    {
                        if (game.GetBoss().State !=
                            SurvivalGame::BossState::WallStagger)
                            break;
                        game.Advance(dt, 0.0f, 0.0f, false, false, false, false,
                                     false, dx, dz);
                        if (game.GetBoss().Health < hpBefore)
                            break;
                    }
                    const int drop = hpBefore - game.GetBoss().Health;
                    bonusOk = game.GetBoss().State ==
                                  SurvivalGame::BossState::WallStagger &&
                              drop == 2;
                    break;
                }
            }
            staggerOk = reachedIntro && fighting && staggered && staggerEvent && bonusOk;
        }
        if (!staggerOk)
            failures |= 4;

        return failures;
    }

    // Phase G2 regression: perfect parry resonance on a nearby pylon (+1 cut,
    // melee burst +2 total and knockback), plus bidirectional hex slowing.
    int RunSynergyTest()
    {
        constexpr float dt = SurvivalGame::FixedDt;
        int failures = 0;

        bool resonanceOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 8.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Standard);
            game.SetSeed(9501u);
            game.ResetRun();
            game.StartRun();
            // Chase zombie parked next to the pylon so the resonance burst
            // has a target to shove away (takes zombie slot 0).
            game.SpawnTestZombie(0.0f, 9.2f);

            game.SpawnTestFireball(0.0f, 3.0f, 0.0f, -12.0f, -1);
            bool resonated = false;
            bool perfect = false;
            for (int i = 0; i < 90 && !resonated; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false,
                             0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    const SurvivalGame::Event& event = game.GetEvents()[e];
                    if (event.Type == SurvivalGame::EventType::PerfectBlock)
                        perfect = true;
                    else if (event.Type == SurvivalGame::EventType::PylonResonated)
                        resonated = true;
                }
            }
            const bool resonanceCut =
                game.GetPylon(0).Health == 5 &&
                game.GetPylon(0).ResonanceTimer > 0.0f;

            bool inRange = false;
            for (int i = 0; i < 120; ++i)
            {
                const SurvivalGame::Player& player = game.GetPlayer();
                const SurvivalGame::Pylon& pylon = game.GetPylon(0);
                const float dx = pylon.X - player.X;
                const float dz = pylon.Z - player.Z;
                const float dist = std::sqrt(dx * dx + dz * dz);
                if (dist <= 3.1f)
                {
                    inRange = true;
                    break;
                }
                game.Advance(dt, dx / dist, dz / dist, false, false, false,
                             false, false, dx, dz);
            }

            const int hpBeforeSwing = game.GetPylon(0).Health;
            game.Advance(dt, 0.0f, 0.0f, false, true, false, false, false,
                         0.0f, 1.0f);
            bool burst = false;
            bool pushed = false;
            for (int i = 0; i < 40 && !burst; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    if (game.GetEvents()[e].Type ==
                        SurvivalGame::EventType::PylonResonanceBurst)
                    {
                        burst = true;
                    }
                }
                if (burst)
                {
                    const SurvivalGame::Zombie& zombie = game.GetZombie(0);
                    const SurvivalGame::Pylon& pylon = game.GetPylon(0);
                    const float dx = zombie.X - pylon.X;
                    const float dz = zombie.Z - pylon.Z;
                    const float len = std::sqrt(dx * dx + dz * dz);
                    const float outward = len > 1e-4f
                        ? (zombie.VelX * dx + zombie.VelZ * dz) / len
                        : 0.0f;
                    pushed = zombie.Active &&
                             zombie.Phase == SurvivalGame::ZombiePhase::Recover &&
                             outward > 1.0f;
                }
            }
            resonanceOk = perfect && resonated && resonanceCut && inRange &&
                          burst && pushed &&
                          game.GetPylon(0).Health == hpBeforeSwing - 2 &&
                          game.GetPylon(0).ResonanceTimer <= 0.0f;
        }
        if (!resonanceOk)
            failures |= 1;

        auto zombieTravel = [dt](bool withHex)
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9601u);
            game.ResetRun();
            game.StartRun();
            game.SpawnTestZombie(0.0f, 5.0f);
            if (withHex)
            {
                game.SpawnTestHex(0.0f, 5.0f,
                                  SurvivalGame::HexWarnTime + 0.2f);
            }
            const float startZ = game.GetZombie(0).Z;
            for (int i = 0; i < 120; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
            }
            return startZ - game.GetZombie(0).Z;
        };
        const float openTravel = zombieTravel(false);
        const float hexTravel = zombieTravel(true);
        const bool hexOk = openTravel > 0.5f && hexTravel > 0.1f &&
                           hexTravel < openTravel * 0.80f;
        if (!hexOk)
            failures |= 2;

        return failures;
    }

    // Phase G3 regression: one core card per shop, reroll/mend sinks, maxed
    // cards excluded from deals, and the three behavior signets.
    // Bits: 1 shop flow, 2 reroll/max, 4 riposte, 8 volatile, 16 veil.
    int RunShopTest()
    {
        constexpr float dt = SurvivalGame::FixedDt;
        int failures = 0;

        auto openShop = [dt](SurvivalGame& game, uint32_t seed, int shards)
        {
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 10.0f }, { 0.0f, -10.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Standard);
            game.SetSeed(seed);
            game.ResetRun();
            game.StartRun();
            game.AddTestShards(shards);
            game.DamageTestPylon(0, 99);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);
        };

        bool shopOk = false;
        {
            SurvivalGame game;
            openShop(game, 9701u, 50);
            const bool choosing = game.GetPhase() == SurvivalGame::GamePhase::Choosing;
            bool offersOk = true;
            for (int i = 0; i < 3; ++i)
            {
                const SurvivalGame::UpgradeOffer& offer = game.GetUpgradeOffer(i);
                if (!offer.Valid)
                    offersOk = false;
                for (int j = i + 1; j < 3; ++j)
                {
                    const SurvivalGame::UpgradeOffer& other = game.GetUpgradeOffer(j);
                    if (other.Valid && other.Kind == offer.Kind)
                        offersOk = false;
                }
            }
            const int cost0 = game.GetUpgradeCost(0);
            const bool firstBuy = game.TryBuyUpgrade(0);
            const bool secondBuyRejected = !game.TryBuyUpgrade(1);
            const bool shardsCharged = game.GetShards() == 50 - cost0;
            const bool rerollAfterCoreRejected = !game.TryRerollShop();

            game.SetTestHealth(1);
            const int shardsBeforeMend = game.GetShards();
            const bool mend = game.TryMendInShop();
            const bool healed = game.GetHealth() == 2;
            const bool mendAgainRejected = !game.TryMendInShop();
            const bool mendCharged =
                game.GetShards() == shardsBeforeMend - SurvivalGame::ShopMendCost;

            game.ContinueShopping();
            const bool resumed = game.GetPhase() == SurvivalGame::GamePhase::Purify &&
                                 !game.IsShopCoreBought();
            shopOk = choosing && offersOk && firstBuy && secondBuyRejected &&
                     shardsCharged && rerollAfterCoreRejected && mend &&
                     healed && mendAgainRejected && mendCharged && resumed;
        }
        if (!shopOk)
            failures |= 1;

        bool rerollOk = false;
        {
            SurvivalGame game;
            openShop(game, 9702u, 50);
            const bool canBefore = game.CanRerollShop();
            SurvivalGame::UpgradeKind prev[3] = {};
            for (int i = 0; i < 3; ++i)
                prev[i] = game.GetUpgradeOffer(i).Kind;

            const bool r1 = game.TryRerollShop();
            const bool cost1 = game.GetShards() == 48;
            bool disjoint = true;
            bool unique = true;
            for (int i = 0; i < 3; ++i)
            {
                const SurvivalGame::UpgradeOffer& offer = game.GetUpgradeOffer(i);
                if (!offer.Valid)
                    unique = false;
                for (int j = 0; j < 3; ++j)
                {
                    if (offer.Kind == prev[j])
                        disjoint = false;
                }
                for (int j = 0; j < i; ++j)
                {
                    if (offer.Kind == game.GetUpgradeOffer(j).Kind)
                        unique = false;
                }
            }
            const bool r2 = game.TryRerollShop();
            const bool cost2 = game.GetShards() == 45;
            const bool buy = game.TryBuyUpgrade(0);
            const bool r3Rejected = !game.TryRerollShop();
            rerollOk = canBefore && r1 && cost1 && disjoint && unique &&
                       r2 && cost2 && buy && r3Rejected;
        }

        bool maxOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 10.0f }, { 0.0f, -10.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Standard);
            game.SetSeed(9703u);
            game.ResetRun();
            game.StartRun();
            for (int i = 0; i < 4; ++i)
                game.GrantTestUpgrade(SurvivalGame::UpgradeKind::Blade);
            for (int i = 0; i < 2; ++i)
            {
                game.GrantTestUpgrade(SurvivalGame::UpgradeKind::Riposte);
                game.GrantTestUpgrade(SurvivalGame::UpgradeKind::VolatileReturn);
            }
            const bool caps =
                game.GetUpgradeLevel(SurvivalGame::UpgradeKind::Blade) == 3 &&
                game.GetUpgradeLevel(SurvivalGame::UpgradeKind::Riposte) == 1 &&
                game.GetUpgradeLevel(SurvivalGame::UpgradeKind::VolatileReturn) == 1;
            game.AddTestShards(100);
            game.DamageTestPylon(0, 99);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);
            bool excluded = game.GetPhase() == SurvivalGame::GamePhase::Choosing;
            for (int rerolls = 0; rerolls < 4 && excluded; ++rerolls)
            {
                for (int i = 0; i < 3; ++i)
                {
                    const SurvivalGame::UpgradeOffer& offer = game.GetUpgradeOffer(i);
                    if (!offer.Valid)
                    {
                        excluded = false;
                        break;
                    }
                    if (offer.Kind == SurvivalGame::UpgradeKind::Blade ||
                        offer.Kind == SurvivalGame::UpgradeKind::Riposte ||
                        offer.Kind == SurvivalGame::UpgradeKind::VolatileReturn)
                    {
                        excluded = false;
                    }
                    for (int j = 0; j < i; ++j)
                    {
                        if (offer.Kind == game.GetUpgradeOffer(j).Kind)
                            excluded = false;
                    }
                }
                if (rerolls < 3 && !game.TryRerollShop())
                    excluded = false;
            }
            maxOk = caps && excluded;
        }
        if (!(rerollOk && maxOk))
            failures |= 2;

        // Riposte Seal: perfect parry arms the next swing for +1 damage,
        // wider reach (hits from beyond base range) and a forced recover.
        bool riposteOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9801u);
            game.ResetRun();
            game.StartRun();
            game.GrantTestUpgrade(SurvivalGame::UpgradeKind::Riposte);
            game.SpawnTestWarden(1.5f, 2.2f);
            game.SpawnTestFireball(0.0f, 3.0f, 0.0f, -12.0f, -1);

            bool reflected = false;
            for (int i = 0; i < 80 && !reflected; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false,
                             0.0f, 1.0f);
                for (int f = 0; f < SurvivalGame::MaxFireballs; ++f)
                {
                    const SurvivalGame::Fireball& fireball = game.GetFireball(f);
                    if (fireball.Active && fireball.Reflected)
                        reflected = true;
                }
            }
            const bool armed = game.GetRiposteRemaining() > 3.0f;
            const int hp0 = game.GetWarden(0).Health;
            game.Advance(dt, 0.0f, 0.0f, false, true, false, false, false,
                         0.0f, 1.0f);
            bool hit = false;
            for (int i = 0; i < 40; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
                if (game.GetWarden(0).Health < hp0)
                {
                    hit = true;
                    break;
                }
            }
            riposteOk = reflected && armed && hit &&
                        game.GetWarden(0).Health == hp0 - 2 &&
                        game.GetWarden(0).Phase ==
                            SurvivalGame::WardenPhase::Recover &&
                        game.GetRiposteRemaining() <= 0.0f;
        }
        if (!riposteOk)
            failures |= 4;

        // Volatile Return: the reflected shot kills a 2 HP zombie main target
        // (1 + 1 blast) and chips a second zombie within 2.6 m.
        bool volatileOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9802u);
            game.ResetRun();
            game.StartRun();
            game.GrantTestUpgrade(SurvivalGame::UpgradeKind::VolatileReturn);
            game.SpawnTestZombie(0.0f, -6.0f);
            game.SpawnTestZombie(2.0f, -6.0f);
            game.SpawnTestFireball(0.0f, 3.0f, 0.0f, -12.0f, 0);

            bool reflected = false;
            for (int i = 0; i < 80 && !reflected; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false,
                             0.0f, 1.0f);
                for (int f = 0; f < SurvivalGame::MaxFireballs; ++f)
                {
                    const SurvivalGame::Fireball& fireball = game.GetFireball(f);
                    if (fireball.Active && fireball.Reflected)
                        reflected = true;
                }
            }
            bool blastEvent = false;
            bool killedFirst = false;
            bool hurtSecond = false;
            for (int i = 0; i < 150; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                             0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    if (game.GetEvents()[e].Type ==
                        SurvivalGame::EventType::BoltBurst)
                    {
                        blastEvent = true;
                    }
                }
                if (!game.GetZombie(0).Active)
                    killedFirst = true;
                if (game.GetZombie(1).Active &&
                    game.GetZombie(1).Health == 1)
                {
                    hurtSecond = true;
                }
                if (killedFirst && hurtSecond)
                    break;
            }
            volatileOk = reflected && blastEvent && killedFirst && hurtSecond;
        }
        if (!volatileOk)
            failures |= 8;

        // Veil Conduit: dashing through fire consumes it for soul and both
        // cooldown refunds, at most once per dash.
        bool veilOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9803u);
            game.ResetRun();
            game.StartRun();
            game.GrantTestUpgrade(SurvivalGame::UpgradeKind::VeilConduit);
            game.Advance(dt, 0.0f, 0.0f, false, false, true, false, false,
                         1.0f, 0.0f);
            const float boltAfterShot = game.GetBoltCooldownRemaining();
            game.SpawnTestFireball(1.0f, 0.0f, 0.0f, 0.0f, -1);
            game.SpawnTestFireball(1.1f, 0.05f, 0.0f, 0.0f, -1);
            const float soulBefore = game.GetSoulMeter01();

            game.Advance(dt, 1.0f, 0.0f, true, false, false, false, false,
                         1.0f, 0.0f);
            const float soulAfter = game.GetSoulMeter01();
            const float boltAfter = game.GetBoltCooldownRemaining();
            const float dashAfter = game.GetDashCooldownRemaining();
            bool bothGone = true;
            for (int f = 0; f < SurvivalGame::MaxFireballs; ++f)
            {
                if (game.GetFireball(f).Active)
                    bothGone = false;
            }
            veilOk = boltAfterShot > 0.7f &&
                     std::fabs(soulAfter - (soulBefore + 0.22f)) < 0.01f &&
                     boltAfter < 0.50f && boltAfter > 0.40f &&
                     dashAfter > 1.30f && dashAfter < 1.36f &&
                     bothGone &&
                     game.GetHealth() == SurvivalGame::MaxHealth;
        }
        if (!veilOk)
            failures |= 16;

        return failures;
    }

    // Phase G4 regression: seeded guard archetypes, full-pool remote
    // conscription and the guard-wave clear bonus.
    // Bits: 1 archetypes, 2 conscription, 4 clear reward.
    int RunGuardTest()
    {
        constexpr float dt = SurvivalGame::FixedDt;
        int failures = 0;

        bool archetypesOk = true;
        {
            // BoneVolley (Relaxed): 2 skulls with 0.6 s fast volley, no risen.
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 8.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9901u);
            game.ResetRun();
            game.StartRun();
            game.SetTestPylonArchetype(0, SurvivalGame::PylonArchetype::BoneVolley);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);

            int guardSkulls = 0;
            int guardZombies = 0;
            bool quick = true;
            bool nearPylon = true;
            for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
            {
                const SurvivalGame::Enemy& enemy = game.GetEnemy(i);
                if (!enemy.Active || enemy.GuardPylonIndex != 0)
                    continue;
                ++guardSkulls;
                if (enemy.Phase != SurvivalGame::EnemyPhase::Reposition ||
                    enemy.AttackCooldown < 0.59f || enemy.AttackCooldown > 0.61f)
                {
                    quick = false;
                }
                const SurvivalGame::Pylon& pylon = game.GetPylon(0);
                const float dist = std::sqrt(
                    (enemy.X - pylon.X) * (enemy.X - pylon.X) +
                    (enemy.Z - pylon.Z) * (enemy.Z - pylon.Z));
                if (dist < 5.0f || dist > 12.0f)
                    nearPylon = false;
            }
            for (int i = 0; i < SurvivalGame::MaxZombies; ++i)
            {
                const SurvivalGame::Zombie& zombie = game.GetZombie(i);
                if (zombie.Active && zombie.GuardPylonIndex == 0)
                    ++guardZombies;
            }
            const bool boneOk = guardSkulls == 2 && guardZombies == 0 && quick &&
                                nearPylon && game.GetPylon(0).GuardSpawned == 2;
            archetypesOk = archetypesOk && boneOk;
        }
        {
            // RisenPack (Standard): 3 risen around the pylon, no extra skulls.
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 8.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Standard);
            game.SetSeed(9902u);
            game.ResetRun();
            game.StartRun();
            game.SetTestPylonArchetype(0, SurvivalGame::PylonArchetype::RisenPack);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);

            int guardZombies = 0;
            bool nearPylon = true;
            for (int i = 0; i < SurvivalGame::MaxZombies; ++i)
            {
                const SurvivalGame::Zombie& zombie = game.GetZombie(i);
                if (!zombie.Active || zombie.GuardPylonIndex != 0)
                    continue;
                ++guardZombies;
                const SurvivalGame::Pylon& pylon = game.GetPylon(0);
                const float dist = std::sqrt(
                    (zombie.X - pylon.X) * (zombie.X - pylon.X) +
                    (zombie.Z - pylon.Z) * (zombie.Z - pylon.Z));
                if (dist < 4.0f || dist > 10.0f)
                    nearPylon = false;
            }
            int guardSkulls = 0;
            for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
            {
                const SurvivalGame::Enemy& enemy = game.GetEnemy(i);
                if (enemy.Active && enemy.GuardPylonIndex == 0)
                    ++guardSkulls;
            }
            archetypesOk = archetypesOk && guardZombies == 3 && guardSkulls == 0 &&
                           nearPylon && game.GetPylon(0).GuardSpawned == 3;
        }
        {
            // HexWard: hex under the knight's feet + at the pylon, and 1+1 guards.
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 8.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9903u);
            game.ResetRun();
            game.StartRun();
            game.SetTestPylonArchetype(0, SurvivalGame::PylonArchetype::HexWard);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);

            bool hexAtPlayer = false;
            bool hexAtPylon = false;
            int activeHexes = 0;
            for (int i = 0; i < SurvivalGame::MaxHexes; ++i)
            {
                const SurvivalGame::HexZone& hex = game.GetHex(i);
                if (!hex.Active)
                    continue;
                ++activeHexes;
                const float playerDist = std::sqrt(hex.X * hex.X + hex.Z * hex.Z);
                const SurvivalGame::Pylon& pylon = game.GetPylon(0);
                const float pylonDist = std::sqrt(
                    (hex.X - pylon.X) * (hex.X - pylon.X) +
                    (hex.Z - pylon.Z) * (hex.Z - pylon.Z));
                if (playerDist < 0.3f)
                    hexAtPlayer = true;
                if (pylonDist < 0.3f)
                    hexAtPylon = true;
            }
            int guardSkulls = 0;
            int guardZombies = 0;
            for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
            {
                const SurvivalGame::Enemy& enemy = game.GetEnemy(i);
                if (enemy.Active && enemy.GuardPylonIndex == 0)
                    ++guardSkulls;
            }
            for (int i = 0; i < SurvivalGame::MaxZombies; ++i)
            {
                const SurvivalGame::Zombie& zombie = game.GetZombie(i);
                if (zombie.Active && zombie.GuardPylonIndex == 0)
                    ++guardZombies;
            }
            archetypesOk = archetypesOk && activeHexes == 2 &&
                           hexAtPlayer && hexAtPylon &&
                           guardSkulls == 1 && guardZombies == 1 &&
                           game.GetPylon(0).GuardSpawned == 2;
        }
        if (!archetypesOk)
            failures |= 1;

        // Full pools: guard must conscript the farthest ambient slots.
        bool conscriptionOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 8.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Standard);
            game.SetSeed(9904u);
            game.ResetRun();
            game.StartRun();
            // Standard tier 0 has 3 near skulls; fill slots 3-5 far away and
            // fill all 3 zombie slots far away so both pools are full.
            game.SpawnTestSkull(0.0f, 40.0f);
            game.SpawnTestSkull(4.0f, 40.0f);
            game.SpawnTestSkull(-4.0f, 40.0f);
            game.SpawnTestZombie(0.0f, 44.0f);
            game.SpawnTestZombie(4.0f, 44.0f);
            game.SpawnTestZombie(-4.0f, 44.0f);
            game.SetTestPylonArchetype(0, SurvivalGame::PylonArchetype::BoneVolley);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);

            int guardSkulls = 0;
            int guardZombies = 0;
            bool guardsNearPylon = true;
            int farSkulls = 0;
            int farZombies = 0;
            const SurvivalGame::Pylon& pylon = game.GetPylon(0);
            for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
            {
                const SurvivalGame::Enemy& enemy = game.GetEnemy(i);
                if (!enemy.Active)
                    continue;
                const float pylonDist = std::sqrt(
                    (enemy.X - pylon.X) * (enemy.X - pylon.X) +
                    (enemy.Z - pylon.Z) * (enemy.Z - pylon.Z));
                if (enemy.GuardPylonIndex == 0)
                {
                    ++guardSkulls;
                    if (pylonDist > 13.0f)
                        guardsNearPylon = false;
                }
                const float playerDist = std::sqrt(enemy.X * enemy.X +
                                                   enemy.Z * enemy.Z);
                if (playerDist > 30.0f)
                    ++farSkulls;
            }
            for (int i = 0; i < SurvivalGame::MaxZombies; ++i)
            {
                const SurvivalGame::Zombie& zombie = game.GetZombie(i);
                if (!zombie.Active)
                    continue;
                const float pylonDist = std::sqrt(
                    (zombie.X - pylon.X) * (zombie.X - pylon.X) +
                    (zombie.Z - pylon.Z) * (zombie.Z - pylon.Z));
                if (zombie.GuardPylonIndex == 0)
                {
                    ++guardZombies;
                    if (pylonDist > 13.0f)
                        guardsNearPylon = false;
                }
                const float playerDist = std::sqrt(zombie.X * zombie.X +
                                                   zombie.Z * zombie.Z);
                if (playerDist > 30.0f)
                    ++farZombies;
            }
            conscriptionOk = guardSkulls == 2 && guardZombies == 1 &&
                             guardsNearPylon && farSkulls == 1 &&
                             farZombies == 2 &&
                             game.GetPylon(0).GuardSpawned == 3 &&
                             game.GetActiveEnemyCount() == 6 &&
                             game.GetActiveZombieCount() == 3;
        }
        if (!conscriptionOk)
            failures |= 2;

        // Clearing every guard drops +2 bonus shards and +150 score.
        bool rewardOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 8.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(9905u);
            game.ResetRun();
            game.StartRun();
            game.SetTestPylonArchetype(0, SurvivalGame::PylonArchetype::BoneVolley);
            game.Advance(dt, 0.0f, 0.0f, false, false, false, false, false,
                         0.0f, 1.0f);

            int guardIdx[2] = { -1, -1 };
            int guardCount = 0;
            for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
            {
                const SurvivalGame::Enemy& enemy = game.GetEnemy(i);
                if (enemy.Active && enemy.GuardPylonIndex == 0 && guardCount < 2)
                    guardIdx[guardCount++] = i;
            }
            const int scoreBefore = game.GetScore();
            int pickupsBefore = 0;
            for (int i = 0; i < SurvivalGame::MaxPickups; ++i)
            {
                if (game.GetPickup(i).Active)
                    ++pickupsBefore;
            }

            game.DamageTestEnemy(guardIdx[0], 5);
            bool clearedAfterFirst = false;
            for (int e = 0; e < game.GetEventCount(); ++e)
            {
                if (game.GetEvents()[e].Type ==
                    SurvivalGame::EventType::GuardWaveCleared)
                {
                    clearedAfterFirst = true;
                }
            }
            int pickupsAfterFirst = 0;
            for (int i = 0; i < SurvivalGame::MaxPickups; ++i)
            {
                if (game.GetPickup(i).Active)
                    ++pickupsAfterFirst;
            }

            game.DamageTestEnemy(guardIdx[1], 5);
            bool clearedAfterSecond = false;
            for (int e = 0; e < game.GetEventCount(); ++e)
            {
                if (game.GetEvents()[e].Type ==
                    SurvivalGame::EventType::GuardWaveCleared)
                {
                    clearedAfterSecond = true;
                }
            }
            int pickupsAfterSecond = 0;
            for (int i = 0; i < SurvivalGame::MaxPickups; ++i)
            {
                if (game.GetPickup(i).Active)
                    ++pickupsAfterSecond;
            }
            const int scoreDelta = game.GetScore() - scoreBefore;
            const SurvivalGame::Pylon& pylon = game.GetPylon(0);
            rewardOk = guardCount == 2 && !clearedAfterFirst &&
                       clearedAfterSecond &&
                       pickupsAfterFirst == pickupsBefore + 1 &&
                       pickupsAfterSecond == pickupsAfterFirst + 3 &&
                       scoreDelta == 2 * SurvivalGame::ScoreSkullKill +
                                         SurvivalGame::ScoreGuardWaveCleared &&
                       pylon.GuardCleared && pylon.GuardAlive == 0 &&
                       pylon.GuardKilled == 2;
        }
        if (!rewardOk)
            failures |= 4;

        return failures;
    }

    int RunSelfTest(const std::string& cmdLine)
    {
        const uint32_t seed = (uint32_t)std::strtoul(
            CmdValue(cmdLine, "--seed", "20261209").c_str(), nullptr, 10);
        const float seconds = (float)std::atof(
            CmdValue(cmdLine, "--seconds", "180").c_str());
        const int preset = std::atoi(CmdValue(cmdLine, "--preset", "1").c_str());

        // M9-3: explicit score/time/event bounds per preset so "score in a sane
        // range" is falsifiable. Values are the 2026-12-10 M7 numbers measured
        // over seeds 20261209 / 424242 / 777; widen only when the design
        // changes, never to hide a failure.
        struct ScoreBound
        {
            int MinScore;
            int MaxScore;
            float MinTime;
            float MaxTime;
            int MinPylons;
            int MinBossKills;
        };
        static const ScoreBound bounds[3] = {
            // Relaxed: 3/3 victories, 64.5-66.5 s.
            { 4000, 12000, 40.0f, 200.0f, 3, 1 },
            // Standard: 2/3 victories, 74.3-74.5 s.
            { 3500, 12000, 30.0f, 200.0f, 3, 0 },
            // Nightmare: 2/3 victories, 20.0-83.5 s (seed 777 dies early).
            { 1000, 14000, 10.0f, 200.0f, 1, 0 },
        };
        const ScoreBound& bound =
            bounds[preset < 0 ? 1 : (preset > 2 ? 1 : preset)];

        std::vector<SurvivalGame::PylonSpot> spots;
        for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
        {
            const float angle = TwoPi * (float)i / (float)SurvivalGame::MaxPylons + 0.37f;
            spots.push_back({ std::cos(angle) * 44.0f, std::sin(angle) * 44.0f });
        }

        auto runOnce = [&]()
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots(spots);
            return game.RunHeadless(seconds, SurvivalGame::FixedDt, seed, preset, true);
        };

        const SurvivalGame::SimStats a = runOnce();
        const SurvivalGame::SimStats b = runOnce();
        const bool deterministic = a.StateHash == b.StateHash;
        const bool blockParry = RunBlockParryTest();
        const bool inputLatch = RunInputLatchTest();
        const bool elite = RunEliteTest();
        const int shopBoss = RunShopBossTest();
        const int combat = RunCombatTest();
        const int synergy = RunSynergyTest();
        const int shop = RunShopTest();
        const int guard = RunGuardTest();

        // M9-3: explicit, falsifiable score/time/event bounds (see bounds table).
        const bool thresholdsOk =
            a.Score >= bound.MinScore && a.Score <= bound.MaxScore &&
            a.SurvivalTime >= bound.MinTime && a.SurvivalTime <= bound.MaxTime &&
            a.PylonsDestroyed >= bound.MinPylons &&
            a.BossKills >= bound.MinBossKills;

        std::ostringstream out;
        out << "SELFTEST seed=" << seed
            << " preset=" << preset
            << " seconds=" << seconds << "\n";
        out << "  kills=" << a.Kills
            << " pylons=" << a.PylonsDestroyed
            << " hits=" << a.Hits
            << " bolts=" << a.BoltsFired
            << " melee=" << a.MeleeSwings
            << " guardReq=" << a.GuardRequests
            << " guards=" << a.Guards
            << " blocks=" << a.Blocks
            << " reflects=" << a.Reflects
            << " ultimates=" << a.Ultimates
            << " wardens=" << a.WardensKilled
            << " liches=" << a.LichesKilled
            << " shards=" << a.Shards
            << " upgrades=" << a.Upgrades
            << " boss=" << a.BossKills
            << " score=" << a.Score
            << " time=" << a.SurvivalTime
            << " victory=" << (a.Victory ? 1 : 0) << "\n";
        out << "  hashA=" << a.StateHash << " hashB=" << b.StateHash << "\n";
        out << "  DETERMINISM " << (deterministic ? "PASS" : "FAIL") << "\n";
        out << "  BLOCKTEST " << (blockParry ? "PASS" : "FAIL") << "\n";
        out << "  INPUTTEST " << (inputLatch ? "PASS" : "FAIL") << "\n";
        out << "  M5TEST " << (elite ? "PASS" : "FAIL") << "\n";
        out << "  M6M7TEST " << (shopBoss == 0 ? "PASS" : "FAIL")
            << " shop=" << ((shopBoss & 1) ? "FAIL" : "PASS")
            << " boss=" << ((shopBoss & 2) ? "FAIL" : "PASS")
            << " interp=" << ((shopBoss & 4) ? "FAIL" : "PASS")
            << " clear=" << ((shopBoss & 8) ? "FAIL" : "PASS") << "\n";
        out << "  COMBATTEST " << (combat == 0 ? "PASS" : "FAIL")
            << " facing=" << ((combat & 1) ? "FAIL" : "PASS")
            << " melee=" << ((combat & 2) ? "FAIL" : "PASS")
            << " stagger=" << ((combat & 4) ? "FAIL" : "PASS") << "\n";
        out << "  SYNERGYTEST " << (synergy == 0 ? "PASS" : "FAIL")
            << " resonance=" << ((synergy & 1) ? "FAIL" : "PASS")
            << " hex=" << ((synergy & 2) ? "FAIL" : "PASS") << "\n";
        out << "  SHOPTEST " << (shop == 0 ? "PASS" : "FAIL")
            << " core=" << ((shop & 1) ? "FAIL" : "PASS")
            << " reroll=" << ((shop & 2) ? "FAIL" : "PASS")
            << " riposte=" << ((shop & 4) ? "FAIL" : "PASS")
            << " volatile=" << ((shop & 8) ? "FAIL" : "PASS")
            << " veil=" << ((shop & 16) ? "FAIL" : "PASS") << "\n";
        out << "  GUARDTEST " << (guard == 0 ? "PASS" : "FAIL")
            << " archetypes=" << ((guard & 1) ? "FAIL" : "PASS")
            << " conscript=" << ((guard & 2) ? "FAIL" : "PASS")
            << " reward=" << ((guard & 4) ? "FAIL" : "PASS") << "\n";
        out << "  THRESHOLDS " << (thresholdsOk ? "PASS" : "FAIL")
            << " score=" << a.Score << " in [" << bound.MinScore << ","
            << bound.MaxScore << "]"
            << " time=" << a.SurvivalTime << " in [" << bound.MinTime << ","
            << bound.MaxTime << "]"
            << " pylons=" << a.PylonsDestroyed << ">=" << bound.MinPylons
            << " boss=" << a.BossKills << ">=" << bound.MinBossKills << "\n";

        const std::string text = out.str();
        std::ofstream fout("selftest_result.txt", std::ios::trunc);
        if (fout)
            fout << text;

        OutputDebugStringA(text.c_str());
        if (AttachConsole(ATTACH_PARENT_PROCESS))
        {
            fputs(text.c_str(), stdout);
            fflush(stdout);
            FreeConsole();
        }

        return (deterministic && blockParry && inputLatch && elite &&
                shopBoss == 0 && combat == 0 && synergy == 0 && shop == 0 &&
                guard == 0 && thresholdsOk) ? 0 : 2;
    }
}

int RunSurvivalGameSelfTest(const std::string& cmdLine)
{
    return RunSelfTest(cmdLine);
}
