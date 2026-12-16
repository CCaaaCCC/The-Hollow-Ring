#pragma once

#include <array>
#include <cstdint>
#include <random>
#include <vector>

// CPU-only survival game simulation. This class intentionally has no D3D12,
// ImGui or audio dependencies so gameplay can be reasoned about and tuned
// independently from rendering.
class SurvivalGame
{
public:
    static constexpr int MaxEnemies = 6;
    static constexpr int MaxZombies = 3;
    static constexpr int MaxWardens = 3;
    static constexpr int MaxLiches = 2;
    static constexpr int MaxHexes = 4;
    static constexpr int MaxPickups = 24;
    static constexpr int MaxFireballs = 12;
    static constexpr int MaxBolts = 4;
    static constexpr int MaxPylons = 6;
    static constexpr int MaxEvents = 128;
    static constexpr int MaxHealth = 3;

    // Fixed-step simulation: frame-rate independent and reproducible.
    static constexpr float FixedDt = 1.0f / 120.0f;
    static constexpr int MaxSubSteps = 8;

    enum class RunState
    {
        Ready,
        Playing,
        Paused,
        GameOver,
        Victory
    };

    // Chosen on the start menu; scales the whole difficulty curve.
    enum class DifficultyPreset
    {
        Relaxed = 0,
        Standard,
        Nightmare
    };

    enum class EnemyPhase
    {
        Spawning,
        Reposition,
        Windup,
        Recover
    };

    enum class ZombiePhase
    {
        Spawning,
        Chase,
        Recover
    };

    enum class EnemyKind
    {
        Skull,
        Warden,
        Lich,
        Boss
    };

    enum class WardenPhase
    {
        Spawning,
        Stalk,
        Windup,
        Charge,
        Recover
    };

    enum class LichPhase
    {
        Spawning,
        Hover
    };

    // Purify is normal play; Choosing freezes the sim for the pylon shop.
    // BossIntro spawns the Hollow King, BossFight is the duel, and Done is
    // reached when the boss is defeated.
    enum class GamePhase
    {
        Purify,
        Choosing,
        BossIntro,
        BossFight,
        Done
    };

    enum class BossState
    {
        Idle,
        ChargeWindup,
        Charge,
        NovaWindup,
        Recover,
        WallStagger
    };

    // Three-stage melee swing: windup (no damage), active sweep (fan hits
    // each target once) and recover (short yaw lock tail).
    enum class MeleePhase
    {
        Idle,
        Windup,
        Active,
        Recover
    };

    // Pylon shop upgrades; levels are per run. Stat cards cap at Lv 3 and the
    // three behavior signets are single-level (Lv 1).
    enum class UpgradeKind
    {
        Blade,
        Reach,
        Bolt,
        Dash,
        Vitality,
        Soul,
        Guard,
        Riposte,
        VolatileReturn,
        VeilConduit,
        Count
    };

    struct UpgradeOffer
    {
        bool Valid = false;
        UpgradeKind Kind = UpgradeKind::Blade;
        int Cost = 0;
    };

    enum class EventType
    {
        ChargeStarted,
        FireballFired,
        PlayerHit,
        PlayerDied,
        ChargeCancelled,
        DashStarted,
        ZombieSpawned,
        FireballBurst,
        MeleeSwung,
        MeleeHit,
        BoltFired,
        BoltBurst,
        ZombieKilled,
        EnemyKilled,
        PylonDamaged,
        PylonDestroyed,
        GuardTriggered,
        VictoryReached,
        BlockStarted,
        BlockSuccess,
        PerfectBlock,
        FireballReflected,
        UltimateCast,
        UltimateHit,
        WardenSpawned,
        WardenWindup,
        WardenCharge,
        WardenHit,
        WardenKilled,
        LichSpawned,
        LichCast,
        HexSpawned,
        HexExpired,
        LichBoltFired,
        LichKilled,
        PickupCollected,
        PickupExpired,
        UpgradeOffered,
        UpgradePurchased,
        UpgradeSkipped,
        BossIntro,
        BossSpawned,
        BossPhaseChanged,
        BossAttack,
        BossNova,
        BossDefeated,
        BossStaggered,
        PylonResonated,
        PylonResonanceBurst,
        GuardWaveCleared
    };

    // Seed-assigned pylon guard archetypes (G4).
    enum class PylonArchetype : uint8_t
    {
        BoneVolley = 0,
        RisenPack = 1,
        HexWard = 2
    };

    struct Event
    {
        EventType Type = EventType::ChargeStarted;
        int EnemyIndex = -1;
        // World position for spatial events (bursts, kills, pylons).
        float X = 0.0f;
        float Z = 0.0f;
    };

