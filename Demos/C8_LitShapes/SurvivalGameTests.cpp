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
                shopBoss == 0 && thresholdsOk) ? 0 : 2;
    }
}

int RunSurvivalGameSelfTest(const std::string& cmdLine)
{
    return RunSelfTest(cmdLine);
}
