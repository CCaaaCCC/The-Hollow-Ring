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
    static constexpr int MaxFireballs = 12;
    static constexpr int MaxBolts = 4;
    static constexpr int MaxPylons = 6;
    static constexpr int MaxEvents = 48;
    static constexpr int MaxHealth = 3;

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
        VictoryReached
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
        float VelX = 0.0f;
        float VelZ = 0.0f;
        float Yaw = 0.0f;
        float DashTime = 0.0f;
        float DashCooldown = 0.0f;
        float DashDirX = 0.0f;
        float DashDirZ = 1.0f;
    };

    struct Zombie
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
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
    };

    struct Enemy
    {
        bool Active = false;
        float X = 0.0f;
        float Z = 0.0f;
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

    // Melee: a 110-degree fan in front of the knight's movement facing.
    static constexpr float MeleeRange = 2.35f;
    static constexpr float MeleeArcCos = 0.573576436f; // cos(55 degrees)
    static constexpr float MeleeCooldownTime = 0.45f;
    static constexpr float MeleeKnockback = 4.5f;

    // Soul bolt: camera-aimed, fixed pool, blocked by props and pylons.
    static constexpr float BoltSpeed = 20.0f;
    static constexpr float BoltLifetime = 1.6f;
    static constexpr float BoltRadius = 0.30f;
    static constexpr float BoltCooldownTime = 0.8f;

    static constexpr float PylonRadius = 1.1f;
    static constexpr float PylonGuardRadius = 11.0f;

    static constexpr int ScoreZombieKill = 50;
    static constexpr int ScoreSkullKill = 30;
    static constexpr int ScorePylonDestroyed = 500;
    static constexpr int ScoreVictoryBonus = 1000;

    SurvivalGame();

    void ResetRun();
    void StartRun();
    void SetPaused(bool paused);
    void RestartRun();

    void SetDifficultyPreset(DifficultyPreset preset) { mPreset = preset; }
    DifficultyPreset GetDifficultyPreset() const { return mPreset; }
    static const char* PresetName(DifficultyPreset preset);

    // Called once during app initialization. Colliders are copied so the sim
    // stays independent from the scene builder.
    void SetStaticColliders(std::vector<CircleCollider> colliders);
    void SetPylonSpots(std::vector<PylonSpot> spots);

    // inputX/inputZ is a normalized world-space direction on the ground.
    // dashRequested / meleeRequested / boltRequested are edge-triggered by the
    // app. aimX/aimZ is the camera forward direction for the soul bolt.
    void Update(float dt, float inputX, float inputZ, bool dashRequested,
                bool meleeRequested, bool boltRequested, float aimX, float aimZ);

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

    const Bolt& GetBolt(int index) const { return mBolts[(size_t)index]; }
    int GetActiveBoltCount() const;

    const Pylon& GetPylon(int index) const { return mPylons[(size_t)index]; }
    int GetPylonCount() const { return mActivePylonCount; }
    int GetDestroyedPylonCount() const { return mDestroyedPylonCount; }

    int GetKillCount() const { return mKillCount; }
    float GetMeleeCooldown01() const;
    float GetBoltCooldown01() const;

    bool IsDashing() const { return mPlayer.DashTime > 0.0f; }
    float GetDashCooldownRemaining() const { return mPlayer.DashCooldown; }
    float GetDashCharge01() const
    {
        const float t = mPlayer.DashCooldown / DashCooldownTime;
        return 1.0f - (t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t));
    }

    int GetActiveFireballCount() const;
    int GetWindupCount() const;

    const Event* GetEvents() const { return mEvents.data(); }
    int GetEventCount() const { return mEventCount; }

private:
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
    void UpdatePlayer(float dt, float inputX, float inputZ);
    void UpdateEnemies(float dt);
    void UpdateZombies(float dt);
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
    bool TryMelee();
    bool TryFireBolt(float aimX, float aimZ);
    bool TryStartAttack(int enemyIndex);
    bool IsAttackAngleValid(int enemyIndex) const;
    void FireEnemyProjectile(int enemyIndex);
    void ApplyPlayerHit();
    void CancelPendingAttacks();

    void KillSkull(int index, float x, float z);
    void KillZombie(int index, float x, float z);
    void AddScore(int amount);

    int FirstFreeEnemySlot() const;
    int FirstFreeZombieSlot() const;
    int FirstFreeBolt() const;
    int CountActiveEnemies() const;
    int CountActiveZombies() const;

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
    std::array<Fireball, MaxFireballs> mFireballs;
    std::array<Bolt, MaxBolts> mBolts;
    std::array<Pylon, MaxPylons> mPylons;
    std::vector<CircleCollider> mStaticColliders;
    std::vector<PylonSpot> mPylonSpots;
    std::array<Event, MaxEvents> mEvents;
    int mEventCount = 0;

    int mActiveEnemyCount = 3;
    int mActiveZombieCount = 0;
    int mActivePylonCount = 0;
    int mDestroyedPylonCount = 0;
    int mKillCount = 0;
    int mHealth = MaxHealth;
    float mSurvivalTime = 0.0f;
    float mDayTime = 0.0f;
    float mScore = 0.0f;
    float mBonusScore = 0.0f;
    float mInvulnerableTimer = 0.0f;
    float mHitFlash = 0.0f;
    float mFormationAngle = 0.0f;
    float mAttackStartCooldown = 0.0f;
    float mGlobalFireCooldown = 0.0f;
    float mAttackSilence = 0.0f;
    float mMeleeCooldown = 0.0f;
    float mBoltCooldown = 0.0f;
    float mReinforceTimer = 0.0f;
    bool mNewBestScore = false;

    std::mt19937 mRng;
};