    struct Player
    {
        float X = 0.0f;
        float Z = 0.0f;
        // Previous fixed-step position, used by the renderer for interpolation.
        float PrevX = 0.0f;
        float PrevZ = 0.0f;
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Yaw = 0.0f;
        // World facing locked at swing start; the slash arc and hit fan use it.
        float AttackYaw = 0.0f;
        float DashTime = 0.0f;
        float DashCooldown = 0.0f;
        float DashDirX = 0.0f;
        float DashDirZ = 1.0f;
        bool Blocking = false;
        float BlockCooldown = 0.0f;
        float BlockHeldTime = 0.0f;
        float SoulMeter = 0.0f;
    };

    struct Zombie
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float PrevX = 0.0f;
        float PrevZ = 0.0f;
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Yaw = 0.0f;
        float SpawnTimer = 0.0f;
        float PhaseTimer = 0.0f;
        float SwayPhase = 0.0f;
        float HitCooldown = 0.0f;
        int Health = 2;
        float HitFlash = 0.0f;
        ZombiePhase Phase = ZombiePhase::Spawning;
        // Pylon guard wave membership (-1 = ambient enemy).
        int8_t GuardPylonIndex = -1;
    };

    struct Enemy
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float PrevX = 0.0f;
        float PrevZ = 0.0f;
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Yaw = 0.0f;
        float SwayPhase = 0.0f;
        float SpawnTimer = 0.0f;
        float PhaseTimer = 0.0f;
        float AttackCooldown = 0.0f;
        float ChargeProgress = 0.0f;
        float TargetX = 0.0f;
        float TargetZ = 0.0f;
        float AimX = 0.0f;
        float AimZ = 0.0f;
        int Health = 1;
        float HitFlash = 0.0f;
        EnemyPhase Phase = EnemyPhase::Reposition;
        int8_t GuardPylonIndex = -1;
    };

    // Charging melee elite: stalks, telegraphs a line, then dashes straight.
    struct Warden
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float PrevX = 0.0f;
        float PrevZ = 0.0f;
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Yaw = 0.0f;
        float SpawnTimer = 0.0f;
        float PhaseTimer = 0.0f;
        float AttackCooldown = 0.0f;
        float ChargeDirX = 0.0f;
        float ChargeDirZ = 1.0f;
        float HitFlash = 0.0f;
        int Health = 4;
        WardenPhase Phase = WardenPhase::Spawning;
        int8_t GuardPylonIndex = -1;
    };

    // Floating caster: keeps its distance, drops cursed ground and lobs a
    // slow ghost fire that can be parried.
    struct Lich
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float PrevX = 0.0f;
        float PrevZ = 0.0f;
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Yaw = 0.0f;
        float SpawnTimer = 0.0f;
        float HexCooldown = 0.0f;
        float BoltCooldown = 0.0f;
        float HitFlash = 0.0f;
        int Health = 3;
        LichPhase Phase = LichPhase::Spawning;
        int8_t GuardPylonIndex = -1;
    };

    // Cursed circle on the ground: 1.4 s warning, then 4 s of slow.
    struct HexZone
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float Age = 0.0f;
    };

    // Soul shard dropped by kills; drifts to the knight inside the magnet ring.
    struct Pickup
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float Age = 0.0f;
    };

    // Final boss: three health phases and a deterministic skill rotation.
    // One constant feeds the default HP, SpawnBoss() and the UI.
    static constexpr int BossMaxHealth = 24;
    // The simulation gate and ActorVisuals must use the same rise duration.
    static constexpr float BossRiseTime = 0.9f;

    struct Boss
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float PrevX = 0.0f;
        float PrevZ = 0.0f;
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Yaw = 0.0f;
        int Health = BossMaxHealth;
        int MaxHealth = BossMaxHealth;
        int Phase = 1;
        float SpawnTimer = 0.0f;
        float HitFlash = 0.0f;
        float AttackTimer = 1.5f;
        float StateTimer = 0.0f;
        int SkillCursor = 0;
        float ChargeDirX = 0.0f;
        float ChargeDirZ = 1.0f;
        BossState State = BossState::Idle;
    };

    struct Fireball
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float PrevX = 0.0f;
        float PrevZ = 0.0f;
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Age = 0.0f;
        int Owner = -1;
        // 0 = skull, 1 = lich, 2 = boss. Kept separate from Owner so a
        // parried lich bolt flies back at the caster instead of a same-index
        // skull.
        int OwnerKind = 0;
        // A parried fireball flies back and can kill its caster.
        bool Reflected = false;
    };

    // The knight's soul-fire projectile. Separate from the enemy fireball pool
    // so the two never compete for slots.
    struct Bolt
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
        float PrevX = 0.0f;
        float PrevZ = 0.0f;
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Age = 0.0f;
    };

    // Immovable obstacle (props, ritual pillars, pylons) used for movement
    // push-out and projectile interception.
    struct CircleCollider
    {
        float X = 0.0f;
        float Z = 0.0f;
        float R = 0.0f;
    };

    struct PylonSpot
    {
        float X = 0.0f;
        float Z = 0.0f;
    };

    struct Pylon
    {
        bool InUse = false;
        bool Alive = false;
        float X = 0.0f;
        float Z = 0.0f;
        int Health = 0;
        int MaxHealth = 1;
        bool GuardTriggered = false;
        float HitFlash = 0.0f;
        // Armed by a nearby perfect parry; the next melee hit bursts it.
        float ResonanceTimer = 0.0f;
        PylonArchetype Archetype = PylonArchetype::BoneVolley;
        // Guard wave bookkeeping for the clear bonus.
        int GuardSpawned = 0;
        int GuardKilled = 0;
        int GuardAlive = 0;
        bool GuardCleared = false;
    };

    struct Difficulty
    {
        int EnemyCount = 3;
        int MaxSimultaneousWindup = 1;
        int MaxActiveFireballs = 3;
        float WindupTime = 0.95f;
        float GlobalFireInterval = 1.0f;
        float EnemyAttackCooldown = 3.2f;
        float FireballSpeed = 9.5f;
        float EnemySpeed = 2.8f;
        float AimLead = 0.25f;
        int ZombieCount = 0;
        float ZombieSpeed = 3.4f;
        int SkullHealth = 1;
        int PylonCount = 5;
        int PylonHealth = 6;
        int GuardWaveZombies = 2;
        float ReinforceDelay = 4.0f;
        // New content only; existing tier values above stay untouched (D12).
        int WardenCount = 0;
        int LichCount = 0;
    };

    // M9-2: behaviour-shape knobs that used to be literals inside the update
    // loops. Difficulty curves live in DifficultyAt() and must not be changed
    // here (D12); this struct only centralises formation, aim and spawn layout.
    struct Tuning
    {
        // Skull formation.
        float FormationRadiusNear = 12.0f;
        float FormationRadiusFar = 14.0f;
        int FormationRadiusSplit = 4;
        float FormationDrift = 0.09f;
        float FormationSwayAmount = 0.12f;
        float FormationSwaySpeed = 0.6f;
        // Flanking lanes used when the knight is moving.
        float FlankSpeedThreshold = 2.0f;
        float FlankLaneNear = 0.55f;
        float FlankLaneStep = 0.45f;
        // Ranged attackers back off inside this radius.
        float BackoffDistance = 6.0f;

        // Fireball attack band and bearing spread.
        float AttackBandMin = 8.0f;
        float AttackBandMax = 15.0f;
        float AttackBearingMinDegrees = 60.0f;
        float AttackBearingMaxDegrees = 150.0f;
        float AimSpreadDegrees = 3.0f;

        // Spawn placement (P7 hard floors are enforced separately).
        float SpawnRadiusMin = 17.0f;
        float SpawnRadiusMax = 19.0f;
        float SpawnPlayerClearance = 12.0f;
        float SpawnEnemyClearance = 5.0f;
        float SpawnHardFloor = 11.0f;
        float SpawnAttempts = 32.0f;

        // Risen approach sway.
        float ZombieSwayAmount = 0.25f;
        float ZombieSwaySpeed = 1.3f;

        // Warden engagement band.
        float WardenEngageMin = 2.0f;
        float WardenEngageMax = 12.0f;
        float WardenLeadTime = 0.18f;
    };

    static constexpr float ArenaRadius = 22.0f;
    static constexpr float WorldRadius = 65.0f;
    static constexpr float DayCycleLength = 120.0f;
    static constexpr float PlayerRadius = 0.65f;
    static constexpr float PlayerSpeed = 8.0f;
    static constexpr float FireballRadius = 0.35f;
    static constexpr float StartGraceTime = 2.0f;
    static constexpr float InvulnerableTime = 1.05f;
    static constexpr float FireballLifetime = 5.0f;

    static constexpr float DashDuration = 0.22f;
    static constexpr float DashSpeed = 24.0f;
    static constexpr float DashCooldownTime = 1.6f;
    static constexpr float ZombieContactRadius = 1.25f;
    static constexpr float ZombieSpawnTime = 1.6f;
    static constexpr float ZombieRecoverTime = 2.0f;
    static constexpr float ZombieHitCooldown = 2.4f;
    static constexpr float ZombieKnockback = 7.0f;

    // Melee: a 110-degree fan in front of the locked attack facing.
    static constexpr float MeleeRange = 2.35f;
    static constexpr float MeleeArcCos = 0.573576436f; // cos(55 degrees)
    static constexpr float MeleeCooldownTime = 0.45f;
    static constexpr float MeleeKnockback = 4.5f;
    // Timings aligned to the 0.40 s Attack clip; windup + active + recover
    // sum to the unchanged 0.45 s cooldown.
    static constexpr float MeleeWindupTime = 0.07f;
    static constexpr float MeleeActiveTime = 0.09f;
    static constexpr float MeleeBufferWindow = 0.14f;
    static constexpr float MeleeRecoverTime =
        MeleeCooldownTime - MeleeWindupTime - MeleeActiveTime;
    // Yaw stays locked through the first 0.14 s of recovery (0.30 s total).
    static constexpr float MeleeYawLockRecover = 0.14f;

    // Soul bolt: camera-aimed, fixed pool, blocked by props and pylons.
    static constexpr float BoltSpeed = 20.0f;
    static constexpr float BoltLifetime = 1.6f;
    static constexpr float BoltRadius = 0.30f;
    static constexpr float BoltCooldownTime = 0.8f;

    // Bladed parry: hold to guard the frontal 120 degrees.
    static constexpr float BlockMoveScale = 0.45f;
    static constexpr float BlockRadius = 1.9f;
    static constexpr float BlockArcCos = 0.5f; // cos(60 degrees)
    static constexpr float BlockCooldownTime = 0.9f;
    static constexpr float PerfectBlockWindow = 0.18f;
    static constexpr float ReflectedSpeedScale = 1.3f;
    // Brief chain-shot protection after a parry (no hurt, no extra soul).
    static constexpr float ParryGraceNormal = 0.18f;
    static constexpr float ParryGracePerfect = 0.25f;

    // Soul meter: kills and perfect parries fill it; a full meter casts a nova.
    static constexpr float SoulMax = 1.0f;
    static constexpr float SoulPerSkullKill = 0.16f;
    static constexpr float SoulPerZombieKill = 0.28f;
    static constexpr float SoulPerWardenKill = 0.34f;
    static constexpr float SoulPerLichKill = 0.40f;
    static constexpr float SoulPerPerfectBlock = 0.34f;
    static constexpr float SoulPerPylon = 0.5f;
    static constexpr float UltimateRadius = 9.0f;
    static constexpr int UltimateDamage = 2;
    static constexpr float UltimateInvulnTime = 0.6f;

    static constexpr float PylonRadius = 1.1f;
    static constexpr float PylonGuardRadius = 11.0f;
    // Perfect parry resonance: soften a nearby pylon and mark it for a burst.
    static constexpr float PylonResonanceRadius = 12.0f;
    static constexpr float PylonResonanceDuration = 4.5f;
    static constexpr float PylonResonanceShockRadius = 3.8f;
    static constexpr float PylonResonanceKnockback = 8.5f;

    // Warden: stalk until close, telegraph for 0.7 s, dash 16 m/s for 0.9 s.
    static constexpr float WardenSpawnTime = 0.8f;
    static constexpr float WardenStalkSpeed = 3.1f;
    static constexpr float WardenWindupTime = 0.7f;
    static constexpr float WardenChargeSpeed = 16.0f;
    static constexpr float WardenChargeMaxTime = 0.9f;
    static constexpr float WardenRecoverTime = 1.2f;
    static constexpr float WardenWallRecoverTime = 1.7f;
    static constexpr float WardenChargeHitRadius = 1.15f;
    static constexpr float WardenKnockback = 1.5f;
    static constexpr float WardenChargeCooldown = 2.6f;
    static constexpr int WardenHealth = 4;

    // Lich: hovers at range, drops a curse every 4.5 s and lobs fire every 9 s.
    static constexpr float LichSpawnTime = 1.2f;
    static constexpr float LichHoverSpeed = 2.6f;
    static constexpr float LichKeepMin = 13.0f;
    static constexpr float LichKeepMax = 20.0f;
    static constexpr float LichHexInterval = 4.5f;
    static constexpr float LichBoltInterval = 9.0f;
    static constexpr float LichBoltSpeed = 7.0f;
    static constexpr int LichHealth = 3;

    static constexpr float HexWarnTime = 1.4f;
    static constexpr float HexActiveTime = 4.0f;
    static constexpr float HexRadius = 3.2f;
    static constexpr float HexSlowScale = 0.55f;
    // Cursed ground also bogs chasing zombies and stalking wardens.
    static constexpr float HexEnemySlowScale = 0.65f;

    // Soul shards: kills drop a few, the knight vacuums them in.
    static constexpr float PickupCollectRadius = 1.4f;
    static constexpr float PickupMagnetRadius = 5.5f;
    static constexpr float PickupMagnetSpeed = 9.0f;
    static constexpr float PickupLifetime = 12.0f;
    static constexpr int ShardsPerSkull = 1;
    static constexpr int ShardsPerZombie = 2;
    static constexpr int ShardsPerWarden = 4;
    static constexpr int ShardsPerLich = 5;

    // Shop prices: base + step per level already owned.
    static constexpr int UpgradeBaseCost = 3;
    static constexpr int UpgradeCostStep = 2;
    static constexpr int UpgradeMaxStatLevel = 3;
    static constexpr int UpgradeMaxSignetLevel = 1;
    static constexpr int SignetCost = 4;
    // Spare-shard sinks that do not use the single core-card slot.
    static constexpr int ShopRerollBaseCost = 2;
    static constexpr int ShopMendCost = 4;

    // Riposte Seal: reads the next swing after a perfect parry.
    static constexpr float RiposteDuration = 4.0f;
    static constexpr float RiposteRangeScale = 1.35f;
    static constexpr float RiposteKnockbackScale = 1.8f;
    // Volatile Return: reflected fireballs detonate on impact.
    static constexpr float VolatileReturnRadius = 2.6f;
    // Veil Conduit: dashing through fire converts it into resources.
    static constexpr float VeilConduitSoulGain = 0.22f;
    static constexpr float VeilConduitBoltRefund = 0.35f;
    static constexpr float VeilConduitDashRefund = 0.25f;

    // Final boss (M7).
    static constexpr float BossRadius = 1.7f;
    static constexpr float BossSpeed = 2.0f;
    static constexpr float BossIntroTime = 1.5f;
    static constexpr float BossChargeWindup = 0.65f;
    static constexpr float BossChargeSpeed = 15.0f;
    static constexpr float BossChargeTime = 0.85f;
    static constexpr float BossNovaWindup = 1.2f;
    static constexpr float BossNovaRadius = 7.0f;
    static constexpr float BossRecoverTime = 1.0f;
    static constexpr float BossWallRecoverTime = 2.2f;
    static constexpr int ScoreBossKill = 2000;

    static constexpr int ScoreZombieKill = 50;
    static constexpr int ScoreSkullKill = 30;
    static constexpr int ScoreWardenKill = 80;
    static constexpr int ScoreLichKill = 100;
    static constexpr int ScorePylonDestroyed = 500;
    static constexpr int ScoreVictoryBonus = 1000;
    static constexpr int ScoreGuardWaveCleared = 150;
    static constexpr int GuardClearShards = 2;

    // Headless regression output. StateHash is an FNV-1a digest of every
    // active entity so identical seeds + identical inputs reproduce it.
    struct SimStats
    {
        int Kills = 0;
        int PylonsDestroyed = 0;
        int Hits = 0;
        int BoltsFired = 0;
        int MeleeSwings = 0;
        int GuardRequests = 0;
        int Guards = 0;
        int Blocks = 0;
        int Reflects = 0;
        int Ultimates = 0;
        int WardensKilled = 0;
        int LichesKilled = 0;
        int Shards = 0;
        int Upgrades = 0;
        int BossKills = 0;
        int Score = 0;
        float SurvivalTime = 0.0f;
        bool Victory = false;
        uint64_t StateHash = 14695981039346656037ull;
    };

    SurvivalGame();

    void SetSeed(uint32_t seed);
    uint32_t GetSeed() const { return mSeed; }

    // M9-2: centralised behaviour tunables (surfaced in the F1 panel).
    const Tuning& GetTuning() const { return mTuning; }
    Tuning& MutableTuning() { return mTuning; }
    // Keeps paired min/max knobs ordered. The F1 panel edits MutableTuning()
    // directly, so it must call ClampTuning() as well as SetTuning().
    static Tuning SanitizeTuning(Tuning tuning);
    void ClampTuning();
    void SetTuning(const Tuning& tuning) { mTuning = SanitizeTuning(tuning); }

    void ResetRun();
    void StartRun();
    void SetPaused(bool paused);
    void RestartRun();

    // Runs the simulation without any window/GPU. autoPlay drives the input
    // with a built-in bot that roams, fights and hunts ritual pylons.
    SimStats RunHeadless(float seconds, float fixedDt, uint32_t seed,
                         int preset, bool autoPlay);

    // Headless test hook: injects a projectile into a free slot so parry and
    // reflection behaviour can be asserted without a live enemy.
    void SpawnTestFireball(float x, float z, float vx, float vz, int owner);

    // Headless test hook: injects a player bolt so boss-intro cleanup can be
    // asserted without aiming the camera.
    void SpawnTestBolt(float x, float z, float vx, float vz);

    // Headless test hooks for the elite enemies: place them (already active)
    // so charge/curse behaviour can be asserted without waiting for a tier.
    void SpawnTestWarden(float x, float z);
    void SpawnTestLich(float x, float z);
    void SpawnTestZombie(float x, float z);
    void SpawnTestHex(float x, float z, float age);

    // Headless test hook: starts a telegraphed boss charge in the given
    // world XZ direction so wall stagger can be asserted deterministically.
    void StartTestBossCharge(float dirX, float dirZ);

    // Headless test hook: routes damage through the boss death path so phase
    // transitions and boss victory can be asserted without a full duel.
    void DamageTestBoss(int amount);

    // Headless test hook: damages or breaks a pylon without requiring a full
    // melee sequence (shop/boss setup for focused tests).
    void DamageTestPylon(int index, int amount);

    // Headless test hooks for shop state and signet verification.
    void GrantTestUpgrade(UpgradeKind kind);
    void AddTestShards(int amount);
    void SetTestHealth(int health);

    // Headless test hooks for guard archetypes, pool conscription and waves.
    void SetTestPylonArchetype(int index, PylonArchetype archetype);
    void SpawnTestSkull(float x, float z);
    void DamageTestEnemy(int index, int amount);

    void SetDifficultyPreset(DifficultyPreset preset) { mPreset = preset; }
    DifficultyPreset GetDifficultyPreset() const { return mPreset; }
    static const char* PresetName(DifficultyPreset preset);

    // Called once during app initialization. Colliders are copied so the sim
    // stays independent from the scene builder.
    void SetStaticColliders(std::vector<CircleCollider> colliders);
    void SetPylonSpots(std::vector<PylonSpot> spots);

    // Accumulates frame time and runs fixed steps. Edge-triggered inputs are
    // consumed by the first sub-step only; blockHeld is level-triggered.
    void Advance(float frameDt, float inputX, float inputZ, bool dashRequested,
                 bool meleeRequested, bool boltRequested, bool blockHeld,
                 bool ultimateRequested, float aimX, float aimZ);

    RunState GetState() const { return mState; }
    int GetHealth() const { return mHealth; }
    float GetSurvivalTime() const { return mSurvivalTime; }
    int GetScore() const { return (int)mScore; }
    float GetInvulnerableRemaining() const { return mInvulnerableTimer; }
    float GetHitFlash() const { return mHitFlash; }
    bool IsNewBestScore() const { return mNewBestScore; }
    void SetNewBestScore(bool value) { mNewBestScore = value; }

    // 0 = midnight, 1 = noon. Advances while Playing and freezes on pause.
    float GetDaylightFactor() const;
    float GetDayTime() const { return mDayTime; }

    const Player& GetPlayer() const { return mPlayer; }
    int GetActiveEnemyCount() const { return mActiveEnemyCount; }
    const Enemy& GetEnemy(int index) const { return mEnemies[(size_t)index]; }
    const Fireball& GetFireball(int index) const { return mFireballs[(size_t)index]; }

    int GetActiveZombieCount() const { return mActiveZombieCount; }
    const Zombie& GetZombie(int index) const { return mZombies[(size_t)index]; }

    int GetActiveWardenCount() const { return mActiveWardenCount; }
    const Warden& GetWarden(int index) const { return mWardens[(size_t)index]; }

    int GetActiveLichCount() const { return mActiveLichCount; }
    const Lich& GetLich(int index) const { return mLiches[(size_t)index]; }

    const HexZone& GetHex(int index) const { return mHexes[(size_t)index]; }
    bool IsSlowedByHex() const { return mHexSlow < 1.0f; }
    bool IsInActiveHex(float x, float z) const;

    const Pickup& GetPickup(int index) const { return mPickups[(size_t)index]; }

    const Boss& GetBoss() const { return mBoss; }
    Boss GetBossRender() const;
    bool IsBossActive() const { return mBoss.Active; }

    GamePhase GetPhase() const { return mPhase; }
    int GetShards() const { return mShards; }
    int GetMaxHealth() const { return mMaxHealth; }

    // Pylon shop: one core card per shop; reroll/mend are separate sinks.
    int GetUpgradeLevel(UpgradeKind kind) const
    {
        return mUpgradeLevels[(int)kind];
    }
    static int GetUpgradeMaxLevel(UpgradeKind kind);
    int GetUpgradeCost(int slot) const;
    const UpgradeOffer& GetUpgradeOffer(int slot) const
    {
        return mUpgradeOffers[(size_t)slot];
    }
    bool TryBuyUpgrade(int slot);
    void ContinueShopping();

    bool IsShopCoreBought() const { return mShopCoreBought; }
    int GetShopChosenSlot() const { return mShopChosenSlot; }
    int GetShopRerollCount() const { return mShopRerollCount; }
    int GetShopRerollCost() const
    {
        return ShopRerollBaseCost + mShopRerollCount;
    }
    bool CanRerollShop() const;
    bool TryRerollShop();
    bool IsShopMendUsed() const { return mShopMendUsed; }
    bool CanMendInShop() const;
    bool TryMendInShop();

    float GetRiposteRemaining() const { return mRiposteTimer; }

    static const char* UpgradeName(UpgradeKind kind);
    static const char* UpgradeDescription(UpgradeKind kind);

    const Bolt& GetBolt(int index) const { return mBolts[(size_t)index]; }
    int GetActiveBoltCount() const;

    // Render-time interpolation (accumulator blend between fixed steps).
    float GetRenderAlpha() const { return mAccumulator / FixedDt; }
    Player GetPlayerRender() const;
    Enemy GetEnemyRender(int index) const;
    Zombie GetZombieRender(int index) const;
    Warden GetWardenRender(int index) const;
    Lich GetLichRender(int index) const;
    Fireball GetFireballRender(int index) const;
    Bolt GetBoltRender(int index) const;

    const Pylon& GetPylon(int index) const { return mPylons[(size_t)index]; }
    int GetPylonCount() const { return mActivePylonCount; }
    int GetDestroyedPylonCount() const { return mDestroyedPylonCount; }

    int GetKillCount() const { return mKillCount; }
    float GetMeleeCooldown01() const;
    float GetMeleeCooldownRemaining() const { return mMeleeCooldown; }
    float GetMeleeRange() const { return MeleeRangeValue(); }
    MeleePhase GetMeleePhase() const { return mMeleePhase; }
    float GetBoltCooldown01() const;
    float GetBoltCooldownRemaining() const { return mBoltCooldown; }

    bool IsDashing() const { return mPlayer.DashTime > 0.0f; }
    bool IsBlocking() const { return mPlayer.Blocking; }
    float GetBlockCharge01() const;
    float GetSoulMeter01() const
    {
        const float t = mPlayer.SoulMeter / SoulMax;
        return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    }
    float GetDashCooldownRemaining() const { return mPlayer.DashCooldown; }
    float GetDashCharge01() const
    {
        const float t = mPlayer.DashCooldown / DashCooldownValue();
        return 1.0f - (t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t));
    }

    int GetActiveFireballCount() const;
    int GetWindupCount() const;

    const Event* GetEvents() const { return mEvents.data(); }
    int GetEventCount() const { return mEventCount; }

private:
    void Step(float dt, float inputX, float inputZ, bool dashRequested,
              bool meleeRequested, bool boltRequested, bool blockHeld,
              bool ultimateRequested, float aimX, float aimZ);

    Difficulty DifficultyAt(float time) const;
    // Daylight scales the skull windup so attacks are slower during the day.
    float EffectiveWindupTime() const;
    void ActivateEnemy(int index, bool spawning);
    void ActivateZombie(int index);
    void ActivateEnemyNear(int index, float centerX, float centerZ,
                           float minRadius, float maxRadius);
    void ActivateZombieNear(int index, float centerX, float centerZ,
                            float minRadius, float maxRadius);
    void ResetEnemyForSpawn(int index, float x, float z, bool spawning);
    void ResetZombieForSpawn(int index, float x, float z);
    void UpdatePlayer(float dt, float inputX, float inputZ,
                      float aimX, float aimZ);
    void UpdateMelee(float dt);
    void PerformMeleeSweep();
    void TriggerPylonResonanceForPerfectBlock();
    void TriggerPylonResonanceBurst(float px, float pz);
    void DealUpgradeOffers(const UpgradeKind* avoidKinds, int avoidCount);
    int CountUpgradeableKinds() const;
    void AssignPylonArchetypes();
    int AcquireSkullSlotForGuard();
    int AcquireZombieSlotForGuard();
    void NotifyGuardKilled(int pylonIndex, float x, float z);
    void NotifyGuardRemoved(int pylonIndex);
    bool HasUpgrade(UpgradeKind kind) const
    {
        return mUpgradeLevels[(int)kind] > 0;
    }
    void ApplyVolatileReturnBlast(float x, float z);
    void UpdateEnemies(float dt);
    void UpdateZombies(float dt);
    void UpdateWardens(float dt);
    void UpdateLiches(float dt);
    void UpdateHexes(float dt);
    void UpdatePickups(float dt);
    void UpdateBoss(float dt);
    void UpdateAttacks(float dt);
    void UpdateFireballs(float dt);
    void UpdateBolts(float dt);
    void UpdatePylons(float dt);
    void SpawnReinforcements();
    void ResolveBodySeparation();
    void ResolveStaticColliders(float& x, float& z, float radius) const;
    bool IsBlockedAt(float x, float z, float radius) const;
    void ClampToWorld(float& x, float& z, float radius) const;

    bool TryDash(float dirX, float dirZ);
    bool TryMelee(float aimX, float aimZ);
    void CancelMelee();
    bool TryFireBolt(float aimX, float aimZ);
    bool TryUltimate();
    void AddSoul(float amount);
    bool TryStartAttack(int enemyIndex);
    bool IsAttackAngleValid(int enemyIndex) const;
    void FireEnemyProjectile(int enemyIndex);
    void ApplyPlayerHit();
    void CancelPendingAttacks();

    void KillSkull(int index, float x, float z);
    void KillZombie(int index, float x, float z);
    void KillWarden(int index, float x, float z);
    void KillLich(int index, float x, float z);
    void AddScore(int amount);

    void ActivateWarden(int index);
    void ActivateLich(int index);
    void ResetWardenForSpawn(int index, float x, float z);
    void ResetLichForSpawn(int index, float x, float z);
    void SpawnLichBolt(int lichIndex);
    void SteerAroundObstacles(float x, float z, float radius,
                              float& dirX, float& dirZ) const;
    void DropShards(float x, float z, int count);
    void OpenShop();
    void BeginBossIntro();
    void SpawnBoss();
    void ExecuteBossSkill();
    void KillBoss();
    void SpawnBossFireball(float angle, float speed);

    // Upgrade-derived values keep the base constants untouched.
    int MeleeDamageValue() const;
    float MeleeRangeValue() const;
    float MeleeArcCosValue() const;
    float BoltCooldownValue() const;
    float DashCooldownValue() const;
    float BlockCooldownValue() const;
    float PerfectBlockWindowValue() const;

    int FirstFreeEnemySlot() const;
    int FirstFreeZombieSlot() const;
    int FirstFreeWardenSlot() const;
    int FirstFreeLichSlot() const;
    int FirstFreeHexSlot() const;
    int FirstFreePickupSlot() const;
    int FirstFreeBolt() const;
    int CountActiveEnemies() const;
    int CountActiveZombies() const;
    int CountActiveWardens() const;
    int CountActiveLiches() const;
    int CountSkullFireballs() const;

    void PushEvent(EventType type, int enemyIndex = -1,
                   float x = 0.0f, float z = 0.0f);
    int FirstFreeFireball() const;

    float RandomRange(float a, float b);

private:
    RunState mState = RunState::Ready;
    DifficultyPreset mPreset = DifficultyPreset::Standard;

    Player mPlayer;
    std::array<Enemy, MaxEnemies> mEnemies;
    std::array<Zombie, MaxZombies> mZombies;
    std::array<Warden, MaxWardens> mWardens;
    std::array<Lich, MaxLiches> mLiches;
    std::array<HexZone, MaxHexes> mHexes;
    std::array<Pickup, MaxPickups> mPickups;
    Boss mBoss;
    float mBossIntroTimer = 0.0f;
    std::array<Fireball, MaxFireballs> mFireballs;
    std::array<Bolt, MaxBolts> mBolts;
    std::array<Pylon, MaxPylons> mPylons;
    std::vector<CircleCollider> mStaticColliders;
    std::vector<PylonSpot> mPylonSpots;
    std::array<Event, MaxEvents> mEvents;
    int mEventCount = 0;

    int mActiveEnemyCount = 3;
    int mActiveZombieCount = 0;
    int mActiveWardenCount = 0;
    int mActiveLichCount = 0;
    int mActivePylonCount = 0;
    int mDestroyedPylonCount = 0;
    int mKillCount = 0;
    int mHealth = MaxHealth;
    int mMaxHealth = MaxHealth;
    int mShards = 0;
    int mUpgradeLevels[(int)UpgradeKind::Count] = {};
    UpgradeOffer mUpgradeOffers[3];
    GamePhase mPhase = GamePhase::Purify;
    float mSurvivalTime = 0.0f;
    float mDayTime = 0.0f;
    float mScore = 0.0f;
    float mBonusScore = 0.0f;
    float mInvulnerableTimer = 0.0f;
    float mHitFlash = 0.0f;
    float mFormationAngle = 0.0f;
    Tuning mTuning;
    float mAttackStartCooldown = 0.0f;
    float mGlobalFireCooldown = 0.0f;
    float mAttackSilence = 0.0f;
    float mMeleeCooldown = 0.0f;
    float mBoltCooldown = 0.0f;
    MeleePhase mMeleePhase = MeleePhase::Idle;
    float mMeleePhaseTimer = 0.0f;
    bool mBufferedMelee = false;
    // Per-swing hit masks keep multi-step active windows from double-hitting.
    uint32_t mMeleeHitSkulls = 0;
    uint32_t mMeleeHitZombies = 0;
    uint32_t mMeleeHitWardens = 0;
    uint32_t mMeleeHitLiches = 0;
    uint32_t mMeleeHitPylons = 0;
    bool mMeleeHitBoss = false;
    bool mMeleeEmittedHit = false;
    // Frontal shield chain-shot protection after a parry.
    float mParryGraceTimer = 0.0f;
    // G3 signet runtime state.
    float mRiposteTimer = 0.0f;
    bool mMeleeRiposteActive = false;
    bool mVeilConduitDashUsed = false;
    // G3 shop state (reset on every OpenShop / ContinueShopping).
    bool mShopCoreBought = false;
    int mShopRerollCount = 0;
    bool mShopMendUsed = false;
    int mShopChosenSlot = -1;
    // Edge-triggered inputs are latched until a fixed step consumes them.
    // The render loop can run above 120 Hz, where many frames execute no step.
    bool mPendingDash = false;
    bool mPendingMelee = false;
    bool mPendingBolt = false;
    bool mPendingUltimate = false;
    float mReinforceTimer = 0.0f;
    // Elite respawns use their own delay: ordinary skull kills must not starve
    // the warden/lich spawn loop, and elite kills must not pause skull waves.
    float mEliteReinforceTimer = 0.0f;
    bool mNewBestScore = false;
    float mAccumulator = 0.0f;
    // Curse-circle movement penalty resolved once per fixed step.
    float mHexSlow = 1.0f;
    bool mHexBlocksDash = false;
    uint32_t mSeed = 0x9E3779B9u;

    std::mt19937 mRng;
};
