#include "SurvivalGame.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace
{
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float TwoPi = 6.28318530717958647692f;

    void HashBytes(uint64_t& hash, const void* data, size_t size)
    {
        const unsigned char* bytes = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < size; ++i)
        {
            hash ^= (uint64_t)bytes[i];
            hash *= 1099511628211ull;
        }
    }

    template <typename T>
    void HashValue(uint64_t& hash, const T& value)
    {
        HashBytes(hash, &value, sizeof(T));
    }

    void HashFloat(uint64_t& hash, float value)
    {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        HashValue(hash, bits);
    }

    struct BotOutput
    {
        float InputX = 0.0f;
        float InputZ = 0.0f;
        float AimX = 0.0f;
        float AimZ = 1.0f;
        bool Dash = false;
        bool Melee = false;
        bool Bolt = false;
        bool Block = false;
        bool Ultimate = false;
    };

    // Minimal input-only autopilot: orbits and closes on the nearest living
    // pylon, fights nearby enemies and dashes away from incoming fireballs.
    // It never mutates the simulation directly, so StateHash stays meaningful.
    BotOutput ComputeBot(const SurvivalGame& game)
    {
        BotOutput out;
        const SurvivalGame::Player& player = game.GetPlayer();

        float targetX = player.X + std::sin(player.Yaw) * 3.0f;
        float targetZ = player.Z + std::cos(player.Yaw) * 3.0f;
        bool hasTarget = false;

        // Nearest living ritual pylon is the long-term objective.
        float pylonDist = 1e9f;
        for (int i = 0; i < game.GetPylonCount(); ++i)
        {
            const SurvivalGame::Pylon& pylon = game.GetPylon(i);
            if (!pylon.InUse || !pylon.Alive)
                continue;
            const float dx = pylon.X - player.X;
            const float dz = pylon.Z - player.Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist < pylonDist)
            {
                pylonDist = dist;
                targetX = pylon.X;
                targetZ = pylon.Z;
                hasTarget = true;
            }
        }

        // Nearest enemy: melee it when close, otherwise shoot it.
        float enemyDist = 1e9f;
        float enemyX = 0.0f;
        float enemyZ = 0.0f;
        for (int i = 0; i < game.GetActiveEnemyCount(); ++i)
        {
            const SurvivalGame::Enemy& enemy = game.GetEnemy(i);
            if (!enemy.Active)
                continue;
            const float dx = enemy.X - player.X;
            const float dz = enemy.Z - player.Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist < enemyDist)
            {
                enemyDist = dist;
                enemyX = enemy.X;
                enemyZ = enemy.Z;
            }
        }
        for (int i = 0; i < game.GetActiveZombieCount(); ++i)
        {
            const SurvivalGame::Zombie& zombie = game.GetZombie(i);
            if (!zombie.Active)
                continue;
            const float dx = zombie.X - player.X;
            const float dz = zombie.Z - player.Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist < enemyDist)
            {
                enemyDist = dist;
                enemyX = zombie.X;
                enemyZ = zombie.Z;
            }
        }
        for (int i = 0; i < game.GetActiveWardenCount(); ++i)
        {
            const SurvivalGame::Warden& warden = game.GetWarden(i);
            if (!warden.Active)
                continue;
            const float dx = warden.X - player.X;
            const float dz = warden.Z - player.Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist < enemyDist)
            {
                enemyDist = dist;
                enemyX = warden.X;
                enemyZ = warden.Z;
            }
        }
        for (int i = 0; i < game.GetActiveLichCount(); ++i)
        {
            const SurvivalGame::Lich& lich = game.GetLich(i);
            if (!lich.Active)
                continue;
            const float dx = lich.X - player.X;
            const float dz = lich.Z - player.Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist < enemyDist)
            {
                enemyDist = dist;
                enemyX = lich.X;
                enemyZ = lich.Z;
            }
        }
        if (game.IsBossActive())
        {
            const SurvivalGame::Boss& boss = game.GetBoss();
            const float dx = boss.X - player.X;
            const float dz = boss.Z - player.Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist < enemyDist)
            {
                enemyDist = dist;
                enemyX = boss.X;
                enemyZ = boss.Z;
            }
        }

        out.AimX = enemyX - player.X;
        out.AimZ = enemyZ - player.Z;
        if (enemyDist > 1e-3f && enemyDist < 22.0f)
            out.Bolt = true;
        if (game.GetSoulMeter01() >= 1.0f && enemyDist < 9.5f)
            out.Ultimate = true;

        if (enemyDist < 2.8f)
        {
            // Turn into the threat so the melee fan connects.
            targetX = enemyX;
            targetZ = enemyZ;
            hasTarget = true;
            out.Melee = true;
        }
        else if (hasTarget &&
                 pylonDist < game.GetMeleeRange() + SurvivalGame::PylonRadius + 0.2f)
        {
            out.Melee = true;
            // Melee now swings toward the aim direction; while a pylon is the
            // target make sure the bot aims at it instead of a distant enemy.
            const SurvivalGame::MeleePhase phase = game.GetMeleePhase();
            if (game.GetMeleeCooldownRemaining() <= SurvivalGame::MeleeBufferWindow ||
                phase == SurvivalGame::MeleePhase::Windup ||
                phase == SurvivalGame::MeleePhase::Active)
            {
                out.AimX = targetX - player.X;
                out.AimZ = targetZ - player.Z;
            }
        }

        float dirX = targetX - player.X;
        float dirZ = targetZ - player.Z;
        float dirLen = std::sqrt(dirX * dirX + dirZ * dirZ);
        if (dirLen > 1e-3f)
        {
            dirX /= dirLen;
            dirZ /= dirLen;

            // Orbit while closing so incoming fire has to lead the turn.
            const float orbit = (pylonDist > 4.0f) ? 0.55f : 0.20f;
            float moveX = dirX - dirZ * orbit;
            float moveZ = dirZ + dirX * orbit;
            const float moveLen = std::sqrt(moveX * moveX + moveZ * moveZ);
            if (moveLen > 1e-4f)
            {
                moveX /= moveLen;
                moveZ /= moveLen;
            }
            out.InputX = moveX;
            out.InputZ = moveZ;
        }

        // Step out of a live curse circle instead of fighting inside it.
        for (int i = 0; i < SurvivalGame::MaxHexes; ++i)
        {
            const SurvivalGame::HexZone& hex = game.GetHex(i);
            if (!hex.Active || hex.Age < SurvivalGame::HexWarnTime)
                continue;
            float dx = player.X - hex.X;
            float dz = player.Z - hex.Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist >= SurvivalGame::HexRadius + 0.5f)
                continue;
            if (dist < 1e-3f)
            {
                dx = 1.0f;
                dz = 0.0f;
            }
            const float len = dist < 1e-3f ? 1.0f : dist;
            out.InputX = dx / len;
            out.InputZ = dz / len;
            break;
        }

        // Dash sideways when a fireball is about to connect.
        float nearestFire = 1e9f;
        float fireVelX = 0.0f;
        float fireVelZ = 0.0f;
        for (int i = 0; i < SurvivalGame::MaxFireballs; ++i)
        {
            const SurvivalGame::Fireball& fireball = game.GetFireball(i);
            if (!fireball.Active || fireball.Reflected)
                continue;
            const float dx = fireball.X - player.X;
            const float dz = fireball.Z - player.Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist < nearestFire)
            {
                nearestFire = dist;
                fireVelX = fireball.VelX;
                fireVelZ = fireball.VelZ;
            }
        }
        if (nearestFire < 6.0f && (fireVelX != 0.0f || fireVelZ != 0.0f))
        {
            const float len = std::sqrt(fireVelX * fireVelX + fireVelZ * fireVelZ);
            if (len > 1e-4f)
            {
                // Evade perpendicular to the projectile's travel. Parry
                // coverage lives in the dedicated headless block test.
                out.InputX = -fireVelZ / len;
                out.InputZ = fireVelX / len;
                out.Dash = true;
            }
        }

        return out;
    }

    float Clampf(float value, float low, float high)
    {
        return value < low ? low : (value > high ? high : value);
    }

    float Length2(float x, float z)
    {
        return std::sqrt(x * x + z * z);
    }

    float SmoothFactor(float dt, float rate)
    {
        return 1.0f - std::exp(-rate * dt);
    }

    float Lerp(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    float SmoothStep(float t)
    {
        t = Clampf(t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    float WrapAngle(float angle)
    {
        while (angle > Pi)
            angle -= TwoPi;
        while (angle < -Pi)
            angle += TwoPi;
        return angle;
    }

    float PointSegmentDistanceSq(float px, float pz,
                                 float ax, float az,
                                 float bx, float bz)
    {
        const float abx = bx - ax;
        const float abz = bz - az;
        const float apx = px - ax;
        const float apz = pz - az;
        const float denom = abx * abx + abz * abz;

        float t = 0.0f;
        if (denom > 1e-8f)
            t = Clampf((apx * abx + apz * abz) / denom, 0.0f, 1.0f);

        const float cx = ax + t * abx;
        const float cz = az + t * abz;
        const float dx = px - cx;
        const float dz = pz - cz;
        return dx * dx + dz * dz;
    }
}

SurvivalGame::SurvivalGame()
    : mRng(mSeed)
{
    ResetRun();
}

void SurvivalGame::SetSeed(uint32_t seed)
{
    mSeed = seed;
    mRng.seed(seed);
}

SurvivalGame::Tuning SurvivalGame::SanitizeTuning(Tuning tuning)
{
    constexpr float BandGap = 0.5f;
    constexpr float BearingGapDegrees = 1.0f;

    tuning.AttackBandMax = std::max(tuning.AttackBandMax,
                                    tuning.AttackBandMin + BandGap);
    tuning.AttackBearingMaxDegrees = std::max(
        tuning.AttackBearingMaxDegrees,
        tuning.AttackBearingMinDegrees + BearingGapDegrees);
    // SpawnHardFloor is the enforced safety floor; clearance may not undercut
    // it even when the player edits the sliders.
    tuning.SpawnPlayerClearance = std::max(tuning.SpawnPlayerClearance,
                                           tuning.SpawnHardFloor);
    return tuning;
}

void SurvivalGame::ClampTuning()
{
    mTuning = SanitizeTuning(mTuning);
}

void SurvivalGame::SpawnTestFireball(float x, float z, float vx, float vz, int owner)
{
    const int slot = FirstFreeFireball();
    if (slot < 0)
        return;

    Fireball& fireball = mFireballs[(size_t)slot];
    fireball = {};
    fireball.Active = true;
    fireball.X = x;
    fireball.Z = z;
    fireball.PrevX = x;
    fireball.PrevZ = z;
    fireball.VelX = vx;
    fireball.VelZ = vz;
    fireball.Owner = owner;
}

void SurvivalGame::SpawnTestBolt(float x, float z, float vx, float vz)
{
    const int slot = FirstFreeBolt();
    if (slot < 0)
        return;

    Bolt& bolt = mBolts[(size_t)slot];
    bolt = {};
    bolt.Active = true;
    bolt.X = x;
    bolt.Z = z;
    bolt.PrevX = x;
    bolt.PrevZ = z;
    bolt.VelX = vx;
    bolt.VelZ = vz;
}

void SurvivalGame::SpawnTestWarden(float x, float z)
{
    const int slot = FirstFreeWardenSlot();
    if (slot < 0)
        return;

    ResetWardenForSpawn(slot, x, z);
    Warden& warden = mWardens[(size_t)slot];
    warden.SpawnTimer = WardenSpawnTime;
    warden.Phase = WardenPhase::Stalk;
    warden.AttackCooldown = 0.0f;
}

void SurvivalGame::SpawnTestLich(float x, float z)
{
    const int slot = FirstFreeLichSlot();
    if (slot < 0)
        return;

    ResetLichForSpawn(slot, x, z);
    Lich& lich = mLiches[(size_t)slot];
    lich.SpawnTimer = LichSpawnTime;
    lich.Phase = LichPhase::Hover;
    lich.HexCooldown = 1.6f;
    lich.BoltCooldown = 3.5f;
}

void SurvivalGame::SpawnTestZombie(float x, float z)
{
    const int slot = FirstFreeZombieSlot();
    if (slot < 0)
        return;

    ResetZombieForSpawn(slot, x, z);
    Zombie& zombie = mZombies[(size_t)slot];
    zombie.SpawnTimer = ZombieSpawnTime;
    zombie.Phase = ZombiePhase::Chase;
    zombie.PhaseTimer = 0.0f;
}

void SurvivalGame::SpawnTestHex(float x, float z, float age)
{
    const int slot = FirstFreeHexSlot();
    if (slot < 0)
        return;

    HexZone& hex = mHexes[(size_t)slot];
    hex = {};
    hex.Active = true;
    hex.X = x;
    hex.Z = z;
    hex.Age = age;
}

void SurvivalGame::StartTestBossCharge(float dirX, float dirZ)
{
    if (!mBoss.Active)
        return;

    const float len = Length2(dirX, dirZ);
    if (len > 1e-4f)
    {
        mBoss.ChargeDirX = dirX / len;
        mBoss.ChargeDirZ = dirZ / len;
    }
    else
    {
        mBoss.ChargeDirX = 0.0f;
        mBoss.ChargeDirZ = 1.0f;
    }
    mBoss.Yaw = std::atan2(mBoss.ChargeDirX, mBoss.ChargeDirZ);
    mBoss.State = BossState::ChargeWindup;
    mBoss.StateTimer = 0.0f;
    mBoss.VelX = 0.0f;
    mBoss.VelZ = 0.0f;
}

void SurvivalGame::DamageTestBoss(int amount)
{
    if (!mBoss.Active)
        return;

    mBoss.Health -= amount;
    mBoss.HitFlash = 0.15f;
    if (mBoss.Health <= 0)
        KillBoss();
}

void SurvivalGame::DamageTestPylon(int index, int amount)
{
    if (index < 0 || index >= MaxPylons)
        return;

    Pylon& pylon = mPylons[(size_t)index];
    if (!pylon.InUse || !pylon.Alive)
        return;

    pylon.Health -= amount;
    pylon.HitFlash = 0.15f;
    if (pylon.Health < 0)
        pylon.Health = 0;
}

void SurvivalGame::GrantTestUpgrade(UpgradeKind kind)
{
    const int index = (int)kind;
    if (index < 0 || index >= (int)UpgradeKind::Count)
        return;
    const int maxLevel = GetUpgradeMaxLevel(kind);
    if (mUpgradeLevels[index] < maxLevel)
        ++mUpgradeLevels[index];
}

void SurvivalGame::AddTestShards(int amount)
{
    mShards = std::max(0, mShards + amount);
}

void SurvivalGame::SetTestHealth(int health)
{
    mHealth = std::max(0, std::min(health, mMaxHealth));
}

void SurvivalGame::SetTestPylonArchetype(int index, PylonArchetype archetype)
{
    if (index < 0 || index >= MaxPylons)
        return;
    if (!mPylons[(size_t)index].InUse)
        return;
    mPylons[(size_t)index].Archetype = archetype;
}

void SurvivalGame::SpawnTestSkull(float x, float z)
{
    const int slot = FirstFreeEnemySlot();
    if (slot < 0)
        return;

    ResetEnemyForSpawn(slot, x, z, false);
}

void SurvivalGame::DamageTestEnemy(int index, int amount)
{
    if (index < 0 || index >= MaxEnemies)
        return;
    Enemy& enemy = mEnemies[(size_t)index];
    if (!enemy.Active)
        return;

    enemy.Health -= amount;
    enemy.HitFlash = 0.15f;
    if (enemy.Health <= 0)
        KillSkull(index, enemy.X, enemy.Z);
}



const char* SurvivalGame::PresetName(DifficultyPreset preset)
{
    switch (preset)
    {
    case DifficultyPreset::Relaxed: return "RELAXED";
    case DifficultyPreset::Standard: return "STANDARD";
    case DifficultyPreset::Nightmare: return "NIGHTMARE";
    }
    return "STANDARD";
}

void SurvivalGame::SetStaticColliders(std::vector<CircleCollider> colliders)
{
    mStaticColliders = std::move(colliders);
}

void SurvivalGame::SetPylonSpots(std::vector<PylonSpot> spots)
{
    mPylonSpots = std::move(spots);
}

void SurvivalGame::ResetRun()
{
    // Every run starts from the same RNG stream for the same seed; spawning
    // below consumes randomness, so reseed before anything else.
    mRng.seed(mSeed);
    mAccumulator = 0.0f;

    mState = RunState::Ready;
    mPhase = GamePhase::Purify;
    mBoss = {};
    mBossIntroTimer = 0.0f;
    mPlayer = {};
    mMaxHealth = MaxHealth;
    mHealth = mMaxHealth;
    mShards = 0;
    for (int& level : mUpgradeLevels)
        level = 0;
    for (UpgradeOffer& offer : mUpgradeOffers)
        offer = {};
    mSurvivalTime = 0.0f;
    mDayTime = 0.0f;
    mScore = 0.0f;
    mBonusScore = 0.0f;
    mInvulnerableTimer = 0.0f;
    mHitFlash = 0.0f;
    mFormationAngle = 0.0f;
    mAttackStartCooldown = 0.0f;
    mGlobalFireCooldown = 0.0f;
    mAttackSilence = 0.0f;
    mMeleeCooldown = 0.0f;
    mBoltCooldown = 0.0f;
    mMeleePhase = MeleePhase::Idle;
    mMeleePhaseTimer = 0.0f;
    mBufferedMelee = false;
    mMeleeHitSkulls = 0;
    mMeleeHitZombies = 0;
    mMeleeHitWardens = 0;
    mMeleeHitLiches = 0;
    mMeleeHitPylons = 0;
    mMeleeHitBoss = false;
    mMeleeEmittedHit = false;
    mParryGraceTimer = 0.0f;
    mRiposteTimer = 0.0f;
    mMeleeRiposteActive = false;
    mVeilConduitDashUsed = false;
    mShopCoreBought = false;
    mShopRerollCount = 0;
    mShopMendUsed = false;
    mShopChosenSlot = -1;
    mPendingDash = false;
    mPendingMelee = false;
    mPendingBolt = false;
    mPendingUltimate = false;
    mReinforceTimer = 0.0f;
    mEliteReinforceTimer = 0.0f;
    mNewBestScore = false;
    mKillCount = 0;
    mDestroyedPylonCount = 0;
    mEventCount = 0;
    mHexSlow = 1.0f;
    mHexBlocksDash = false;

    const Difficulty start = DifficultyAt(0.0f);
    mActiveEnemyCount = start.EnemyCount;
    mActiveZombieCount = 0;
    mActiveWardenCount = 0;
    mActiveLichCount = 0;

    mActivePylonCount = std::min<int>((int)mPylonSpots.size(), MaxPylons);
    mActivePylonCount = std::min(mActivePylonCount, start.PylonCount);

    for (auto& enemy : mEnemies)
        enemy = {};

    for (auto& zombie : mZombies)
        zombie = {};

    for (auto& warden : mWardens)
        warden = {};

    for (auto& lich : mLiches)
        lich = {};

    for (auto& hex : mHexes)
        hex = {};

    for (auto& pickup : mPickups)
        pickup = {};

    for (auto& fireball : mFireballs)
        fireball = {};

    for (auto& bolt : mBolts)
        bolt = {};

    for (auto& pylon : mPylons)
        pylon = {};

    for (int i = 0; i < mActivePylonCount; ++i)
    {
        Pylon& pylon = mPylons[(size_t)i];
        pylon.InUse = true;
        pylon.Alive = true;
        pylon.X = mPylonSpots[(size_t)i].X;
        pylon.Z = mPylonSpots[(size_t)i].Z;
        pylon.MaxHealth = start.PylonHealth;
        pylon.Health = start.PylonHealth;
    }

    AssignPylonArchetypes();

    for (int i = 0; i < mActiveEnemyCount; ++i)
        ActivateEnemy(i, false);

    mEventCount = 0;
}

void SurvivalGame::AssignPylonArchetypes()
{
    // Cycle through all three archetypes first (so a run always covers them)
    // and shuffle deterministically with the run's RNG.
    uint8_t order[MaxPylons] = {};
    for (int i = 0; i < mActivePylonCount; ++i)
        order[i] = (uint8_t)(i % 3);
    for (int i = mActivePylonCount - 1; i > 0; --i)
    {
        const int j = (int)RandomRange(0.0f, (float)(i + 1) - 0.001f);
        std::swap(order[i], order[j]);
    }
    for (int i = 0; i < mActivePylonCount; ++i)
        mPylons[(size_t)i].Archetype = (PylonArchetype)order[i];
}

void SurvivalGame::StartRun()
{
    if (mState != RunState::Ready && mState != RunState::GameOver)
        return;

    if (mState == RunState::GameOver)
        ResetRun();

    mState = RunState::Playing;
    mSurvivalTime = 0.0f;
    mScore = 0.0f;
    mBonusScore = 0.0f;
    mInvulnerableTimer = 0.0f;
    mHitFlash = 0.0f;
    mAttackStartCooldown = 0.5f;
    mGlobalFireCooldown = 0.0f;
    mAttackSilence = StartGraceTime;
    mMeleeCooldown = 0.0f;
    mBoltCooldown = 0.0f;
    mMeleePhase = MeleePhase::Idle;
    mMeleePhaseTimer = 0.0f;
    mBufferedMelee = false;
    mMeleeHitSkulls = 0;
    mMeleeHitZombies = 0;
    mMeleeHitWardens = 0;
    mMeleeHitLiches = 0;
    mMeleeHitPylons = 0;
    mMeleeHitBoss = false;
    mMeleeEmittedHit = false;
    mParryGraceTimer = 0.0f;
    mRiposteTimer = 0.0f;
    mMeleeRiposteActive = false;
    mVeilConduitDashUsed = false;
    mShopCoreBought = false;
    mShopRerollCount = 0;
    mShopMendUsed = false;
    mShopChosenSlot = -1;
    mPendingDash = false;
    mPendingMelee = false;
    mPendingBolt = false;
    mPendingUltimate = false;
    mReinforceTimer = 0.0f;
    mNewBestScore = false;

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active)
            continue;
        enemy.Phase = EnemyPhase::Reposition;
        enemy.PhaseTimer = 0.0f;
        enemy.ChargeProgress = 0.0f;
        enemy.AttackCooldown = 2.4f + 0.4f * (float)i;
    }

    for (int i = 0; i < MaxWardens; ++i)
    {
        Warden& warden = mWardens[(size_t)i];
        if (!warden.Active)
            continue;
        warden.Phase = WardenPhase::Stalk;
        warden.PhaseTimer = 0.0f;
        warden.AttackCooldown = 2.0f + 0.5f * (float)i;
    }

    for (int i = 0; i < MaxLiches; ++i)
    {
        Lich& lich = mLiches[(size_t)i];
        if (!lich.Active)
            continue;
        lich.Phase = LichPhase::Hover;
        lich.HexCooldown = 2.0f;
        lich.BoltCooldown = 4.0f;
    }

    mEventCount = 0;
}

void SurvivalGame::SetPaused(bool paused)
{
    if (paused && mState == RunState::Playing)
    {
        mState = RunState::Paused;
        mPendingDash = false;
        mPendingMelee = false;
        mPendingBolt = false;
        mPendingUltimate = false;
        mBufferedMelee = false;
    }
    else if (!paused && mState == RunState::Paused)
    {
        mState = RunState::Playing;
    }
}

void SurvivalGame::RestartRun()
{
    ResetRun();
    StartRun();
}

void SurvivalGame::Advance(float frameDt, float inputX, float inputZ,
                           bool dashRequested, bool meleeRequested,
                           bool boltRequested, bool blockHeld,
                           bool ultimateRequested, float aimX, float aimZ)
{
    if (mState != RunState::Playing)
    {
        mPendingDash = false;
        mPendingMelee = false;
        mPendingBolt = false;
        mPendingUltimate = false;
        return;
    }

    mEventCount = 0;

    // The pylon shop freezes time; purchases arrive through TryBuyUpgrade()
    // and events emitted while Choosing are handled by ProcessGameEvents().
    if (mPhase == GamePhase::Choosing)
    {
        mAccumulator = 0.0f;
        mPendingDash = false;
        mPendingMelee = false;
        mPendingBolt = false;
        mPendingUltimate = false;
        return;
    }

    // Latch edge-triggered inputs until a fixed step consumes them. At render
    // rates above 120 Hz most frames run no step, so dropping the edge here
    // made clicks (especially melee) feel unresponsive.
    mPendingDash = mPendingDash || dashRequested;
    mPendingMelee = mPendingMelee || meleeRequested;
    mPendingBolt = mPendingBolt || boltRequested;
    mPendingUltimate = mPendingUltimate || ultimateRequested;

    mAccumulator += Clampf(frameDt, 0.0f, 0.05f);

    int steps = 0;
    bool firstStep = true;
    while (mAccumulator >= FixedDt && steps < MaxSubSteps)
    {
        Step(FixedDt, inputX, inputZ,
             firstStep && mPendingDash,
             firstStep && mPendingMelee,
             firstStep && mPendingBolt,
             blockHeld,
             firstStep && mPendingUltimate,
             aimX, aimZ);
        mPendingDash = false;
        mPendingMelee = false;
        mPendingBolt = false;
        mPendingUltimate = false;
        mAccumulator -= FixedDt;
        ++steps;
        firstStep = false;

        if (mState != RunState::Playing || mPhase == GamePhase::Choosing)
            break;
    }

    // Drop any backlog instead of spiralling (unreachable with the 0.05 s clamp,
    // but keeps the guard explicit).
    if (steps == MaxSubSteps)
        mAccumulator = 0.0f;
}

void SurvivalGame::Step(float dt, float inputX, float inputZ, bool dashRequested,
                        bool meleeRequested, bool boltRequested, bool blockHeld,
                        bool ultimateRequested, float aimX, float aimZ)
{
    if (mState != RunState::Playing)
        return;

    // Snapshot positions for render interpolation.
    mPlayer.PrevX = mPlayer.X;
    mPlayer.PrevZ = mPlayer.Z;
    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        enemy.PrevX = enemy.X;
        enemy.PrevZ = enemy.Z;
    }
    for (int i = 0; i < mActiveZombieCount; ++i)
    {
        Zombie& zombie = mZombies[(size_t)i];
        zombie.PrevX = zombie.X;
        zombie.PrevZ = zombie.Z;
    }
    for (int i = 0; i < MaxWardens; ++i)
    {
        Warden& warden = mWardens[(size_t)i];
        warden.PrevX = warden.X;
        warden.PrevZ = warden.Z;
    }
    for (int i = 0; i < MaxLiches; ++i)
    {
        Lich& lich = mLiches[(size_t)i];
        lich.PrevX = lich.X;
        lich.PrevZ = lich.Z;
    }
    if (mBoss.Active)
    {
        mBoss.PrevX = mBoss.X;
        mBoss.PrevZ = mBoss.Z;
    }

    mSurvivalTime += dt;
    mDayTime += dt;
    if (mDayTime >= DayCycleLength)
        mDayTime -= DayCycleLength;
    mScore = std::floor(mSurvivalTime * 10.0f) + mBonusScore;

    mInvulnerableTimer = std::max(0.0f, mInvulnerableTimer - dt);
    mHitFlash = std::max(0.0f, mHitFlash - dt);
    mFormationAngle += mTuning.FormationDrift * dt;

    mPlayer.DashCooldown = std::max(0.0f, mPlayer.DashCooldown - dt);
    mPlayer.BlockCooldown = std::max(0.0f, mPlayer.BlockCooldown - dt);
    mMeleeCooldown = std::max(0.0f, mMeleeCooldown - dt);
    mBoltCooldown = std::max(0.0f, mBoltCooldown - dt);
    mReinforceTimer = std::max(0.0f, mReinforceTimer - dt);
    mEliteReinforceTimer = std::max(0.0f, mEliteReinforceTimer - dt);
    mParryGraceTimer = std::max(0.0f, mParryGraceTimer - dt);
    mRiposteTimer = std::max(0.0f, mRiposteTimer - dt);

    // Resolve curse circles before movement so the slow and dash lock apply
    // to this step's input.
    UpdateHexes(dt);

    // The boss arena intro runs on its own timer; the knight may reposition.
    if (mPhase == GamePhase::BossIntro)
    {
        mBossIntroTimer -= dt;
        if (mBossIntroTimer <= 0.0f)
            SpawnBoss();
    }

    if (dashRequested)
        TryDash(inputX, inputZ);

    // Guarding is level-triggered but blocked by cooldown, dashing and the
    // windup/active window of a swing (the guard can return in recovery).
    const bool swingBlocksGuard = mMeleePhase == MeleePhase::Windup ||
                                  mMeleePhase == MeleePhase::Active;
    const bool wantBlock = blockHeld &&
                           !swingBlocksGuard &&
                           mPlayer.BlockCooldown <= 0.0f &&
                           mPlayer.DashTime <= 0.0f;
    if (wantBlock && !mPlayer.Blocking)
    {
        mPlayer.Blocking = true;
        mPlayer.BlockHeldTime = 0.0f;
        PushEvent(EventType::BlockStarted);
    }
    else if (!wantBlock && mPlayer.Blocking)
    {
        mPlayer.Blocking = false;
        mPlayer.BlockHeldTime = 0.0f;
    }
    if (mPlayer.Blocking)
        mPlayer.BlockHeldTime += dt;

    if (ultimateRequested)
        TryUltimate();

    UpdatePlayer(dt, inputX, inputZ, aimX, aimZ);

    // Melee input buffering: presses in the last 0.14 s of cooldown fire the
    // next swing automatically the moment the cooldown reaches zero.
    if (mMeleeCooldown <= 0.0f && mBufferedMelee)
    {
        mBufferedMelee = false;
        TryMelee(aimX, aimZ);
    }
    else if (meleeRequested)
    {
        if (mMeleeCooldown <= 0.0f)
            TryMelee(aimX, aimZ);
        else if (mMeleeCooldown <= MeleeBufferWindow)
            mBufferedMelee = true;
    }
    UpdateMelee(dt);

    if (boltRequested)
        TryFireBolt(aimX, aimZ);

    SpawnReinforcements();

    UpdateEnemies(dt);
    UpdateZombies(dt);
    UpdateWardens(dt);
    UpdateLiches(dt);
    UpdateBoss(dt);
    UpdateAttacks(dt);
    UpdateFireballs(dt);
    UpdateBolts(dt);
    UpdatePickups(dt);
    UpdatePylons(dt);
    ResolveBodySeparation();
}

bool SurvivalGame::TryDash(float dirX, float dirZ)
{
    if (mState != RunState::Playing)
        return false;
    if (mPlayer.DashCooldown > 0.0f || mPlayer.DashTime > 0.0f)
        return false;
    // Cursed ground pins the knight: no soul dash while standing in it.
    if (mHexBlocksDash)
        return false;

    float length = Length2(dirX, dirZ);
    if (length < 0.05f)
    {
        // No input: dash where the knight is already facing.
        dirX = std::sin(mPlayer.Yaw);
        dirZ = std::cos(mPlayer.Yaw);
        length = 1.0f;
    }

    mPlayer.DashDirX = dirX / length;
    mPlayer.DashDirZ = dirZ / length;
    mPlayer.DashTime = DashDuration;
    mPlayer.DashCooldown = DashCooldownValue();
    // A dash grants i-frames; the existing invulnerability path consumes any
    // fireball it passes through without dealing damage.
    mInvulnerableTimer = std::max(mInvulnerableTimer, DashDuration + 0.03f);
    // Veil Conduit rewards at most one devoured fireball per dash.
    mVeilConduitDashUsed = false;
    // Dash cancels any windup/active/recover swing immediately.
    CancelMelee();

    PushEvent(EventType::DashStarted);
    return true;
}

SurvivalGame::Difficulty SurvivalGame::DifficultyAt(float time) const
{
    // Presets stretch or compress the tier timeline and then scale the result.
    float timeScale = 1.0f;
    if (mPreset == DifficultyPreset::Relaxed)
        timeScale = 1.35f;
    else if (mPreset == DifficultyPreset::Nightmare)
        timeScale = 0.80f;

    const float tierTime = time / timeScale;
    Difficulty difficulty;
    int tier = 0;

    if (tierTime < 20.0f)
    {
        tier = 0;
        difficulty.EnemyCount = 3;
        difficulty.MaxSimultaneousWindup = 1;
        difficulty.MaxActiveFireballs = 3;
        difficulty.WindupTime = 0.95f;
        difficulty.GlobalFireInterval = 1.00f;
        difficulty.EnemyAttackCooldown = 3.2f;
        difficulty.FireballSpeed = 9.5f;
        difficulty.EnemySpeed = 2.8f;
        difficulty.AimLead = 0.25f;
        difficulty.ZombieCount = 0;
        difficulty.ZombieSpeed = 3.6f;
        difficulty.SkullHealth = 1;
    }
    else if (tierTime < 45.0f)
    {
        tier = 1;
        difficulty.EnemyCount = 4;
        difficulty.MaxSimultaneousWindup = 1;
        difficulty.MaxActiveFireballs = 4;
        difficulty.WindupTime = 0.88f;
        difficulty.GlobalFireInterval = 0.90f;
        difficulty.EnemyAttackCooldown = 3.0f;
        difficulty.FireballSpeed = 10.5f;
        difficulty.EnemySpeed = 3.0f;
        difficulty.AimLead = 0.35f;
        difficulty.ZombieCount = 1;
        difficulty.ZombieSpeed = 3.6f;
        difficulty.SkullHealth = 1;
    }
    else if (tierTime < 75.0f)
    {
        tier = 2;
        difficulty.EnemyCount = 5;
        difficulty.MaxSimultaneousWindup = 2;
        difficulty.MaxActiveFireballs = 5;
        difficulty.WindupTime = 0.80f;
        difficulty.GlobalFireInterval = 0.78f;
        difficulty.EnemyAttackCooldown = 2.8f;
        difficulty.FireballSpeed = 11.0f;
        difficulty.EnemySpeed = 3.2f;
        difficulty.AimLead = 0.45f;
        difficulty.ZombieCount = 2;
        difficulty.ZombieSpeed = 3.8f;
        difficulty.SkullHealth = 1;
    }
    else if (tierTime < 105.0f)
    {
        tier = 3;
        difficulty.EnemyCount = 6;
        difficulty.MaxSimultaneousWindup = 2;
        difficulty.MaxActiveFireballs = 6;
        difficulty.WindupTime = 0.74f;
        difficulty.GlobalFireInterval = 0.68f;
        difficulty.EnemyAttackCooldown = 2.6f;
        difficulty.FireballSpeed = 12.0f;
        difficulty.EnemySpeed = 3.3f;
        difficulty.AimLead = 0.50f;
        difficulty.ZombieCount = 3;
        difficulty.ZombieSpeed = 4.0f;
        difficulty.SkullHealth = 2;
    }
    else
    {
        tier = 4;
        difficulty.EnemyCount = 6;
        difficulty.MaxSimultaneousWindup = 2;
        difficulty.MaxActiveFireballs = 6;
        difficulty.WindupTime = 0.68f;
        difficulty.GlobalFireInterval = 0.60f;
        difficulty.EnemyAttackCooldown = 2.4f;
        difficulty.FireballSpeed = 12.5f;
        difficulty.EnemySpeed = 3.4f;
        difficulty.AimLead = 0.55f;
        difficulty.ZombieCount = 3;
        difficulty.ZombieSpeed = 4.2f;
        difficulty.SkullHealth = 2;
    }

    difficulty.PylonCount = 5;
    difficulty.PylonHealth = 6;
    difficulty.GuardWaveZombies = 2;
    difficulty.ReinforceDelay = 4.0f;

    // New enemies enter on the existing tier timeline without touching the
    // skull/zombie values above (D12). The warden arrives with tier 2 (20 s)
    // so it is met inside a normal run; the lich follows a tier later.
    int wardenCount = 0;
    int lichCount = 0;
    if (tier == 1)
    {
        wardenCount = 1;
    }
    else if (tier == 2)
    {
        wardenCount = 1;
        lichCount = 1;
    }
    else if (tier >= 3)
    {
        wardenCount = 2;
        lichCount = (tier >= 4) ? 2 : 1;
    }
    if (mPreset == DifficultyPreset::Relaxed && tier >= 2)
    {
        wardenCount = std::max(0, wardenCount - 1);
        lichCount = (tier >= 4) ? lichCount : 0;
    }
    else if (mPreset == DifficultyPreset::Nightmare && tier >= 2)
    {
        wardenCount = std::min(MaxWardens, wardenCount + 1);
        if (tier >= 3)
            lichCount = std::min(MaxLiches, lichCount + 1);
    }
    difficulty.WardenCount = wardenCount;
    difficulty.LichCount = lichCount;

    if (mPreset == DifficultyPreset::Relaxed)
    {
        difficulty.EnemyCount = std::max(2, difficulty.EnemyCount - 1);
        difficulty.WindupTime *= 1.15f;
        difficulty.GlobalFireInterval *= 1.20f;
        difficulty.EnemyAttackCooldown *= 1.20f;
        difficulty.FireballSpeed *= 0.88f;
        difficulty.AimLead *= 0.70f;
        difficulty.ZombieCount = std::max(0, difficulty.ZombieCount - 1);
        difficulty.ZombieSpeed *= 0.90f;
        difficulty.PylonCount = 4;
        difficulty.PylonHealth = 5;
        difficulty.GuardWaveZombies = 1;
        difficulty.ReinforceDelay *= 1.30f;
    }
    else if (mPreset == DifficultyPreset::Nightmare)
    {
        difficulty.WindupTime *= 0.85f;
        difficulty.GlobalFireInterval *= 0.82f;
        difficulty.EnemyAttackCooldown *= 0.85f;
        difficulty.FireballSpeed *= 1.10f;
        difficulty.AimLead *= 1.25f;
        difficulty.ZombieCount = std::min(MaxZombies, difficulty.ZombieCount + 1);
        difficulty.ZombieSpeed *= 1.10f;
        difficulty.PylonCount = 6;
        difficulty.PylonHealth = 7;
        difficulty.GuardWaveZombies = 3;
        difficulty.ReinforceDelay *= 0.80f;
    }

    return difficulty;
}

float SurvivalGame::GetDaylightFactor() const
{
    // 120 s cycle: day [0,52) -> dusk [52,60) -> night [60,112) -> dawn [112,120)
    constexpr float DayEnd = 52.0f;
    constexpr float DuskEnd = 60.0f;
    constexpr float NightEnd = 112.0f;

    const float t = mDayTime;
    if (t < DayEnd)
        return 1.0f;
    if (t < DuskEnd)
        return 1.0f - SmoothStep((t - DayEnd) / (DuskEnd - DayEnd));
    if (t < NightEnd)
        return 0.0f;
    return SmoothStep((t - NightEnd) / (DayCycleLength - NightEnd));
}

float SurvivalGame::EffectiveWindupTime() const
{
    // Skulls charge more slowly in daylight and return to base speed at night.
    return DifficultyAt(mSurvivalTime).WindupTime * Lerp(1.0f, 1.5f, GetDaylightFactor());
}

void SurvivalGame::ResetEnemyForSpawn(int index, float x, float z, bool spawning)
{
    Enemy& enemy = mEnemies[(size_t)index];
    enemy = {};
    enemy.Active = true;
    enemy.X = x;
    enemy.Z = z;
    enemy.PrevX = x;
    enemy.PrevZ = z;
    enemy.Phase = spawning ? EnemyPhase::Spawning : EnemyPhase::Reposition;
    enemy.SwayPhase = RandomRange(0.0f, TwoPi);
    enemy.AttackCooldown = spawning ? 999.0f : (2.4f + 0.4f * (float)index);
    enemy.Health = DifficultyAt(mSurvivalTime).SkullHealth;
    enemy.TargetX = x;
    enemy.TargetZ = z;
    enemy.AimX = mPlayer.X;
    enemy.AimZ = mPlayer.Z;

    const float dx = mPlayer.X - x;
    const float dz = mPlayer.Z - z;
    enemy.Yaw = std::atan2(-dx, -dz);

    mActiveEnemyCount = std::max(mActiveEnemyCount, index + 1);
}

void SurvivalGame::ActivateEnemy(int index, bool spawning)
{
    if (index < 0 || index >= MaxEnemies)
        return;

    if (!spawning)
    {
        const float angle = -Pi * 0.5f + TwoPi * (float)index / 3.0f;
        ResetEnemyForSpawn(index,
                           mPlayer.X + std::cos(angle) * mTuning.FormationRadiusNear,
                           mPlayer.Z + std::sin(angle) * mTuning.FormationRadiusNear,
                           false);
        return;
    }

    float bestX = mPlayer.X + 17.0f;
    float bestZ = mPlayer.Z;
    float bestScore = -1.0f;

    for (int attempt = 0; attempt < (int)mTuning.SpawnAttempts; ++attempt)
    {
        const float angle = RandomRange(0.0f, TwoPi);
        const float radius = RandomRange(mTuning.SpawnRadiusMin,
                                         mTuning.SpawnRadiusMax);
        const float x = mPlayer.X + std::cos(angle) * radius;
        const float z = mPlayer.Z + std::sin(angle) * radius;

        if (IsBlockedAt(x, z, 0.9f))
            continue;

        float minPlayerDist = Length2(x - mPlayer.X, z - mPlayer.Z);
        float minEnemyDist = 1000.0f;
        for (int other = 0; other < MaxEnemies; ++other)
        {
            if (other == index)
                continue;
            const Enemy& enemy = mEnemies[(size_t)other];
            if (!enemy.Active)
                continue;
            minEnemyDist = std::min(minEnemyDist,
                Length2(x - enemy.X, z - enemy.Z));
        }

        const float score = std::min(minPlayerDist, minEnemyDist);
        if (score > bestScore)
        {
            bestScore = score;
            bestX = x;
            bestZ = z;
        }

        if (minPlayerDist >= mTuning.SpawnPlayerClearance &&
            minEnemyDist >= mTuning.SpawnEnemyClearance)
            break;
    }

    // Hard floor (P7): if every sample was too close, push the chosen point
    // out to the minimum radius before resolving colliders.
    {
        float dx = bestX - mPlayer.X;
        float dz = bestZ - mPlayer.Z;
        float dist = Length2(dx, dz);
        const float hardMin = mTuning.SpawnHardFloor;
        if (dist < hardMin)
        {
            if (dist < 1e-4f)
            {
                dx = 0.0f;
                dz = 1.0f;
                dist = 1.0f;
            }
            bestX = mPlayer.X + dx / dist * hardMin;
            bestZ = mPlayer.Z + dz / dist * hardMin;
        }
    }

    ClampToWorld(bestX, bestZ, WorldRadius - 1.0f);
    ResolveStaticColliders(bestX, bestZ, 0.9f);
    ClampToWorld(bestX, bestZ, WorldRadius - 1.0f);
    ResetEnemyForSpawn(index, bestX, bestZ, true);
}

void SurvivalGame::ActivateEnemyNear(int index, float centerX, float centerZ,
                                     float minRadius, float maxRadius)
{
    if (index < 0 || index >= MaxEnemies)
        return;

    float bestX = centerX + minRadius;
    float bestZ = centerZ;
    float bestScore = -1.0f;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const float angle = RandomRange(0.0f, TwoPi);
        const float radius = RandomRange(minRadius, maxRadius);
        const float x = centerX + std::cos(angle) * radius;
        const float z = centerZ + std::sin(angle) * radius;

        if (IsBlockedAt(x, z, 0.9f))
            continue;

        const float minPlayerDist = Length2(x - mPlayer.X, z - mPlayer.Z);
        const float score = minPlayerDist;
        if (score > bestScore)
        {
            bestScore = score;
            bestX = x;
            bestZ = z;
        }
    }

    ClampToWorld(bestX, bestZ, WorldRadius - 1.0f);
    ResolveStaticColliders(bestX, bestZ, 0.9f);
    ClampToWorld(bestX, bestZ, WorldRadius - 1.0f);
    ResetEnemyForSpawn(index, bestX, bestZ, true);
}

void SurvivalGame::ResetZombieForSpawn(int index, float x, float z)
{
    Zombie& zombie = mZombies[(size_t)index];
    zombie = {};
    zombie.Active = true;
    zombie.Phase = ZombiePhase::Spawning;
    zombie.X = x;
    zombie.Z = z;
    zombie.PrevX = x;
    zombie.PrevZ = z;
    zombie.SwayPhase = RandomRange(0.0f, TwoPi);
    zombie.Health = 2;

    const float dx = mPlayer.X - x;
    const float dz = mPlayer.Z - z;
    zombie.Yaw = std::atan2(dx, dz);

    mActiveZombieCount = std::max(mActiveZombieCount, index + 1);
    PushEvent(EventType::ZombieSpawned, index);
}

void SurvivalGame::ActivateZombie(int index)
{
    if (index < 0 || index >= MaxZombies)
        return;

    // Same rejection sampling as the skull spawn so the risen claw out of the
    // ground away from the player, from each other and from solid props.
    float bestX = mPlayer.X + 17.0f;
    float bestZ = mPlayer.Z;
    float bestScore = -1.0f;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const float angle = RandomRange(0.0f, TwoPi);
        const float radius = RandomRange(16.0f, 19.0f);
        const float x = mPlayer.X + std::cos(angle) * radius;
        const float z = mPlayer.Z + std::sin(angle) * radius;

        if (IsBlockedAt(x, z, 0.9f))
            continue;

        float minPlayerDist = Length2(x - mPlayer.X, z - mPlayer.Z);
        float minOtherDist = 1000.0f;
        for (int other = 0; other < MaxZombies; ++other)
        {
            if (other == index)
                continue;
            const Zombie& zombie = mZombies[(size_t)other];
            if (!zombie.Active)
                continue;
            minOtherDist = std::min(minOtherDist,
                Length2(x - zombie.X, z - zombie.Z));
        }

        const float score = std::min(minPlayerDist, minOtherDist);
        if (score > bestScore)
        {
            bestScore = score;
            bestX = x;
            bestZ = z;
        }

        if (minPlayerDist >= mTuning.SpawnPlayerClearance &&
            minOtherDist >= mTuning.SpawnEnemyClearance)
            break;
    }

    // Hard floor (P7): never claw out right on top of the knight.
    {
        float dx = bestX - mPlayer.X;
        float dz = bestZ - mPlayer.Z;
        float dist = Length2(dx, dz);
        const float hardMin = mTuning.SpawnHardFloor;
        if (dist < hardMin)
        {
            if (dist < 1e-4f)
            {
                dx = 0.0f;
                dz = 1.0f;
                dist = 1.0f;
            }
            bestX = mPlayer.X + dx / dist * hardMin;
            bestZ = mPlayer.Z + dz / dist * hardMin;
        }
    }

    ClampToWorld(bestX, bestZ, WorldRadius - 1.5f);
    ResolveStaticColliders(bestX, bestZ, 0.9f);
    ClampToWorld(bestX, bestZ, WorldRadius - 1.5f);
    ResetZombieForSpawn(index, bestX, bestZ);
}

void SurvivalGame::ActivateZombieNear(int index, float centerX, float centerZ,
                                      float minRadius, float maxRadius)
{
    if (index < 0 || index >= MaxZombies)
        return;

    float bestX = centerX + minRadius;
    float bestZ = centerZ;
    float bestScore = -1.0f;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const float angle = RandomRange(0.0f, TwoPi);
        const float radius = RandomRange(minRadius, maxRadius);
        const float x = centerX + std::cos(angle) * radius;
        const float z = centerZ + std::sin(angle) * radius;

        if (IsBlockedAt(x, z, 0.9f))
            continue;

        const float minPlayerDist = Length2(x - mPlayer.X, z - mPlayer.Z);
        const float score = minPlayerDist;
        if (score > bestScore)
        {
            bestScore = score;
            bestX = x;
            bestZ = z;
        }
    }

    ClampToWorld(bestX, bestZ, WorldRadius - 1.5f);
    ResolveStaticColliders(bestX, bestZ, 0.9f);
    ClampToWorld(bestX, bestZ, WorldRadius - 1.5f);
    ResetZombieForSpawn(index, bestX, bestZ);
}

void SurvivalGame::ResetWardenForSpawn(int index, float x, float z)
{
    Warden& warden = mWardens[(size_t)index];
    warden = {};
    warden.Active = true;
    warden.X = x;
    warden.Z = z;
    warden.PrevX = x;
    warden.PrevZ = z;
    warden.Health = WardenHealth;
    warden.Phase = WardenPhase::Spawning;
    warden.AttackCooldown = 2.0f;

    const float dx = mPlayer.X - x;
    const float dz = mPlayer.Z - z;
    warden.Yaw = std::atan2(dx, dz);

    mActiveWardenCount = std::max(mActiveWardenCount, index + 1);
    PushEvent(EventType::WardenSpawned, index, x, z);
}

void SurvivalGame::ActivateWarden(int index)
{
    if (index < 0 || index >= MaxWardens)
        return;

    float bestX = mPlayer.X + 22.0f;
    float bestZ = mPlayer.Z;
    float bestScore = -1.0f;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const float angle = RandomRange(0.0f, TwoPi);
        const float radius = RandomRange(20.0f, 26.0f);
        const float x = mPlayer.X + std::cos(angle) * radius;
        const float z = mPlayer.Z + std::sin(angle) * radius;

        if (IsBlockedAt(x, z, 1.3f))
            continue;

        const float minPlayerDist = Length2(x - mPlayer.X, z - mPlayer.Z);
        if (minPlayerDist > bestScore)
        {
            bestScore = minPlayerDist;
            bestX = x;
            bestZ = z;
        }

        if (minPlayerDist >= 20.0f)
            break;
    }

    ClampToWorld(bestX, bestZ, WorldRadius - 1.5f);
    ResolveStaticColliders(bestX, bestZ, 1.0f);
    ClampToWorld(bestX, bestZ, WorldRadius - 1.5f);
    ResetWardenForSpawn(index, bestX, bestZ);
}

void SurvivalGame::ResetLichForSpawn(int index, float x, float z)
{
    Lich& lich = mLiches[(size_t)index];
    lich = {};
    lich.Active = true;
    lich.X = x;
    lich.Z = z;
    lich.PrevX = x;
    lich.PrevZ = z;
    lich.Health = LichHealth;
    lich.Phase = LichPhase::Spawning;
    lich.HexCooldown = 1.6f;
    lich.BoltCooldown = 3.5f;

    const float dx = mPlayer.X - x;
    const float dz = mPlayer.Z - z;
    lich.Yaw = std::atan2(dx, dz);

    mActiveLichCount = std::max(mActiveLichCount, index + 1);
    PushEvent(EventType::LichSpawned, index, x, z);
}

void SurvivalGame::ActivateLich(int index)
{
    if (index < 0 || index >= MaxLiches)
        return;

    float bestX = mPlayer.X + 18.0f;
    float bestZ = mPlayer.Z;
    float bestScore = -1.0f;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const float angle = RandomRange(0.0f, TwoPi);
        const float radius = RandomRange(16.0f, 22.0f);
        const float x = mPlayer.X + std::cos(angle) * radius;
        const float z = mPlayer.Z + std::sin(angle) * radius;

        if (IsBlockedAt(x, z, 1.0f))
            continue;

        const float minPlayerDist = Length2(x - mPlayer.X, z - mPlayer.Z);
        if (minPlayerDist > bestScore)
        {
            bestScore = minPlayerDist;
            bestX = x;
            bestZ = z;
        }

        if (minPlayerDist >= 16.0f)
            break;
    }

    ClampToWorld(bestX, bestZ, WorldRadius - 1.5f);
    ResolveStaticColliders(bestX, bestZ, 1.0f);
    ClampToWorld(bestX, bestZ, WorldRadius - 1.5f);
    ResetLichForSpawn(index, bestX, bestZ);
}

void SurvivalGame::SpawnReinforcements()
{
    // The arena is sealed for the boss: no ordinary waves or elites.
    if (mPhase != GamePhase::Purify)
        return;

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);

    // Ordinary skull/zombie waves pause for a few seconds after any kill.
    if (mReinforceTimer <= 0.0f)
    {
        while (mActiveEnemyCount < difficulty.EnemyCount &&
               mActiveEnemyCount < MaxEnemies)
        {
            ActivateEnemy(mActiveEnemyCount, true);
        }

        while (CountActiveEnemies() < difficulty.EnemyCount)
        {
            const int slot = FirstFreeEnemySlot();
            if (slot < 0)
                break;
            ActivateEnemy(slot, true);
            if (!mEnemies[(size_t)slot].Active)
                break;
        }

        while (mActiveZombieCount < difficulty.ZombieCount &&
               mActiveZombieCount < MaxZombies)
        {
            ActivateZombie(mActiveZombieCount);
        }

        while (CountActiveZombies() < difficulty.ZombieCount)
        {
            const int slot = FirstFreeZombieSlot();
            if (slot < 0)
                break;
            ActivateZombie(slot);
            if (!mZombies[(size_t)slot].Active)
                break;
        }
    }

    // Elites use their own delay so continuous skull kills never starve them.
    if (mEliteReinforceTimer <= 0.0f)
    {
        while (CountActiveWardens() < difficulty.WardenCount &&
               CountActiveWardens() < MaxWardens)
        {
            const int slot = FirstFreeWardenSlot();
            if (slot < 0)
                break;
            ActivateWarden(slot);
            if (!mWardens[(size_t)slot].Active)
                break;
        }

        while (CountActiveLiches() < difficulty.LichCount &&
               CountActiveLiches() < MaxLiches)
        {
            const int slot = FirstFreeLichSlot();
            if (slot < 0)
                break;
            ActivateLich(slot);
            if (!mLiches[(size_t)slot].Active)
                break;
        }
    }
}

bool SurvivalGame::IsInActiveHex(float x, float z) const
{
    for (const HexZone& hex : mHexes)
    {
        if (!hex.Active || hex.Age < HexWarnTime)
            continue;
        const float dx = x - hex.X;
        const float dz = z - hex.Z;
        if (dx * dx + dz * dz <= HexRadius * HexRadius)
            return true;
    }
    return false;
}

void SurvivalGame::UpdateZombies(float dt)
{
    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    const float daylight = GetDaylightFactor();
    const float speedScale = Lerp(1.0f, 0.72f, daylight);

    for (int i = 0; i < mActiveZombieCount; ++i)
    {
        Zombie& zombie = mZombies[(size_t)i];
        if (!zombie.Active)
            continue;

        zombie.HitCooldown = std::max(0.0f, zombie.HitCooldown - dt);
        zombie.HitFlash = std::max(0.0f, zombie.HitFlash - dt);

        if (zombie.Phase == ZombiePhase::Spawning)
        {
            zombie.SpawnTimer += dt;
            zombie.VelX = 0.0f;
            zombie.VelZ = 0.0f;
            if (zombie.SpawnTimer >= ZombieSpawnTime)
            {
                zombie.SpawnTimer = ZombieSpawnTime;
                zombie.Phase = ZombiePhase::Chase;
                zombie.PhaseTimer = 0.0f;
            }
            ClampToWorld(zombie.X, zombie.Z, WorldRadius - 0.8f);
            ResolveStaticColliders(zombie.X, zombie.Z, 0.8f);
            continue;
        }

        float mobility = 1.0f;
        if (zombie.Phase == ZombiePhase::Recover)
        {
            zombie.PhaseTimer += dt;
            mobility = 0.5f;
            if (zombie.PhaseTimer >= ZombieRecoverTime)
            {
                zombie.Phase = ZombiePhase::Chase;
                zombie.PhaseTimer = 0.0f;
            }
        }

        const float toPlayerX = mPlayer.X - zombie.X;
        const float toPlayerZ = mPlayer.Z - zombie.Z;
        const float dist = Length2(toPlayerX, toPlayerZ);

        float desiredX = 0.0f;
        float desiredZ = 0.0f;
        if (dist > 1e-4f)
        {
            const float nx = toPlayerX / dist;
            const float nz = toPlayerZ / dist;

            // Each risen takes a slightly different approach lane so a pack
            // fans out instead of queueing on one straight line (M5-4).
            float dirX = nx;
            float dirZ = nz;
            if (dist > 2.5f)
            {
                const float bearing = std::atan2(nx, nz);
                const float side = (i % 2 == 0) ? 1.0f : -1.0f;
                const float laneAngle = bearing +
                    side * 0.55f * Clampf(dist / 10.0f, 0.0f, 1.0f);
                dirX = std::sin(laneAngle);
                dirZ = std::cos(laneAngle);
            }

            // Weave sideways while shambling so the approach does not read as a
            // straight line. Cursed ground bogs the risen down (G2).
            const float sway = mTuning.ZombieSwayAmount *
                std::sin(mSurvivalTime * mTuning.ZombieSwaySpeed + zombie.SwayPhase);
            const float hexScale = IsInActiveHex(zombie.X, zombie.Z)
                ? HexEnemySlowScale : 1.0f;
            const float speed = difficulty.ZombieSpeed * speedScale * mobility * hexScale;
            desiredX = (dirX - dirZ * sway) * speed;
            desiredZ = (dirZ + dirX * sway) * speed;
        }

        SteerAroundObstacles(zombie.X, zombie.Z, 0.8f, desiredX, desiredZ);

        const float blend = SmoothFactor(dt, 3.0f);
        zombie.VelX += (desiredX - zombie.VelX) * blend;
        zombie.VelZ += (desiredZ - zombie.VelZ) * blend;
        zombie.X += zombie.VelX * dt;
        zombie.Z += zombie.VelZ * dt;

        if (zombie.Phase == ZombiePhase::Chase &&
            zombie.HitCooldown <= 0.0f &&
            dist < ZombieContactRadius)
        {
            if (mInvulnerableTimer <= 0.0f && mState == RunState::Playing)
                ApplyPlayerHit();

            // Shoved back by the blow it just landed, then it has to close in again.
            zombie.Phase = ZombiePhase::Recover;
            zombie.PhaseTimer = 0.0f;
            zombie.HitCooldown = ZombieHitCooldown;
            const float inv = dist > 1e-4f ? 1.0f / dist : 0.0f;
            zombie.VelX = -toPlayerX * inv * ZombieKnockback;
            zombie.VelZ = -toPlayerZ * inv * ZombieKnockback;
        }

        zombie.Yaw = std::atan2(toPlayerX, toPlayerZ);
        ClampToWorld(zombie.X, zombie.Z, WorldRadius - 0.8f);
        ResolveStaticColliders(zombie.X, zombie.Z, 0.8f);
    }
}

void SurvivalGame::UpdateWardens(float dt)
{
    for (int i = 0; i < MaxWardens; ++i)
    {
        Warden& warden = mWardens[(size_t)i];
        if (!warden.Active)
            continue;

        warden.HitFlash = std::max(0.0f, warden.HitFlash - dt);
        warden.AttackCooldown = std::max(0.0f, warden.AttackCooldown - dt);

        const float toPlayerX = mPlayer.X - warden.X;
        const float toPlayerZ = mPlayer.Z - warden.Z;
        const float dist = Length2(toPlayerX, toPlayerZ);

        if (warden.Phase == WardenPhase::Spawning)
        {
            warden.SpawnTimer += dt;
            warden.VelX = 0.0f;
            warden.VelZ = 0.0f;
            if (warden.SpawnTimer >= WardenSpawnTime)
            {
                warden.SpawnTimer = WardenSpawnTime;
                warden.Phase = WardenPhase::Stalk;
                warden.PhaseTimer = 0.0f;
            }
            ClampToWorld(warden.X, warden.Z, WorldRadius - 1.2f);
            ResolveStaticColliders(warden.X, warden.Z, 0.9f);
            continue;
        }

        if (warden.Phase == WardenPhase::Windup)
        {
            warden.PhaseTimer += dt;
            warden.VelX = 0.0f;
            warden.VelZ = 0.0f;
            warden.Yaw = std::atan2(warden.ChargeDirX, warden.ChargeDirZ);
            if (warden.PhaseTimer >= WardenWindupTime)
            {
                warden.Phase = WardenPhase::Charge;
                warden.PhaseTimer = 0.0f;
                PushEvent(EventType::WardenCharge, i, warden.X, warden.Z);
            }
            continue;
        }

        if (warden.Phase == WardenPhase::Charge)
        {
            // Cursed ground eats the charge at double speed (roughly half
            // range) and leaves the warden recovering 0.4 s longer.
            const bool inHex = IsInActiveHex(warden.X, warden.Z);
            warden.PhaseTimer += dt * (inHex ? 2.0f : 1.0f);

            const float nextX = warden.X + warden.ChargeDirX * WardenChargeSpeed * dt;
            const float nextZ = warden.Z + warden.ChargeDirZ * WardenChargeSpeed * dt;
            const bool hitWall = Length2(nextX, nextZ) > WorldRadius - 1.0f ||
                                 IsBlockedAt(nextX, nextZ, 0.9f);

            if (!hitWall)
            {
                warden.X = nextX;
                warden.Z = nextZ;
            }

            const float playerDist = Length2(mPlayer.X - warden.X, mPlayer.Z - warden.Z);
            if (playerDist <= WardenChargeHitRadius + PlayerRadius &&
                mState == RunState::Playing)
            {
                if (mInvulnerableTimer <= 0.0f)
                {
                    ApplyPlayerHit();
                    mPlayer.X += warden.ChargeDirX * WardenKnockback;
                    mPlayer.Z += warden.ChargeDirZ * WardenKnockback;
                    ClampToWorld(mPlayer.X, mPlayer.Z, WorldRadius - PlayerRadius);
                    ResolveStaticColliders(mPlayer.X, mPlayer.Z, PlayerRadius);
                }
                PushEvent(EventType::WardenHit, i, warden.X, warden.Z);
                warden.Phase = WardenPhase::Recover;
                warden.PhaseTimer = inHex ? -0.4f : 0.0f;
                warden.AttackCooldown = WardenRecoverTime + 1.2f;
                continue;
            }

            if (hitWall || warden.PhaseTimer >= WardenChargeMaxTime)
            {
                if (hitWall)
                    PushEvent(EventType::WardenHit, i, warden.X, warden.Z);
                warden.Phase = WardenPhase::Recover;
                warden.PhaseTimer = inHex ? -0.4f : 0.0f;
                warden.AttackCooldown = hitWall
                    ? WardenWallRecoverTime + 1.0f
                    : WardenRecoverTime + WardenChargeCooldown;
            }
            continue;
        }

        if (warden.Phase == WardenPhase::Recover)
        {
            warden.PhaseTimer += dt;
            warden.VelX = 0.0f;
            warden.VelZ = 0.0f;
            if (warden.PhaseTimer >= WardenRecoverTime)
            {
                warden.Phase = WardenPhase::Stalk;
                warden.PhaseTimer = 0.0f;
            }
            ClampToWorld(warden.X, warden.Z, WorldRadius - 1.2f);
            ResolveStaticColliders(warden.X, warden.Z, 0.9f);
            continue;
        }

        // Stalk: hold the 5-9 m band and circle until the charge is ready.
        // Cursed ground slows the stalk walk.
        const float stalkSpeed = WardenStalkSpeed *
            (IsInActiveHex(warden.X, warden.Z) ? HexEnemySlowScale : 1.0f);
        float desiredX = 0.0f;
        float desiredZ = 0.0f;
        if (dist > 1e-4f)
        {
            const float nx = toPlayerX / dist;
            const float nz = toPlayerZ / dist;
            if (dist > 9.0f)
            {
                desiredX = nx * stalkSpeed;
                desiredZ = nz * stalkSpeed;
            }
            else if (dist < 5.0f)
            {
                desiredX = -nx * stalkSpeed * 0.75f;
                desiredZ = -nz * stalkSpeed * 0.75f;
            }
            else
            {
                const float side = (i % 2 == 0) ? 1.0f : -1.0f;
                desiredX = -nz * side * stalkSpeed * 0.55f;
                desiredZ = nx * side * stalkSpeed * 0.55f;
            }
        }

        SteerAroundObstacles(warden.X, warden.Z, 0.9f, desiredX, desiredZ);

        const float blend = SmoothFactor(dt, 3.0f);
        warden.VelX += (desiredX - warden.VelX) * blend;
        warden.VelZ += (desiredZ - warden.VelZ) * blend;
        warden.X += warden.VelX * dt;
        warden.Z += warden.VelZ * dt;

        if (dist > 1e-4f)
            warden.Yaw = std::atan2(toPlayerX, toPlayerZ);

        if (warden.AttackCooldown <= 0.0f &&
            mSurvivalTime >= StartGraceTime &&
            dist <= mTuning.WardenEngageMax &&
            dist >= mTuning.WardenEngageMin)
        {
            warden.Phase = WardenPhase::Windup;
            warden.PhaseTimer = 0.0f;

            // Lead the charge slightly so holding a straight line is unsafe.
            float leadX = mPlayer.X + mPlayer.VelX * mTuning.WardenLeadTime - warden.X;
            float leadZ = mPlayer.Z + mPlayer.VelZ * mTuning.WardenLeadTime - warden.Z;
            const float leadLen = Length2(leadX, leadZ);
            if (leadLen > 1e-4f)
            {
                warden.ChargeDirX = leadX / leadLen;
                warden.ChargeDirZ = leadZ / leadLen;
            }
            else
            {
                warden.ChargeDirX = std::sin(warden.Yaw);
                warden.ChargeDirZ = std::cos(warden.Yaw);
            }
            warden.Yaw = std::atan2(warden.ChargeDirX, warden.ChargeDirZ);
            PushEvent(EventType::WardenWindup, i, warden.X, warden.Z);
        }

        ClampToWorld(warden.X, warden.Z, WorldRadius - 1.2f);
        ResolveStaticColliders(warden.X, warden.Z, 0.9f);
    }
}

void SurvivalGame::UpdateLiches(float dt)
{
    for (int i = 0; i < MaxLiches; ++i)
    {
        Lich& lich = mLiches[(size_t)i];
        if (!lich.Active)
            continue;

        lich.HitFlash = std::max(0.0f, lich.HitFlash - dt);

        const float toPlayerX = mPlayer.X - lich.X;
        const float toPlayerZ = mPlayer.Z - lich.Z;
        const float dist = Length2(toPlayerX, toPlayerZ);

        if (lich.Phase == LichPhase::Spawning)
        {
            lich.SpawnTimer += dt;
            lich.VelX = 0.0f;
            lich.VelZ = 0.0f;
            if (lich.SpawnTimer >= LichSpawnTime)
            {
                lich.SpawnTimer = LichSpawnTime;
                lich.Phase = LichPhase::Hover;
                lich.HexCooldown = 1.6f;
                lich.BoltCooldown = 3.5f;
            }
            ClampToWorld(lich.X, lich.Z, WorldRadius - 1.2f);
            ResolveStaticColliders(lich.X, lich.Z, 0.9f);
            continue;
        }

        float desiredX = 0.0f;
        float desiredZ = 0.0f;
        if (dist > 1e-4f)
        {
            const float nx = toPlayerX / dist;
            const float nz = toPlayerZ / dist;
            if (dist < LichKeepMin)
            {
                desiredX = -nx * LichHoverSpeed;
                desiredZ = -nz * LichHoverSpeed;
            }
            else if (dist > LichKeepMax)
            {
                desiredX = nx * LichHoverSpeed;
                desiredZ = nz * LichHoverSpeed;
            }
            else
            {
                const float side = (i % 2 == 0) ? 1.0f : -1.0f;
                desiredX = -nz * side * LichHoverSpeed * 0.6f;
                desiredZ = nx * side * LichHoverSpeed * 0.6f;
            }
        }

        SteerAroundObstacles(lich.X, lich.Z, 0.9f, desiredX, desiredZ);

        const float blend = SmoothFactor(dt, 2.5f);
        lich.VelX += (desiredX - lich.VelX) * blend;
        lich.VelZ += (desiredZ - lich.VelZ) * blend;
        lich.X += lich.VelX * dt;
        lich.Z += lich.VelZ * dt;

        if (dist > 1e-4f)
            lich.Yaw = std::atan2(toPlayerX, toPlayerZ);

        ClampToWorld(lich.X, lich.Z, WorldRadius - 1.2f);
        ResolveStaticColliders(lich.X, lich.Z, 0.9f);

        if (mSurvivalTime < StartGraceTime || mState != RunState::Playing)
            continue;

        lich.HexCooldown -= dt;
        if (lich.HexCooldown <= 0.0f)
        {
            const int hexSlot = FirstFreeHexSlot();
            if (hexSlot >= 0)
            {
                HexZone& hex = mHexes[(size_t)hexSlot];
                hex = {};
                hex.Active = true;
                hex.X = mPlayer.X + mPlayer.VelX * 0.35f;
                hex.Z = mPlayer.Z + mPlayer.VelZ * 0.35f;
                ClampToWorld(hex.X, hex.Z, WorldRadius - 2.0f);
                lich.HexCooldown = LichHexInterval;
                PushEvent(EventType::LichCast, i, lich.X, lich.Z);
                PushEvent(EventType::HexSpawned, i, hex.X, hex.Z);
            }
            else
            {
                lich.HexCooldown = 0.5f;
            }
        }

        lich.BoltCooldown -= dt;
        if (lich.BoltCooldown <= 0.0f)
        {
            SpawnLichBolt(i);
            lich.BoltCooldown = LichBoltInterval;
        }
    }
}

void SurvivalGame::UpdateHexes(float dt)
{
    mHexSlow = 1.0f;
    mHexBlocksDash = false;

    for (auto& hex : mHexes)
    {
        if (!hex.Active)
            continue;

        hex.Age += dt;
        if (hex.Age >= HexWarnTime + HexActiveTime)
        {
            hex.Active = false;
            PushEvent(EventType::HexExpired, -1, hex.X, hex.Z);
            continue;
        }

        if (hex.Age < HexWarnTime)
            continue;
        if (Length2(mPlayer.X - hex.X, mPlayer.Z - hex.Z) <= HexRadius)
        {
            mHexSlow = HexSlowScale;
            mHexBlocksDash = true;
        }
    }
}

void SurvivalGame::UpdatePickups(float dt)
{
    for (auto& pickup : mPickups)
    {
        if (!pickup.Active)
            continue;

        pickup.Age += dt;
        if (pickup.Age >= PickupLifetime)
        {
            pickup.Active = false;
            PushEvent(EventType::PickupExpired, -1, pickup.X, pickup.Z);
            continue;
        }

        const float dx = mPlayer.X - pickup.X;
        const float dz = mPlayer.Z - pickup.Z;
        const float dist = Length2(dx, dz);
        if (dist <= PickupCollectRadius)
        {
            ++mShards;
            pickup.Active = false;
            PushEvent(EventType::PickupCollected, -1, pickup.X, pickup.Z);
            continue;
        }

        if (dist < PickupMagnetRadius && dist > 1e-4f)
        {
            const float pull = PickupMagnetSpeed *
                (1.0f - dist / PickupMagnetRadius) * dt;
            pickup.X += dx / dist * pull;
            pickup.Z += dz / dist * pull;
        }
    }
}

void SurvivalGame::DropShards(float x, float z, int count)
{
    for (int n = 0; n < count; ++n)
    {
        const int slot = FirstFreePickupSlot();
        if (slot < 0)
            return;

        const float angle = RandomRange(0.0f, TwoPi);
        const float radius = RandomRange(0.5f, 1.6f);
        Pickup& pickup = mPickups[(size_t)slot];
        pickup = {};
        pickup.Active = true;
        pickup.X = x + std::cos(angle) * radius;
        pickup.Z = z + std::sin(angle) * radius;
        ClampToWorld(pickup.X, pickup.Z, WorldRadius - 1.0f);
    }
}

void SurvivalGame::BeginBossIntro()
{
    if (mPhase != GamePhase::Purify && mPhase != GamePhase::Choosing)
        return;

    mPhase = GamePhase::BossIntro;
    mBossIntroTimer = BossIntroTime;
    mBufferedMelee = false;

    // Clear the arena: the Hollow King faces the knight alone.
    for (auto& enemy : mEnemies)
        enemy = {};
    for (auto& zombie : mZombies)
        zombie = {};
    for (auto& warden : mWardens)
        warden = {};
    for (auto& lich : mLiches)
        lich = {};
    for (auto& hex : mHexes)
        hex = {};
    for (auto& fireball : mFireballs)
        fireball = {};
    // Also clear the player's bolts and loose shards so shots fired at the
    // centre during the 1.5 s intro cannot damage the boss for free.
    for (auto& bolt : mBolts)
        bolt = {};
    for (auto& pickup : mPickups)
        pickup = {};
    mActiveEnemyCount = 0;
    mActiveZombieCount = 0;
    mActiveWardenCount = 0;
    mActiveLichCount = 0;

    // A last mercy before the duel (Q2 default): heal 1, capped.
    mHealth = std::min(mMaxHealth, mHealth + 1);

    AddScore(ScoreVictoryBonus);
    PushEvent(EventType::BossIntro, -1, 0.0f, 0.0f);
}

void SurvivalGame::SpawnBoss()
{
    // Bolts fired during the 1.5 s intro would otherwise hit the boss for
    // free the moment it appears.
    for (auto& bolt : mBolts)
        bolt = {};

    Boss& boss = mBoss;
    boss = {};
    boss.Active = true;
    boss.X = 0.0f;
    boss.Z = 0.0f;
    boss.PrevX = 0.0f;
    boss.PrevZ = 0.0f;
    boss.Health = BossMaxHealth;
    boss.MaxHealth = BossMaxHealth;
    boss.Phase = 1;
    boss.AttackTimer = 1.6f;
    boss.Yaw = std::atan2(mPlayer.X - boss.X, mPlayer.Z - boss.Z);

    mPhase = GamePhase::BossFight;
    PushEvent(EventType::BossSpawned, -1, boss.X, boss.Z);
}

void SurvivalGame::SpawnBossFireball(float angle, float speed)
{
    const int slot = FirstFreeFireball();
    if (slot < 0)
        return;

    Fireball& fireball = mFireballs[(size_t)slot];
    fireball = {};
    fireball.Active = true;
    fireball.Owner = -1;
    fireball.OwnerKind = 2;
    fireball.X = mBoss.X + std::sin(angle) * 1.4f;
    fireball.Z = mBoss.Z + std::cos(angle) * 1.4f;
    fireball.PrevX = fireball.X;
    fireball.PrevZ = fireball.Z;
    fireball.VelX = std::sin(angle) * speed;
    fireball.VelZ = std::cos(angle) * speed;
}

void SurvivalGame::ExecuteBossSkill()
{
    Boss& boss = mBoss;

    static const int phase1Skills[] = { 0, 1 };
    static const int phase2Skills[] = { 0, 1, 2, 3 };
    static const int phase3Skills[] = { 0, 1, 2, 3, 4, 5 };
    const int* skills = phase1Skills;
    int skillCount = 2;
    if (boss.Phase == 2)
    {
        skills = phase2Skills;
        skillCount = 4;
    }
    else if (boss.Phase >= 3)
    {
        skills = phase3Skills;
        skillCount = 6;
    }

    const int skill = skills[boss.SkillCursor % skillCount];
    ++boss.SkillCursor;
    const float interval = 2.8f - 0.3f * (float)(boss.Phase - 1);

    switch (skill)
    {
    case 0: // radial barrage
    {
        const int shots = 6 + 2 * (boss.Phase - 1);
        const float offset = RandomRange(0.0f, TwoPi);
        for (int n = 0; n < shots; ++n)
            SpawnBossFireball(offset + TwoPi * (float)n / (float)shots, 8.0f);
        PushEvent(EventType::BossAttack, 0, boss.X, boss.Z);
        boss.AttackTimer = interval;
        break;
    }
    case 1: // aimed triple
    {
        const float aimX = mPlayer.X + mPlayer.VelX * 0.30f - boss.X;
        const float aimZ = mPlayer.Z + mPlayer.VelZ * 0.30f - boss.Z;
        const float aimLen = Length2(aimX, aimZ);
        const float base = aimLen > 1e-4f ? std::atan2(aimX, aimZ)
                                         : std::atan2(mPlayer.X - boss.X,
                                                      mPlayer.Z - boss.Z);
        for (int n = -1; n <= 1; ++n)
            SpawnBossFireball(base + (float)n * 8.0f * Pi / 180.0f, 10.5f);
        PushEvent(EventType::BossAttack, 1, boss.X, boss.Z);
        boss.AttackTimer = interval;
        break;
    }
    case 2: // summon two risen
    {
        for (int n = 0; n < 2; ++n)
        {
            const int slot = FirstFreeZombieSlot();
            if (slot >= 0)
                ActivateZombieNear(slot, boss.X, boss.Z, 4.0f, 7.0f);
        }
        PushEvent(EventType::BossAttack, 2, boss.X, boss.Z);
        boss.AttackTimer = interval;
        break;
    }
    case 3: // curse at the knight
    {
        const int slot = FirstFreeHexSlot();
        if (slot >= 0)
        {
            HexZone& hex = mHexes[(size_t)slot];
            hex = {};
            hex.Active = true;
            hex.X = mPlayer.X + mPlayer.VelX * 0.35f;
            hex.Z = mPlayer.Z + mPlayer.VelZ * 0.35f;
            ClampToWorld(hex.X, hex.Z, WorldRadius - 2.0f);
            PushEvent(EventType::HexSpawned, -1, hex.X, hex.Z);
        }
        PushEvent(EventType::BossAttack, 3, boss.X, boss.Z);
        boss.AttackTimer = interval;
        break;
    }
    case 4: // telegraphed charge
    {
        boss.State = BossState::ChargeWindup;
        boss.StateTimer = 0.0f;
        float dirX = mPlayer.X + mPlayer.VelX * 0.15f - boss.X;
        float dirZ = mPlayer.Z + mPlayer.VelZ * 0.15f - boss.Z;
        const float dirLen = Length2(dirX, dirZ);
        if (dirLen > 1e-4f)
        {
            boss.ChargeDirX = dirX / dirLen;
            boss.ChargeDirZ = dirZ / dirLen;
        }
        else
        {
            boss.ChargeDirX = 0.0f;
            boss.ChargeDirZ = 1.0f;
        }
        boss.Yaw = std::atan2(boss.ChargeDirX, boss.ChargeDirZ);
        PushEvent(EventType::BossAttack, 4, boss.X, boss.Z);
        break;
    }
    default: // nova windup
    {
        boss.State = BossState::NovaWindup;
        boss.StateTimer = 0.0f;
        PushEvent(EventType::BossAttack, 5, boss.X, boss.Z);
        break;
    }
    }
}

void SurvivalGame::UpdateBoss(float dt)
{
    Boss& boss = mBoss;
    if (!boss.Active)
        return;

    boss.HitFlash = std::max(0.0f, boss.HitFlash - dt);
    boss.SpawnTimer += dt;
    if (boss.SpawnTimer < BossRiseTime)
    {
        // Still rising out of the ring; no skills yet.
        ClampToWorld(boss.X, boss.Z, WorldRadius - 2.0f);
        return;
    }

    // Phase thresholds: 100-66%, 66-33%, 33-0%.
    const int nextPhase = boss.Health > (BossMaxHealth * 2) / 3 ? 1
                        : (boss.Health > BossMaxHealth / 3 ? 2 : 3);
    if (nextPhase != boss.Phase)
    {
        boss.Phase = nextPhase;
        PushEvent(EventType::BossPhaseChanged, boss.Phase, boss.X, boss.Z);
    }

    const float toPlayerX = mPlayer.X - boss.X;
    const float toPlayerZ = mPlayer.Z - boss.Z;
    const float dist = Length2(toPlayerX, toPlayerZ);

    if (boss.State == BossState::ChargeWindup)
    {
        boss.StateTimer += dt;
        boss.VelX = 0.0f;
        boss.VelZ = 0.0f;
        boss.Yaw = std::atan2(boss.ChargeDirX, boss.ChargeDirZ);
        if (boss.StateTimer >= BossChargeWindup)
        {
            boss.State = BossState::Charge;
            boss.StateTimer = 0.0f;
        }
        return;
    }

    if (boss.State == BossState::Charge)
    {
        boss.StateTimer += dt;
        const float nextX = boss.X + boss.ChargeDirX * BossChargeSpeed * dt;
        const float nextZ = boss.Z + boss.ChargeDirZ * BossChargeSpeed * dt;
        const bool hitWall = Length2(nextX, nextZ) > WorldRadius - 2.0f ||
                             IsBlockedAt(nextX, nextZ, BossRadius);
        if (!hitWall)
        {
            boss.X = nextX;
            boss.Z = nextZ;
        }

        const float hitDist = Length2(mPlayer.X - boss.X, mPlayer.Z - boss.Z);
        if (hitDist <= BossRadius + PlayerRadius && mState == RunState::Playing)
        {
            if (mInvulnerableTimer <= 0.0f)
            {
                ApplyPlayerHit();
                mPlayer.X += boss.ChargeDirX * 2.0f;
                mPlayer.Z += boss.ChargeDirZ * 2.0f;
                ClampToWorld(mPlayer.X, mPlayer.Z, WorldRadius - PlayerRadius);
                ResolveStaticColliders(mPlayer.X, mPlayer.Z, PlayerRadius);
            }
            boss.State = BossState::Recover;
            boss.StateTimer = 0.0f;
            boss.AttackTimer = 1.2f;
            return;
        }

        if (hitWall || boss.StateTimer >= BossChargeTime)
        {
            if (hitWall)
            {
                // Crashing into props or pylons breaks the charge into a long
                // vulnerable stagger with a melee damage bonus.
                boss.State = BossState::WallStagger;
                boss.StateTimer = 0.0f;
                boss.AttackTimer = 1.2f;
                PushEvent(EventType::BossStaggered, -1, boss.X, boss.Z);
            }
            else
            {
                boss.State = BossState::Recover;
                boss.StateTimer = 0.0f;
                boss.AttackTimer = 1.2f;
            }
        }
        return;
    }

    if (boss.State == BossState::WallStagger)
    {
        boss.StateTimer += dt;
        boss.VelX = 0.0f;
        boss.VelZ = 0.0f;
        if (boss.StateTimer >= BossWallRecoverTime)
            boss.State = BossState::Idle;
        return;
    }

    if (boss.State == BossState::NovaWindup)
    {
        boss.StateTimer += dt;
        boss.VelX = 0.0f;
        boss.VelZ = 0.0f;
        if (boss.StateTimer >= BossNovaWindup)
        {
            if (dist <= BossNovaRadius && mInvulnerableTimer <= 0.0f &&
                mState == RunState::Playing)
            {
                ApplyPlayerHit();
            }
            PushEvent(EventType::BossNova, -1, boss.X, boss.Z);
            boss.State = BossState::Recover;
            boss.StateTimer = 0.0f;
            boss.AttackTimer = 1.2f;
        }
        return;
    }

    if (boss.State == BossState::Recover)
    {
        boss.StateTimer += dt;
        boss.VelX = 0.0f;
        boss.VelZ = 0.0f;
        if (boss.StateTimer >= BossRecoverTime)
            boss.State = BossState::Idle;
        return;
    }

    // Idle: slow stalk toward the knight, then run the skill timer.
    float desiredX = 0.0f;
    float desiredZ = 0.0f;
    if (dist > 1e-4f)
    {
        const float nx = toPlayerX / dist;
        const float nz = toPlayerZ / dist;
        if (dist > 4.0f)
        {
            desiredX = nx * BossSpeed;
            desiredZ = nz * BossSpeed;
        }
        else
        {
            desiredX = -nz * BossSpeed * 0.5f;
            desiredZ = nx * BossSpeed * 0.5f;
        }
    }
    SteerAroundObstacles(boss.X, boss.Z, BossRadius, desiredX, desiredZ);

    const float blend = SmoothFactor(dt, 2.0f);
    boss.VelX += (desiredX - boss.VelX) * blend;
    boss.VelZ += (desiredZ - boss.VelZ) * blend;
    boss.X += boss.VelX * dt;
    boss.Z += boss.VelZ * dt;
    boss.Yaw = std::atan2(toPlayerX, toPlayerZ);

    ClampToWorld(boss.X, boss.Z, WorldRadius - 2.0f);
    ResolveStaticColliders(boss.X, boss.Z, BossRadius);

    boss.AttackTimer -= dt;
    if (boss.AttackTimer <= 0.0f && mState == RunState::Playing)
        ExecuteBossSkill();
}

void SurvivalGame::KillBoss()
{
    Boss& boss = mBoss;
    if (!boss.Active)
        return;

    boss.Active = false;
    boss.Health = 0;
    ++mKillCount;
    AddScore(ScoreBossKill);
    PushEvent(EventType::BossDefeated, -1, boss.X, boss.Z);

    mPhase = GamePhase::Done;
    mState = RunState::Victory;
    PushEvent(EventType::VictoryReached, -1, boss.X, boss.Z);
}

int SurvivalGame::GetUpgradeMaxLevel(UpgradeKind kind)
{
    switch (kind)
    {
    case UpgradeKind::Blade:
    case UpgradeKind::Reach:
    case UpgradeKind::Bolt:
    case UpgradeKind::Dash:
    case UpgradeKind::Vitality:
    case UpgradeKind::Soul:
    case UpgradeKind::Guard:
        return UpgradeMaxStatLevel;
    case UpgradeKind::Riposte:
    case UpgradeKind::VolatileReturn:
    case UpgradeKind::VeilConduit:
        return UpgradeMaxSignetLevel;
    default:
        return 0;
    }
}

int SurvivalGame::CountUpgradeableKinds() const
{
    int count = 0;
    for (int k = 0; k < (int)UpgradeKind::Count; ++k)
    {
        const UpgradeKind kind = (UpgradeKind)k;
        if (mUpgradeLevels[k] < GetUpgradeMaxLevel(kind))
            ++count;
    }
    return count;
}

void SurvivalGame::DealUpgradeOffers(const UpgradeKind* avoidKinds, int avoidCount)
{
    std::vector<int> pool;
    std::vector<int> preferred;
    for (int k = 0; k < (int)UpgradeKind::Count; ++k)
    {
        const UpgradeKind kind = (UpgradeKind)k;
        if (mUpgradeLevels[k] >= GetUpgradeMaxLevel(kind))
            continue;
        pool.push_back(k);
        bool avoid = false;
        for (int a = 0; a < avoidCount; ++a)
        {
            if ((int)avoidKinds[a] == k)
            {
                avoid = true;
                break;
            }
        }
        if (!avoid)
            preferred.push_back(k);
    }

    // Prefer cards not shown before the reroll; if too few remain, fall back
    // to the full pool. Maxed kinds are never offered.
    std::vector<int> source = preferred.size() >= 3 ? preferred : pool;
    int chosen = 0;
    while (chosen < 3 && !source.empty())
    {
        const int pick = (int)RandomRange(
            0.0f, (float)source.size() - 0.001f);
        const int kind = source[(size_t)pick];
        source.erase(source.begin() + pick);

        UpgradeOffer& offer = mUpgradeOffers[(size_t)chosen];
        offer.Valid = true;
        offer.Kind = (UpgradeKind)kind;
        const bool signet = kind >= (int)UpgradeKind::Riposte;
        offer.Cost = signet
            ? SignetCost
            : UpgradeBaseCost + UpgradeCostStep * mUpgradeLevels[(size_t)kind];
        ++chosen;
    }
}

void SurvivalGame::OpenShop()
{
    if (mPhase != GamePhase::Purify)
        return;

    mPhase = GamePhase::Choosing;
    mBufferedMelee = false;
    mShopCoreBought = false;
    mShopRerollCount = 0;
    mShopMendUsed = false;
    mShopChosenSlot = -1;
    for (UpgradeOffer& offer : mUpgradeOffers)
        offer = {};

    DealUpgradeOffers(nullptr, 0);
    PushEvent(EventType::UpgradeOffered, -1);
}

int SurvivalGame::GetUpgradeCost(int slot) const
{
    if (slot < 0 || slot >= 3 || !mUpgradeOffers[(size_t)slot].Valid)
        return 0;

    const UpgradeKind kind = mUpgradeOffers[(size_t)slot].Kind;
    if (kind >= UpgradeKind::Riposte && kind < UpgradeKind::Count)
        return SignetCost;
    return UpgradeBaseCost + UpgradeCostStep * mUpgradeLevels[(int)kind];
}

bool SurvivalGame::TryBuyUpgrade(int slot)
{
    if (mPhase != GamePhase::Choosing)
        return false;
    if (mShopCoreBought)
        return false;
    if (slot < 0 || slot >= 3 || !mUpgradeOffers[(size_t)slot].Valid)
        return false;

    const UpgradeKind kind = mUpgradeOffers[(size_t)slot].Kind;
    if (mUpgradeLevels[(int)kind] >= GetUpgradeMaxLevel(kind))
        return false;
    const int cost = GetUpgradeCost(slot);
    if (mShards < cost)
        return false;

    mShards -= cost;
    ++mUpgradeLevels[(int)kind];

    if (kind == UpgradeKind::Vitality)
    {
        ++mMaxHealth;
        mHealth = std::min(mMaxHealth, mHealth + 1);
    }

    // One core card per shop; the rest of the cards grey out for this pylon.
    mShopCoreBought = true;
    mShopChosenSlot = slot;
    mUpgradeOffers[(size_t)slot].Cost = GetUpgradeCost(slot);
    PushEvent(EventType::UpgradePurchased, -1);
    return true;
}

bool SurvivalGame::CanRerollShop() const
{
    return mPhase == GamePhase::Choosing &&
           !mShopCoreBought &&
           mShards >= GetShopRerollCost() &&
           CountUpgradeableKinds() > 3;
}

bool SurvivalGame::TryRerollShop()
{
    if (!CanRerollShop())
        return false;

    mShards -= GetShopRerollCost();
    ++mShopRerollCount;

    UpgradeKind previous[3] = {};
    int previousCount = 0;
    for (int i = 0; i < 3; ++i)
    {
        if (mUpgradeOffers[(size_t)i].Valid)
            previous[previousCount++] = mUpgradeOffers[(size_t)i].Kind;
    }
    for (UpgradeOffer& offer : mUpgradeOffers)
        offer = {};
    DealUpgradeOffers(previous, previousCount);
    PushEvent(EventType::UpgradeOffered, -1);
    return true;
}

bool SurvivalGame::CanMendInShop() const
{
    return mPhase == GamePhase::Choosing &&
           !mShopMendUsed &&
           mHealth < mMaxHealth &&
           mShards >= ShopMendCost;
}

bool SurvivalGame::TryMendInShop()
{
    if (!CanMendInShop())
        return false;

    mShards -= ShopMendCost;
    ++mHealth;
    mShopMendUsed = true;
    PushEvent(EventType::UpgradePurchased, -1);
    return true;
}

void SurvivalGame::ContinueShopping()
{
    if (mPhase != GamePhase::Choosing)
        return;

    mPhase = GamePhase::Purify;
    mShopCoreBought = false;
    mShopRerollCount = 0;
    mShopMendUsed = false;
    mShopChosenSlot = -1;
    for (UpgradeOffer& offer : mUpgradeOffers)
        offer = {};
    PushEvent(EventType::UpgradeSkipped, -1);
}

const char* SurvivalGame::UpgradeName(UpgradeKind kind)
{
    switch (kind)
    {
    case UpgradeKind::Blade: return "HONED EDGE";
    case UpgradeKind::Reach: return "WIDE ARC";
    case UpgradeKind::Bolt: return "SOUL CURRENT";
    case UpgradeKind::Dash: return "SWIFT VEIL";
    case UpgradeKind::Vitality: return "IRON HEART";
    case UpgradeKind::Soul: return "SOUL HARVEST";
    case UpgradeKind::Guard: return "BULWARK";
    case UpgradeKind::Riposte: return "RIPOSTE SEAL";
    case UpgradeKind::VolatileReturn: return "VOLATILE RETURN";
    case UpgradeKind::VeilConduit: return "VEIL CONDUIT";
    default: return "UNKNOWN";
    }
}

const char* SurvivalGame::UpgradeDescription(UpgradeKind kind)
{
    switch (kind)
    {
    case UpgradeKind::Blade: return "Melee damage +1.";
    case UpgradeKind::Reach: return "Melee range +0.4 m, arc +10 degrees.";
    case UpgradeKind::Bolt: return "Soulfire cooldown -15%.";
    case UpgradeKind::Dash: return "Dash cooldown -20%.";
    case UpgradeKind::Vitality: return "Max vitality +1, heal 1.";
    case UpgradeKind::Soul: return "Soul meter gain +30%.";
    case UpgradeKind::Guard: return "Guard cooldown -25%, perfect window +0.05 s.";
    case UpgradeKind::Riposte: return "Perfect parry arms the next swing: +1 dmg, wider, heavy stagger.";
    case UpgradeKind::VolatileReturn: return "Reflected fireballs detonate for 1 extra damage in 2.6 m.";
    case UpgradeKind::VeilConduit: return "Dashing through fire eats it: +soul, refunds bolt and dash.";
    default: return "";
    }
}

int SurvivalGame::MeleeDamageValue() const
{
    const int level = std::min(mUpgradeLevels[(int)UpgradeKind::Blade],
                               UpgradeMaxStatLevel);
    return 1 + level;
}

float SurvivalGame::MeleeRangeValue() const
{
    const int level = std::min(mUpgradeLevels[(int)UpgradeKind::Reach],
                               UpgradeMaxStatLevel);
    return MeleeRange + 0.4f * (float)level;
}

float SurvivalGame::MeleeArcCosValue() const
{
    // Max level 3 -> 85 degrees, well inside 180 so cos never flips sign.
    const int level = std::min(mUpgradeLevels[(int)UpgradeKind::Reach],
                               UpgradeMaxStatLevel);
    const float degrees = 55.0f + 10.0f * (float)level;
    return std::cos(degrees * Pi / 180.0f);
}

float SurvivalGame::BoltCooldownValue() const
{
    const int level = std::min(mUpgradeLevels[(int)UpgradeKind::Bolt],
                               UpgradeMaxStatLevel);
    return BoltCooldownTime * std::pow(0.85f, (float)level);
}

float SurvivalGame::DashCooldownValue() const
{
    const int level = std::min(mUpgradeLevels[(int)UpgradeKind::Dash],
                               UpgradeMaxStatLevel);
    return DashCooldownTime * std::pow(0.80f, (float)level);
}

float SurvivalGame::BlockCooldownValue() const
{
    const int level = std::min(mUpgradeLevels[(int)UpgradeKind::Guard],
                               UpgradeMaxStatLevel);
    return BlockCooldownTime * std::pow(0.75f, (float)level);
}

float SurvivalGame::PerfectBlockWindowValue() const
{
    const int level = std::min(mUpgradeLevels[(int)UpgradeKind::Guard],
                               UpgradeMaxStatLevel);
    return PerfectBlockWindow + 0.05f * (float)level;
}

void SurvivalGame::SpawnLichBolt(int lichIndex)
{
    const int slot = FirstFreeFireball();
    if (slot < 0)
        return;

    Lich& lich = mLiches[(size_t)lichIndex];
    float dx = mPlayer.X - lich.X;
    float dz = mPlayer.Z - lich.Z;
    float len = Length2(dx, dz);
    if (len < 1e-4f)
    {
        dx = 0.0f;
        dz = 1.0f;
        len = 1.0f;
    }
    dx /= len;
    dz /= len;

    Fireball& fireball = mFireballs[(size_t)slot];
    fireball = {};
    fireball.Active = true;
    fireball.Owner = lichIndex;
    fireball.OwnerKind = 1;
    fireball.X = lich.X + dx * 1.0f;
    fireball.Z = lich.Z + dz * 1.0f;
    fireball.PrevX = fireball.X;
    fireball.PrevZ = fireball.Z;
    fireball.VelX = dx * LichBoltSpeed;
    fireball.VelZ = dz * LichBoltSpeed;

    PushEvent(EventType::LichBoltFired, lichIndex, fireball.X, fireball.Z);
}

void SurvivalGame::SteerAroundObstacles(float x, float z, float radius,
                                        float& dirX, float& dirZ) const
{
    const float len = Length2(dirX, dirZ);
    if (len < 1e-4f)
        return;

    const float nx = dirX / len;
    const float nz = dirZ / len;
    constexpr float lookAhead = 1.6f;
    if (!IsBlockedAt(x + nx * lookAhead, z + nz * lookAhead, radius))
        return;

    // Deflect along the obstacle tangent instead of grinding into it.
    const float angles[4] = { 0.6f, -0.6f, 1.1f, -1.1f };
    for (float angle : angles)
    {
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const float rx = nx * c - nz * s;
        const float rz = nx * s + nz * c;
        if (!IsBlockedAt(x + rx * lookAhead, z + rz * lookAhead, radius))
        {
            dirX = rx * len;
            dirZ = rz * len;
            return;
        }
    }
}

void SurvivalGame::UpdatePlayer(float dt, float inputX, float inputZ,
                                float aimX, float aimZ)
{
    if (mPlayer.DashTime > 0.0f)
    {
        const float step = std::min(dt, mPlayer.DashTime);
        mPlayer.VelX = mPlayer.DashDirX * DashSpeed;
        mPlayer.VelZ = mPlayer.DashDirZ * DashSpeed;
        mPlayer.X += mPlayer.VelX * step;
        mPlayer.Z += mPlayer.VelZ * step;
        mPlayer.DashTime -= step;
        mPlayer.Yaw = std::atan2(mPlayer.DashDirX, mPlayer.DashDirZ);
        if (mPlayer.DashTime <= 0.0f)
        {
            mPlayer.DashTime = 0.0f;
            mPlayer.VelX = 0.0f;
            mPlayer.VelZ = 0.0f;
        }
        ClampToWorld(mPlayer.X, mPlayer.Z, WorldRadius - PlayerRadius);
        ResolveStaticColliders(mPlayer.X, mPlayer.Z, PlayerRadius);
        ClampToWorld(mPlayer.X, mPlayer.Z, WorldRadius - PlayerRadius);
        return;
    }

    float len = Length2(inputX, inputZ);
    if (len > 1.0f)
    {
        inputX /= len;
        inputZ /= len;
        len = 1.0f;
    }

    // Movement stays at full speed during a swing (backpedal kiting keeps
    // 100% speed); guarding scales it as before.
    const float moveSpeed = PlayerSpeed *
        (mPlayer.Blocking ? BlockMoveScale : 1.0f) * mHexSlow;
    mPlayer.VelX = inputX * moveSpeed;
    mPlayer.VelZ = inputZ * moveSpeed;
    mPlayer.X += mPlayer.VelX * dt;
    mPlayer.Z += mPlayer.VelZ * dt;

    const bool swingYawLocked =
        mMeleePhase == MeleePhase::Windup ||
        mMeleePhase == MeleePhase::Active ||
        (mMeleePhase == MeleePhase::Recover &&
         mMeleePhaseTimer < MeleeYawLockRecover);
    if (mPlayer.Blocking)
    {
        // Guard faces the camera aim; movement stays camera-relative.
        if (Length2(aimX, aimZ) > 0.05f)
            mPlayer.Yaw = std::atan2(aimX, aimZ);
    }
    else if (swingYawLocked)
    {
        mPlayer.Yaw = mPlayer.AttackYaw;
    }
    else if (len > 0.05f)
    {
        mPlayer.Yaw = std::atan2(inputX, inputZ);
    }

    ClampToWorld(mPlayer.X, mPlayer.Z, WorldRadius - PlayerRadius);
    ResolveStaticColliders(mPlayer.X, mPlayer.Z, PlayerRadius);
    ClampToWorld(mPlayer.X, mPlayer.Z, WorldRadius - PlayerRadius);
}

void SurvivalGame::UpdateEnemies(float dt)
{
    const Difficulty difficulty = DifficultyAt(mSurvivalTime);

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active)
            continue;

        enemy.HitFlash = std::max(0.0f, enemy.HitFlash - dt);

        if (enemy.Phase == EnemyPhase::Spawning)
        {
            enemy.SpawnTimer += dt;
            if (enemy.SpawnTimer >= 1.5f)
            {
                enemy.SpawnTimer = 1.5f;
                enemy.Phase = EnemyPhase::Reposition;
                enemy.PhaseTimer = 0.0f;
                enemy.AttackCooldown = 2.0f;
            }
        }

        const float count = (float)std::max(1, mActiveEnemyCount);
        const float formationRadius = mActiveEnemyCount <= mTuning.FormationRadiusSplit
            ? mTuning.FormationRadiusNear
            : mTuning.FormationRadiusFar;
        const float playerDist = Length2(enemy.X - mPlayer.X, enemy.Z - mPlayer.Z);
        const float playerSpeed = Length2(mPlayer.VelX, mPlayer.VelZ);

        // Skulls split to the flanks of the knight's travel direction instead
        // of hanging directly in front of it (M5-4).
        float angle = mFormationAngle + TwoPi * (float)i / count;
        if (playerSpeed > mTuning.FlankSpeedThreshold)
        {
            const float moveYaw = std::atan2(mPlayer.VelX, mPlayer.VelZ);
            const float side = (i % 2 == 0) ? 1.0f : -1.0f;
            const float lane = mTuning.FlankLaneNear +
                               mTuning.FlankLaneStep * (float)(i / 2);
            angle = moveYaw + side * lane;
        }
        angle += std::sin(mSurvivalTime * mTuning.FormationSwaySpeed +
                          enemy.SwayPhase) * mTuning.FormationSwayAmount;

        if (playerDist < mTuning.BackoffDistance)
        {
            // Ranged attackers back off when the knight closes inside the band.
            float awayX = enemy.X - mPlayer.X;
            float awayZ = enemy.Z - mPlayer.Z;
            const float awayLen = Length2(awayX, awayZ);
            if (awayLen > 1e-4f)
            {
                awayX /= awayLen;
                awayZ /= awayLen;
            }
            else
            {
                awayX = 0.0f;
                awayZ = 1.0f;
            }
            enemy.TargetX = mPlayer.X + awayX * formationRadius;
            enemy.TargetZ = mPlayer.Z + awayZ * formationRadius;
        }
        else
        {
            enemy.TargetX = mPlayer.X + std::cos(angle) * formationRadius;
            enemy.TargetZ = mPlayer.Z + std::sin(angle) * formationRadius;
        }
        ClampToWorld(enemy.TargetX, enemy.TargetZ, WorldRadius - 1.0f);

        float speedScale = 1.0f;
        if (enemy.Phase == EnemyPhase::Spawning)
            speedScale = 0.0f;
        else if (enemy.Phase == EnemyPhase::Windup)
            speedScale = 0.35f;
        else if (enemy.Phase == EnemyPhase::Recover)
            speedScale = 0.65f;

        if (speedScale > 0.0f)
        {
            const float dx = enemy.TargetX - enemy.X;
            const float dz = enemy.TargetZ - enemy.Z;
            const float dist = Length2(dx, dz);
            float desiredX = 0.0f;
            float desiredZ = 0.0f;

            if (dist > 0.05f)
            {
                float dirX = dx / dist;
                float dirZ = dz / dist;
                SteerAroundObstacles(enemy.X, enemy.Z, 0.9f, dirX, dirZ);
                const float speed = difficulty.EnemySpeed * speedScale *
                                    Clampf(dist / 3.0f, 0.0f, 1.0f);
                desiredX = dirX * speed;
                desiredZ = dirZ * speed;
            }

            const float blend = SmoothFactor(dt, 4.0f);
            enemy.VelX += (desiredX - enemy.VelX) * blend;
            enemy.VelZ += (desiredZ - enemy.VelZ) * blend;
            enemy.X += enemy.VelX * dt;
            enemy.Z += enemy.VelZ * dt;
        }
        else
        {
            enemy.VelX = 0.0f;
            enemy.VelZ = 0.0f;
        }

        if (enemy.Phase == EnemyPhase::Reposition)
            enemy.AttackCooldown -= dt;

        if (enemy.Phase == EnemyPhase::Windup)
        {
            enemy.PhaseTimer += dt;
            enemy.ChargeProgress = Clampf(enemy.PhaseTimer / EffectiveWindupTime(), 0.0f, 1.0f);
        }
        else if (enemy.Phase == EnemyPhase::Recover)
        {
            enemy.PhaseTimer += dt;
            if (enemy.PhaseTimer >= 0.45f)
            {
                enemy.Phase = EnemyPhase::Reposition;
                enemy.PhaseTimer = 0.0f;
                enemy.ChargeProgress = 0.0f;
            }
        }

        const float toPlayerX = mPlayer.X - enemy.X;
        const float toPlayerZ = mPlayer.Z - enemy.Z;
        enemy.Yaw = std::atan2(-toPlayerX, -toPlayerZ);

        ClampToWorld(enemy.X, enemy.Z, WorldRadius - 1.0f);
        ResolveStaticColliders(enemy.X, enemy.Z, 0.9f);
    }
}

void SurvivalGame::UpdateAttacks(float dt)
{
    mAttackStartCooldown = std::max(0.0f, mAttackStartCooldown - dt);
    mGlobalFireCooldown = std::max(0.0f, mGlobalFireCooldown - dt);
    mAttackSilence = std::max(0.0f, mAttackSilence - dt);

    if (mSurvivalTime < StartGraceTime || mState != RunState::Playing)
        return;

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    int windupCount = GetWindupCount();
    // Lich ghost fire lives in the same pool but must not starve skull attacks.
    const int activeFireballs = CountSkullFireballs();

    if (windupCount < difficulty.MaxSimultaneousWindup &&
        mAttackSilence <= 0.0f &&
        mAttackStartCooldown <= 0.0f &&
        activeFireballs + windupCount < difficulty.MaxActiveFireballs)
    {
        int best = -1;
        float bestCooldown = 1e9f;

        for (int i = 0; i < mActiveEnemyCount; ++i)
        {
            const Enemy& enemy = mEnemies[(size_t)i];
            if (!enemy.Active || enemy.Phase != EnemyPhase::Reposition)
                continue;

            const float dist = Length2(enemy.X - mPlayer.X, enemy.Z - mPlayer.Z);
            if (dist < mTuning.AttackBandMin || dist > mTuning.AttackBandMax)
                continue;
            if (enemy.AttackCooldown > 0.0f)
                continue;
            if (!IsAttackAngleValid(i))
                continue;

            if (enemy.AttackCooldown < bestCooldown)
            {
                bestCooldown = enemy.AttackCooldown;
                best = i;
            }
        }

        if (best >= 0 && TryStartAttack(best))
            mAttackStartCooldown = 0.28f;
    }

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active || enemy.Phase != EnemyPhase::Windup)
            continue;

        enemy.ChargeProgress = Clampf(enemy.PhaseTimer / EffectiveWindupTime(), 0.0f, 1.0f);
        if (enemy.ChargeProgress < 1.0f || mGlobalFireCooldown > 0.0f)
            continue;
        if (CountSkullFireballs() >= difficulty.MaxActiveFireballs)
            continue;
        if (FirstFreeFireball() < 0)
            continue;

        FireEnemyProjectile(i);
    }
}

bool SurvivalGame::TryStartAttack(int enemyIndex)
{
    Enemy& enemy = mEnemies[(size_t)enemyIndex];
    if (!enemy.Active || enemy.Phase != EnemyPhase::Reposition)
        return false;

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);

    // Aim at where the player will be after the tier's lead time, then add a
    // small random spread so simply orbiting the arena is no longer a free win.
    float aimX = mPlayer.X + mPlayer.VelX * difficulty.AimLead;
    float aimZ = mPlayer.Z + mPlayer.VelZ * difficulty.AimLead;

    float dx = aimX - enemy.X;
    float dz = aimZ - enemy.Z;
    const float spread =
        RandomRange(-mTuning.AimSpreadDegrees, mTuning.AimSpreadDegrees) *
        Pi / 180.0f;
    const float spreadCos = std::cos(spread);
    const float spreadSin = std::sin(spread);
    const float rotatedX = dx * spreadCos - dz * spreadSin;
    const float rotatedZ = dx * spreadSin + dz * spreadCos;

    enemy.AimX = enemy.X + rotatedX;
    enemy.AimZ = enemy.Z + rotatedZ;
    enemy.Phase = EnemyPhase::Windup;
    enemy.PhaseTimer = 0.0f;
    enemy.ChargeProgress = 0.0f;

    PushEvent(EventType::ChargeStarted, enemyIndex);
    return true;
}

bool SurvivalGame::IsAttackAngleValid(int enemyIndex) const
{
    const Enemy& candidate = mEnemies[(size_t)enemyIndex];
    const float candidateBearing = std::atan2(candidate.Z - mPlayer.Z,
                                               candidate.X - mPlayer.X);

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        if (i == enemyIndex)
            continue;

        const Enemy& other = mEnemies[(size_t)i];
        if (!other.Active || other.Phase != EnemyPhase::Windup)
            continue;

        const float otherBearing = std::atan2(other.Z - mPlayer.Z,
                                               other.X - mPlayer.X);
        const float degrees = std::fabs(WrapAngle(candidateBearing - otherBearing)) *
                              180.0f / Pi;

        if (degrees < mTuning.AttackBearingMinDegrees ||
            degrees > mTuning.AttackBearingMaxDegrees)
        {
            return false;
        }
    }

    return true;
}

void SurvivalGame::FireEnemyProjectile(int enemyIndex)
{
    const int slot = FirstFreeFireball();
    if (slot < 0)
        return;

    Enemy& enemy = mEnemies[(size_t)enemyIndex];
    float dx = enemy.AimX - enemy.X;
    float dz = enemy.AimZ - enemy.Z;
    float dist = Length2(dx, dz);
    if (dist < 1e-4f)
    {
        dx = mPlayer.X - enemy.X;
        dz = mPlayer.Z - enemy.Z;
        dist = Length2(dx, dz);
    }
    if (dist < 1e-4f)
    {
        dx = 0.0f;
        dz = 1.0f;
        dist = 1.0f;
    }

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    Fireball& fireball = mFireballs[(size_t)slot];
    fireball = {};
    fireball.Active = true;
    fireball.X = enemy.X + dx / dist * 0.8f;
    fireball.Z = enemy.Z + dz / dist * 0.8f;
    fireball.PrevX = fireball.X;
    fireball.PrevZ = fireball.Z;
    fireball.VelX = dx / dist * difficulty.FireballSpeed;
    fireball.VelZ = dz / dist * difficulty.FireballSpeed;
    fireball.Owner = enemyIndex;

    enemy.Phase = EnemyPhase::Recover;
    enemy.PhaseTimer = 0.0f;
    enemy.ChargeProgress = 0.0f;

    const float daylight = GetDaylightFactor();
    enemy.AttackCooldown = difficulty.EnemyAttackCooldown * Lerp(1.0f, 1.7f, daylight);
    mGlobalFireCooldown = difficulty.GlobalFireInterval * Lerp(1.0f, 1.6f, daylight);

    PushEvent(EventType::FireballFired, enemyIndex);
}

void SurvivalGame::UpdateFireballs(float dt)
{
    for (auto& fireball : mFireballs)
    {
        if (!fireball.Active)
            continue;

        fireball.PrevX = fireball.X;
        fireball.PrevZ = fireball.Z;
        fireball.X += fireball.VelX * dt;
        fireball.Z += fireball.VelZ * dt;
        fireball.Age += dt;

        if (fireball.Age > FireballLifetime ||
            Length2(fireball.X, fireball.Z) > WorldRadius + 5.0f)
        {
            PushEvent(EventType::FireballBurst, fireball.Owner, fireball.X, fireball.Z);
            fireball.Active = false;
            continue;
        }

        // Props and living pylons intercept enemy fire: graveyard furniture is
        // real cover for both sides.
        bool blocked = false;
        for (const CircleCollider& collider : mStaticColliders)
        {
            const float hitRadius = collider.R + FireballRadius;
            if (PointSegmentDistanceSq(collider.X, collider.Z,
                                       fireball.PrevX, fireball.PrevZ,
                                       fireball.X, fireball.Z) <= hitRadius * hitRadius)
            {
                blocked = true;
                break;
            }
        }

        if (!blocked)
        {
            for (const Pylon& pylon : mPylons)
            {
                if (!pylon.InUse || !pylon.Alive)
                    continue;
                const float hitRadius = PylonRadius + FireballRadius;
                if (PointSegmentDistanceSq(pylon.X, pylon.Z,
                                           fireball.PrevX, fireball.PrevZ,
                                           fireball.X, fireball.Z) <= hitRadius * hitRadius)
                {
                    blocked = true;
                    break;
                }
            }
        }

        if (blocked)
        {
            PushEvent(EventType::FireballBurst, fireball.Owner, fireball.X, fireball.Z);
            fireball.Active = false;
            continue;
        }

        // Reflected balls hunt enemies and can no longer hurt the knight.
        if (fireball.Reflected)
        {
            bool consumed = false;

            for (int i = 0; i < mActiveEnemyCount && !consumed; ++i)
            {
                Enemy& enemy = mEnemies[(size_t)i];
                if (!enemy.Active)
                    continue;
                const float rr = 0.8f + FireballRadius;
                if (PointSegmentDistanceSq(enemy.X, enemy.Z,
                                           fireball.PrevX, fireball.PrevZ,
                                           fireball.X, fireball.Z) > rr * rr)
                    continue;

                enemy.Health -= 1;
                enemy.HitFlash = 0.15f;
                PushEvent(EventType::FireballBurst, -1, fireball.X, fireball.Z);
                if (enemy.Health <= 0)
                    KillSkull(i, enemy.X, enemy.Z);
                if (HasUpgrade(UpgradeKind::VolatileReturn))
                    ApplyVolatileReturnBlast(fireball.X, fireball.Z);
                fireball.Active = false;
                consumed = true;
            }

            for (int i = 0; i < mActiveZombieCount && !consumed; ++i)
            {
                Zombie& zombie = mZombies[(size_t)i];
                if (!zombie.Active)
                    continue;
                const float rr = 0.8f + FireballRadius;
                if (PointSegmentDistanceSq(zombie.X, zombie.Z,
                                           fireball.PrevX, fireball.PrevZ,
                                           fireball.X, fireball.Z) > rr * rr)
                    continue;

                zombie.Health -= 1;
                zombie.HitFlash = 0.15f;
                PushEvent(EventType::FireballBurst, -1, fireball.X, fireball.Z);
                if (zombie.Health <= 0)
                    KillZombie(i, zombie.X, zombie.Z);
                if (HasUpgrade(UpgradeKind::VolatileReturn))
                    ApplyVolatileReturnBlast(fireball.X, fireball.Z);
                fireball.Active = false;
                consumed = true;
            }

            for (int i = 0; i < MaxWardens && !consumed; ++i)
            {
                Warden& warden = mWardens[(size_t)i];
                if (!warden.Active)
                    continue;
                const float rr = 1.0f + FireballRadius;
                if (PointSegmentDistanceSq(warden.X, warden.Z,
                                           fireball.PrevX, fireball.PrevZ,
                                           fireball.X, fireball.Z) > rr * rr)
                    continue;

                warden.Health -= 1;
                warden.HitFlash = 0.15f;
                PushEvent(EventType::FireballBurst, -1, fireball.X, fireball.Z);
                if (warden.Health <= 0)
                    KillWarden(i, warden.X, warden.Z);
                if (HasUpgrade(UpgradeKind::VolatileReturn))
                    ApplyVolatileReturnBlast(fireball.X, fireball.Z);
                fireball.Active = false;
                consumed = true;
            }

            for (int i = 0; i < MaxLiches && !consumed; ++i)
            {
                Lich& lich = mLiches[(size_t)i];
                if (!lich.Active)
                    continue;
                const float rr = 0.9f + FireballRadius;
                if (PointSegmentDistanceSq(lich.X, lich.Z,
                                           fireball.PrevX, fireball.PrevZ,
                                           fireball.X, fireball.Z) > rr * rr)
                    continue;

                lich.Health -= 1;
                lich.HitFlash = 0.15f;
                PushEvent(EventType::FireballBurst, -1, fireball.X, fireball.Z);
                if (lich.Health <= 0)
                    KillLich(i, lich.X, lich.Z);
                if (HasUpgrade(UpgradeKind::VolatileReturn))
                    ApplyVolatileReturnBlast(fireball.X, fireball.Z);
                fireball.Active = false;
                consumed = true;
            }

            if (!consumed && mBoss.Active)
            {
                const float rr = BossRadius + FireballRadius;
                if (PointSegmentDistanceSq(mBoss.X, mBoss.Z,
                                           fireball.PrevX, fireball.PrevZ,
                                           fireball.X, fireball.Z) <= rr * rr)
                {
                    mBoss.Health -= 1;
                    mBoss.HitFlash = 0.15f;
                    PushEvent(EventType::FireballBurst, -1, fireball.X, fireball.Z);
                    if (mBoss.Health <= 0)
                        KillBoss();
                    if (HasUpgrade(UpgradeKind::VolatileReturn))
                        ApplyVolatileReturnBlast(fireball.X, fireball.Z);
                    fireball.Active = false;
                    consumed = true;
                }
            }

            continue;
        }

        const float hitRadius = PlayerRadius + FireballRadius;
        const float distSq = PointSegmentDistanceSq(
            mPlayer.X, mPlayer.Z,
            fireball.PrevX, fireball.PrevZ,
            fireball.X, fireball.Z);

        // Level 1: frontal shield arc at BlockRadius (1.9 m), resolved before
        // the body circle. Covers both holding the guard and the brief
        // post-parry grace window that defuses tightly spaced follow-ups.
        if (mPlayer.Blocking || mParryGraceTimer > 0.0f)
        {
            if (distSq <= BlockRadius * BlockRadius)
            {
                const float dx = fireball.X - mPlayer.X;
                const float dz = fireball.Z - mPlayer.Z;
                const float len = Length2(dx, dz);
                const float facingX = std::sin(mPlayer.Yaw);
                const float facingZ = std::cos(mPlayer.Yaw);
                const bool frontal = len < 1e-4f ||
                    (dx * facingX + dz * facingZ) / len >= BlockArcCos;
                const bool approaching =
                    fireball.VelX * facingX + fireball.VelZ * facingZ < 0.0f;
                if (frontal && approaching)
                {
                    if (mPlayer.Blocking)
                    {
                        float targetX = fireball.X - fireball.VelX;
                        float targetZ = fireball.Z - fireball.VelZ;
                        if (fireball.OwnerKind == 2 && mBoss.Active)
                        {
                            targetX = mBoss.X;
                            targetZ = mBoss.Z;
                        }
                        else if (fireball.OwnerKind == 1 &&
                            fireball.Owner >= 0 && fireball.Owner < MaxLiches &&
                            mLiches[(size_t)fireball.Owner].Active)
                        {
                            targetX = mLiches[(size_t)fireball.Owner].X;
                            targetZ = mLiches[(size_t)fireball.Owner].Z;
                        }
                        else if (fireball.OwnerKind == 0 &&
                                 fireball.Owner >= 0 && fireball.Owner < MaxEnemies &&
                                 mEnemies[(size_t)fireball.Owner].Active)
                        {
                            targetX = mEnemies[(size_t)fireball.Owner].X;
                            targetZ = mEnemies[(size_t)fireball.Owner].Z;
                        }

                        float aimX = targetX - fireball.X;
                        float aimZ = targetZ - fireball.Z;
                        float aimLen = Length2(aimX, aimZ);
                        if (aimLen < 1e-4f)
                        {
                            aimX = -fireball.VelX;
                            aimZ = -fireball.VelZ;
                            aimLen = Length2(aimX, aimZ);
                        }
                        if (aimLen < 1e-4f)
                        {
                            aimX = 0.0f;
                            aimZ = 1.0f;
                            aimLen = 1.0f;
                        }

                        const float speed =
                            Length2(fireball.VelX, fireball.VelZ) * ReflectedSpeedScale;
                        fireball.Reflected = true;
                        fireball.Owner = -1;
                        fireball.OwnerKind = -1;
                        fireball.Age = 0.0f;
                        fireball.VelX = aimX / aimLen * speed;
                        fireball.VelZ = aimZ / aimLen * speed;
                        fireball.X += aimX / aimLen * 0.2f;
                        fireball.Z += aimZ / aimLen * 0.2f;
                        fireball.PrevX = fireball.X;
                        fireball.PrevZ = fireball.Z;

                        const bool perfect =
                            mPlayer.BlockHeldTime <= PerfectBlockWindowValue();
                        if (perfect)
                        {
                            AddSoul(SoulPerPerfectBlock);
                            PushEvent(EventType::PerfectBlock, -1, fireball.X, fireball.Z);
                            TriggerPylonResonanceForPerfectBlock();
                            if (HasUpgrade(UpgradeKind::Riposte))
                                mRiposteTimer = RiposteDuration;
                        }
                        else
                        {
                            mPlayer.BlockCooldown = BlockCooldownValue();
                            PushEvent(EventType::BlockSuccess, -1, fireball.X, fireball.Z);
                        }
                        mParryGraceTimer = perfect ? ParryGracePerfect : ParryGraceNormal;
                        mPlayer.Blocking = false;
                        mPlayer.BlockHeldTime = 0.0f;
                        PushEvent(EventType::FireballReflected, -1, fireball.X, fireball.Z);
                    }
                    else
                    {
                        // Post-parry chain protection: defuse without hurt,
                        // soul gain or cooldown reset.
                        PushEvent(EventType::FireballBurst, fireball.Owner,
                                  fireball.X, fireball.Z);
                        fireball.Active = false;
                    }
                    continue;
                }
            }
        }

        // Level 2: body hit circle for anything the shield did not catch.
        if (distSq <= hitRadius * hitRadius)
        {
            PushEvent(EventType::FireballBurst, fireball.Owner, fireball.X, fireball.Z);
            fireball.Active = false;
            if (mInvulnerableTimer <= 0.0f && mState == RunState::Playing)
            {
                ApplyPlayerHit();
            }
            else if (mPlayer.DashTime > 0.0f &&
                     HasUpgrade(UpgradeKind::VeilConduit) &&
                     !mVeilConduitDashUsed)
            {
                // Veil Conduit: devouring a shot mid-dash feeds soul and
                // refunds both cooldowns (once per dash).
                mVeilConduitDashUsed = true;
                AddSoul(VeilConduitSoulGain);
                mBoltCooldown = std::max(0.0f,
                    mBoltCooldown - VeilConduitBoltRefund);
                mPlayer.DashCooldown = std::max(0.0f,
                    mPlayer.DashCooldown - VeilConduitDashRefund);
            }
        }
    }
}

void SurvivalGame::CancelMelee()
{
    mMeleePhase = MeleePhase::Idle;
    mMeleePhaseTimer = 0.0f;
    mBufferedMelee = false;
    mMeleeRiposteActive = false;
}

bool SurvivalGame::TryMelee(float aimX, float aimZ)
{
    if (mMeleeCooldown > 0.0f)
        return false;

    const float aimLen = Length2(aimX, aimZ);
    mPlayer.AttackYaw = aimLen > 0.05f ? std::atan2(aimX, aimZ) : mPlayer.Yaw;
    mPlayer.Yaw = mPlayer.AttackYaw;
    // Windup and active frames cannot guard; drop any held guard now.
    if (mPlayer.Blocking)
    {
        mPlayer.Blocking = false;
        mPlayer.BlockHeldTime = 0.0f;
    }

    mMeleeCooldown = MeleeCooldownTime;
    mMeleePhase = MeleePhase::Windup;
    mMeleePhaseTimer = 0.0f;
    mMeleeRiposteActive = false;
    mMeleeHitSkulls = 0;
    mMeleeHitZombies = 0;
    mMeleeHitWardens = 0;
    mMeleeHitLiches = 0;
    mMeleeHitPylons = 0;
    mMeleeHitBoss = false;
    mMeleeEmittedHit = false;
    PushEvent(EventType::MeleeSwung);
    return true;
}

void SurvivalGame::UpdateMelee(float dt)
{
    if (mMeleePhase == MeleePhase::Idle)
        return;

    mMeleePhaseTimer += dt;
    if (mMeleePhase == MeleePhase::Windup)
    {
        if (mMeleePhaseTimer < MeleeWindupTime)
            return;
        mMeleePhaseTimer -= MeleeWindupTime;
        mMeleePhase = MeleePhase::Active;
        // Riposte Seal is consumed when this swing enters its active frames.
        if (mRiposteTimer > 0.0f && HasUpgrade(UpgradeKind::Riposte))
        {
            mRiposteTimer = 0.0f;
            mMeleeRiposteActive = true;
        }
    }

    if (mMeleePhase == MeleePhase::Active)
    {
        // Every active step sweeps the fan; the hit masks guarantee a target
        // is struck at most once per swing while latecomers can still be cut.
        PerformMeleeSweep();
        if (mMeleePhaseTimer >= MeleeActiveTime)
        {
            mMeleePhaseTimer -= MeleeActiveTime;
            mMeleePhase = MeleePhase::Recover;
        }
        return;
    }

    if (mMeleePhase == MeleePhase::Recover &&
        mMeleePhaseTimer >= MeleeRecoverTime)
    {
        mMeleePhase = MeleePhase::Idle;
        mMeleePhaseTimer = 0.0f;
    }
}

void SurvivalGame::PerformMeleeSweep()
{
    const bool riposte = mMeleeRiposteActive;
    const float dirX = std::sin(mPlayer.AttackYaw);
    const float dirZ = std::cos(mPlayer.AttackYaw);
    const float meleeRange = MeleeRangeValue() *
        (riposte ? RiposteRangeScale : 1.0f);
    const float meleeArcCos = MeleeArcCosValue();
    const int meleeDamage = MeleeDamageValue() + (riposte ? 1 : 0);
    const float knockback = MeleeKnockback *
        (riposte ? RiposteKnockbackScale : 1.0f);
    bool hitAnything = false;
    float hitX = mPlayer.X + dirX * meleeRange;
    float hitZ = mPlayer.Z + dirZ * meleeRange;

    auto inArc = [&](float x, float z, float radius, float& outDist)
    {
        const float dx = x - mPlayer.X;
        const float dz = z - mPlayer.Z;
        outDist = Length2(dx, dz);
        if (outDist > radius)
            return false;
        if (outDist < 1e-4f)
            return true;
        return (dx * dirX + dz * dirZ) / outDist >= meleeArcCos;
    };

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active || (mMeleeHitSkulls & (1u << i)))
            continue;

        float dist = 0.0f;
        if (!inArc(enemy.X, enemy.Z, meleeRange, dist))
            continue;

        mMeleeHitSkulls |= (1u << i);
        enemy.Health -= meleeDamage;
        enemy.HitFlash = 0.15f;
        enemy.VelX = dirX * knockback;
        enemy.VelZ = dirZ * knockback;
        hitAnything = true;
        hitX = enemy.X;
        hitZ = enemy.Z;

        if (enemy.Health <= 0)
            KillSkull(i, enemy.X, enemy.Z);
    }

    for (int i = 0; i < mActiveZombieCount; ++i)
    {
        Zombie& zombie = mZombies[(size_t)i];
        if (!zombie.Active || (mMeleeHitZombies & (1u << i)))
            continue;

        float dist = 0.0f;
        if (!inArc(zombie.X, zombie.Z, meleeRange + 0.2f, dist))
            continue;

        mMeleeHitZombies |= (1u << i);
        zombie.Health -= meleeDamage;
        zombie.HitFlash = 0.15f;
        zombie.VelX = dirX * knockback;
        zombie.VelZ = dirZ * knockback;
        hitAnything = true;
        hitX = zombie.X;
        hitZ = zombie.Z;

        if (zombie.Health <= 0)
        {
            KillZombie(i, zombie.X, zombie.Z);
        }
        else if (riposte)
        {
            // Riposte Seal staggers even the risen into a full recover.
            zombie.Phase = ZombiePhase::Recover;
            zombie.PhaseTimer = 0.0f;
        }
    }

    for (int i = 0; i < MaxWardens; ++i)
    {
        Warden& warden = mWardens[(size_t)i];
        if (!warden.Active || (mMeleeHitWardens & (1u << i)))
            continue;

        float dist = 0.0f;
        if (!inArc(warden.X, warden.Z, meleeRange + 0.35f, dist))
            continue;

        mMeleeHitWardens |= (1u << i);
        warden.Health -= meleeDamage;
        warden.HitFlash = 0.15f;
        // Heavy elite: the sword only nudges it.
        warden.VelX += dirX * knockback * 0.35f;
        warden.VelZ += dirZ * knockback * 0.35f;
        hitAnything = true;
        hitX = warden.X;
        hitZ = warden.Z;

        if (warden.Health <= 0)
        {
            KillWarden(i, warden.X, warden.Z);
        }
        else if (riposte)
        {
            // Riposte Seal forces living wardens into a recover stagger and
            // shoves them visibly out of their stance.
            warden.Phase = WardenPhase::Recover;
            warden.PhaseTimer = 0.0f;
            warden.X += dirX * 0.6f;
            warden.Z += dirZ * 0.6f;
            ClampToWorld(warden.X, warden.Z, WorldRadius - 1.2f);
            ResolveStaticColliders(warden.X, warden.Z, 0.9f);
        }
    }

    for (int i = 0; i < MaxLiches; ++i)
    {
        Lich& lich = mLiches[(size_t)i];
        if (!lich.Active || (mMeleeHitLiches & (1u << i)))
            continue;

        float dist = 0.0f;
        if (!inArc(lich.X, lich.Z, meleeRange + 0.2f, dist))
            continue;

        mMeleeHitLiches |= (1u << i);
        lich.Health -= meleeDamage;
        lich.HitFlash = 0.15f;
        lich.VelX += dirX * knockback * 0.5f;
        lich.VelZ += dirZ * knockback * 0.5f;
        hitAnything = true;
        hitX = lich.X;
        hitZ = lich.Z;

        if (lich.Health <= 0)
            KillLich(i, lich.X, lich.Z);
    }

    if (mBoss.Active && !mMeleeHitBoss)
    {
        float dist = 0.0f;
        if (inArc(mBoss.X, mBoss.Z, meleeRange + BossRadius, dist))
        {
            mMeleeHitBoss = true;
            int damage = meleeDamage;
            // Wall stagger is a tactical opening: melee breaks +1 extra.
            if (mBoss.State == BossState::WallStagger)
                ++damage;
            mBoss.Health -= damage;
            mBoss.HitFlash = 0.15f;
            hitAnything = true;
            hitX = mBoss.X;
            hitZ = mBoss.Z;

            if (mBoss.Health <= 0)
                KillBoss();
        }
    }

    for (int i = 0; i < mActivePylonCount; ++i)
    {
        Pylon& pylon = mPylons[(size_t)i];
        if (!pylon.InUse || !pylon.Alive || (mMeleeHitPylons & (1u << i)))
            continue;

        float dist = 0.0f;
        if (!inArc(pylon.X, pylon.Z, meleeRange + PylonRadius, dist))
            continue;

        mMeleeHitPylons |= (1u << i);
        const bool resonant = pylon.ResonanceTimer > 0.0f;
        pylon.Health -= meleeDamage + (resonant ? 1 : 0);
        pylon.HitFlash = 0.15f;
        hitAnything = true;
        hitX = pylon.X;
        hitZ = pylon.Z;
        PushEvent(EventType::PylonDamaged, i, pylon.X, pylon.Z);
        if (resonant)
        {
            pylon.ResonanceTimer = 0.0f;
            TriggerPylonResonanceBurst(pylon.X, pylon.Z);
            PushEvent(EventType::PylonResonanceBurst, i, pylon.X, pylon.Z);
        }
    }

    if (hitAnything && !mMeleeEmittedHit)
    {
        mMeleeEmittedHit = true;
        PushEvent(EventType::MeleeHit, -1, hitX, hitZ);
    }
}

void SurvivalGame::TriggerPylonResonanceForPerfectBlock()
{
    // Nearest living pylon inside the resonance radius.
    int best = -1;
    float bestDistSq = PylonResonanceRadius * PylonResonanceRadius;
    for (int i = 0; i < mActivePylonCount; ++i)
    {
        const Pylon& pylon = mPylons[(size_t)i];
        if (!pylon.InUse || !pylon.Alive)
            continue;
        const float dx = pylon.X - mPlayer.X;
        const float dz = pylon.Z - mPlayer.Z;
        const float distSq = dx * dx + dz * dz;
        if (distSq <= bestDistSq)
        {
            bestDistSq = distSq;
            best = i;
        }
    }
    if (best < 0)
        return;

    Pylon& pylon = mPylons[(size_t)best];
    pylon.ResonanceTimer = PylonResonanceDuration;
    // Instant opening cut: never below 1 HP, the final blow is always melee.
    if (pylon.Health > 1)
    {
        pylon.Health -= 1;
        pylon.HitFlash = 0.15f;
    }
    PushEvent(EventType::PylonResonated, best, pylon.X, pylon.Z);
}

void SurvivalGame::TriggerPylonResonanceBurst(float px, float pz)
{
    const float radiusSq = PylonResonanceShockRadius * PylonResonanceShockRadius;

    for (int i = 0; i < mActiveZombieCount; ++i)
    {
        Zombie& zombie = mZombies[(size_t)i];
        if (!zombie.Active)
            continue;
        const float dx = zombie.X - px;
        const float dz = zombie.Z - pz;
        const float distSq = dx * dx + dz * dz;
        if (distSq > radiusSq)
            continue;
        const float len = Length2(dx, dz);
        const float nx = len > 1e-4f ? dx / len : 0.0f;
        const float nz = len > 1e-4f ? dz / len : 1.0f;
        zombie.VelX = nx * PylonResonanceKnockback;
        zombie.VelZ = nz * PylonResonanceKnockback;
        zombie.HitFlash = 0.15f;
        if (zombie.Phase == ZombiePhase::Chase ||
            zombie.Phase == ZombiePhase::Recover)
        {
            zombie.Phase = ZombiePhase::Recover;
            zombie.PhaseTimer = 0.0f;
        }
    }

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active)
            continue;
        const float dx = enemy.X - px;
        const float dz = enemy.Z - pz;
        const float distSq = dx * dx + dz * dz;
        if (distSq > radiusSq)
            continue;
        const float len = Length2(dx, dz);
        const float nx = len > 1e-4f ? dx / len : 0.0f;
        const float nz = len > 1e-4f ? dz / len : 1.0f;
        enemy.VelX = nx * PylonResonanceKnockback;
        enemy.VelZ = nz * PylonResonanceKnockback;
        enemy.HitFlash = 0.15f;
    }

    for (int i = 0; i < MaxWardens; ++i)
    {
        Warden& warden = mWardens[(size_t)i];
        if (!warden.Active || warden.Phase == WardenPhase::Charge)
            continue;
        const float dx = warden.X - px;
        const float dz = warden.Z - pz;
        const float distSq = dx * dx + dz * dz;
        if (distSq > radiusSq)
            continue;
        const float len = Length2(dx, dz);
        const float nx = len > 1e-4f ? dx / len : 0.0f;
        const float nz = len > 1e-4f ? dz / len : 1.0f;
        warden.VelX += nx * PylonResonanceKnockback * 0.5f;
        warden.VelZ += nz * PylonResonanceKnockback * 0.5f;
        warden.HitFlash = 0.15f;
    }
}

void SurvivalGame::ApplyVolatileReturnBlast(float x, float z)
{
    if (!HasUpgrade(UpgradeKind::VolatileReturn))
        return;

    // Cyan soul-fire burst at the impact point (reuses BoltBurst feedback).
    PushEvent(EventType::BoltBurst, -1, x, z);

    const float radiusSq = VolatileReturnRadius * VolatileReturnRadius;
    auto within = [&](float px, float pz)
    {
        const float dx = px - x;
        const float dz = pz - z;
        return dx * dx + dz * dz <= radiusSq;
    };

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active || !within(enemy.X, enemy.Z))
            continue;
        enemy.Health -= 1;
        enemy.HitFlash = 0.15f;
        if (enemy.Health <= 0)
            KillSkull(i, enemy.X, enemy.Z);
    }

    for (int i = 0; i < mActiveZombieCount; ++i)
    {
        Zombie& zombie = mZombies[(size_t)i];
        if (!zombie.Active || !within(zombie.X, zombie.Z))
            continue;
        zombie.Health -= 1;
        zombie.HitFlash = 0.15f;
        if (zombie.Health <= 0)
            KillZombie(i, zombie.X, zombie.Z);
    }

    for (int i = 0; i < MaxWardens; ++i)
    {
        Warden& warden = mWardens[(size_t)i];
        if (!warden.Active || !within(warden.X, warden.Z))
            continue;
        warden.Health -= 1;
        warden.HitFlash = 0.15f;
        if (warden.Health <= 0)
            KillWarden(i, warden.X, warden.Z);
    }

    for (int i = 0; i < MaxLiches; ++i)
    {
        Lich& lich = mLiches[(size_t)i];
        if (!lich.Active || !within(lich.X, lich.Z))
            continue;
        lich.Health -= 1;
        lich.HitFlash = 0.15f;
        if (lich.Health <= 0)
            KillLich(i, lich.X, lich.Z);
    }

    if (mBoss.Active && within(mBoss.X, mBoss.Z))
    {
        mBoss.Health -= 1;
        mBoss.HitFlash = 0.15f;
        if (mBoss.Health <= 0)
            KillBoss();
    }
}

bool SurvivalGame::TryFireBolt(float aimX, float aimZ)
{
    if (mBoltCooldown > 0.0f)
        return false;

    const int slot = FirstFreeBolt();
    if (slot < 0)
        return false;

    float dirX = aimX;
    float dirZ = aimZ;
    float length = Length2(dirX, dirZ);
    if (length < 0.05f)
    {
        dirX = std::sin(mPlayer.Yaw);
        dirZ = std::cos(mPlayer.Yaw);
        length = 1.0f;
    }
    dirX /= length;
    dirZ /= length;

    Bolt& bolt = mBolts[(size_t)slot];
    bolt = {};
    bolt.Active = true;
    bolt.X = mPlayer.X + dirX * 0.7f;
    bolt.Z = mPlayer.Z + dirZ * 0.7f;
    bolt.PrevX = bolt.X;
    bolt.PrevZ = bolt.Z;
    bolt.VelX = dirX * BoltSpeed;
    bolt.VelZ = dirZ * BoltSpeed;

    mBoltCooldown = BoltCooldownValue();
    PushEvent(EventType::BoltFired, -1, bolt.X, bolt.Z);
    return true;
}

void SurvivalGame::AddSoul(float amount)
{
    // Soul Harvest upgrades scale every source of meter gain.
    const float gain = amount * std::pow(
        1.3f, (float)mUpgradeLevels[(int)UpgradeKind::Soul]);
    mPlayer.SoulMeter = Clampf(mPlayer.SoulMeter + gain, 0.0f, SoulMax);
}

bool SurvivalGame::TryUltimate()
{
    if (mState != RunState::Playing || mPlayer.SoulMeter < SoulMax)
        return false;

    mPlayer.SoulMeter = 0.0f;
    mInvulnerableTimer = std::max(mInvulnerableTimer, UltimateInvulnTime);
    CancelMelee();
    PushEvent(EventType::UltimateCast, -1, mPlayer.X, mPlayer.Z);

    bool hitAnything = false;

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active)
            continue;
        const float dx = enemy.X - mPlayer.X;
        const float dz = enemy.Z - mPlayer.Z;
        const float dist = Length2(dx, dz);
        if (dist > UltimateRadius)
            continue;

        enemy.Health -= UltimateDamage;
        enemy.HitFlash = 0.25f;
        if (dist > 1e-4f)
        {
            enemy.VelX += dx / dist * 6.0f;
            enemy.VelZ += dz / dist * 6.0f;
        }
        hitAnything = true;
        if (enemy.Health <= 0)
            KillSkull(i, enemy.X, enemy.Z);
    }

    for (int i = 0; i < mActiveZombieCount; ++i)
    {
        Zombie& zombie = mZombies[(size_t)i];
        if (!zombie.Active)
            continue;
        const float dx = zombie.X - mPlayer.X;
        const float dz = zombie.Z - mPlayer.Z;
        const float dist = Length2(dx, dz);
        if (dist > UltimateRadius)
            continue;

        zombie.Health -= UltimateDamage;
        zombie.HitFlash = 0.25f;
        hitAnything = true;
        if (zombie.Health <= 0)
            KillZombie(i, zombie.X, zombie.Z);
    }

    for (int i = 0; i < MaxWardens; ++i)
    {
        Warden& warden = mWardens[(size_t)i];
        if (!warden.Active)
            continue;
        const float dx = warden.X - mPlayer.X;
        const float dz = warden.Z - mPlayer.Z;
        const float dist = Length2(dx, dz);
        if (dist > UltimateRadius)
            continue;

        warden.Health -= UltimateDamage;
        warden.HitFlash = 0.25f;
        if (dist > 1e-4f)
        {
            warden.VelX += dx / dist * 4.0f;
            warden.VelZ += dz / dist * 4.0f;
        }
        hitAnything = true;
        if (warden.Health <= 0)
            KillWarden(i, warden.X, warden.Z);
    }

    for (int i = 0; i < MaxLiches; ++i)
    {
        Lich& lich = mLiches[(size_t)i];
        if (!lich.Active)
            continue;
        const float dx = lich.X - mPlayer.X;
        const float dz = lich.Z - mPlayer.Z;
        if (Length2(dx, dz) > UltimateRadius)
            continue;

        lich.Health -= UltimateDamage;
        lich.HitFlash = 0.25f;
        hitAnything = true;
        if (lich.Health <= 0)
            KillLich(i, lich.X, lich.Z);
    }

    if (mBoss.Active &&
        Length2(mBoss.X - mPlayer.X, mBoss.Z - mPlayer.Z) <= UltimateRadius)
    {
        mBoss.Health -= UltimateDamage;
        mBoss.HitFlash = 0.25f;
        hitAnything = true;
        if (mBoss.Health <= 0)
            KillBoss();
    }

    // The nova snuffs out hostile fire inside its radius.
    for (auto& fireball : mFireballs)
    {
        if (!fireball.Active || fireball.Reflected)
            continue;
        if (Length2(fireball.X - mPlayer.X, fireball.Z - mPlayer.Z) > UltimateRadius)
            continue;
        PushEvent(EventType::FireballBurst, fireball.Owner, fireball.X, fireball.Z);
        fireball.Active = false;
    }

    if (hitAnything)
        PushEvent(EventType::UltimateHit, -1, mPlayer.X, mPlayer.Z);

    return true;
}

void SurvivalGame::UpdateBolts(float dt)
{
    auto segmentHitsCircle = [](const Bolt& bolt, float x, float z, float radius) -> bool
    {
        const float rr = radius + BoltRadius;
        return PointSegmentDistanceSq(x, z,
                                      bolt.PrevX, bolt.PrevZ,
                                      bolt.X, bolt.Z) <= rr * rr;
    };

    for (auto& bolt : mBolts)
    {
        if (!bolt.Active)
            continue;

        bolt.PrevX = bolt.X;
        bolt.PrevZ = bolt.Z;
        bolt.X += bolt.VelX * dt;
        bolt.Z += bolt.VelZ * dt;
        bolt.Age += dt;

        if (bolt.Age > BoltLifetime ||
            Length2(bolt.X, bolt.Z) > WorldRadius + 2.0f)
        {
            PushEvent(EventType::BoltBurst, -1, bolt.X, bolt.Z);
            bolt.Active = false;
            continue;
        }

        bool consumed = false;

        for (int i = 0; i < mActiveEnemyCount && !consumed; ++i)
        {
            Enemy& enemy = mEnemies[(size_t)i];
            if (!enemy.Active || !segmentHitsCircle(bolt, enemy.X, enemy.Z, 0.8f))
                continue;

            enemy.Health -= 1;
            enemy.HitFlash = 0.15f;
            if (enemy.Health <= 0)
                KillSkull(i, enemy.X, enemy.Z);

            PushEvent(EventType::BoltBurst, i, bolt.X, bolt.Z);
            bolt.Active = false;
            consumed = true;
        }

        for (int i = 0; i < mActiveZombieCount && !consumed; ++i)
        {
            Zombie& zombie = mZombies[(size_t)i];
            if (!zombie.Active || !segmentHitsCircle(bolt, zombie.X, zombie.Z, 0.8f))
                continue;

            zombie.Health -= 1;
            zombie.HitFlash = 0.15f;
            if (zombie.Health <= 0)
                KillZombie(i, zombie.X, zombie.Z);

            PushEvent(EventType::BoltBurst, i, bolt.X, bolt.Z);
            bolt.Active = false;
            consumed = true;
        }

        for (int i = 0; i < MaxWardens && !consumed; ++i)
        {
            Warden& warden = mWardens[(size_t)i];
            if (!warden.Active || !segmentHitsCircle(bolt, warden.X, warden.Z, 1.0f))
                continue;

            warden.Health -= 1;
            warden.HitFlash = 0.15f;
            if (warden.Health <= 0)
                KillWarden(i, warden.X, warden.Z);

            PushEvent(EventType::BoltBurst, i, bolt.X, bolt.Z);
            bolt.Active = false;
            consumed = true;
        }

        for (int i = 0; i < MaxLiches && !consumed; ++i)
        {
            Lich& lich = mLiches[(size_t)i];
            if (!lich.Active || !segmentHitsCircle(bolt, lich.X, lich.Z, 0.9f))
                continue;

            lich.Health -= 1;
            lich.HitFlash = 0.15f;
            if (lich.Health <= 0)
                KillLich(i, lich.X, lich.Z);

            PushEvent(EventType::BoltBurst, i, bolt.X, bolt.Z);
            bolt.Active = false;
            consumed = true;
        }

        if (!consumed && mBoss.Active &&
            segmentHitsCircle(bolt, mBoss.X, mBoss.Z, BossRadius))
        {
            mBoss.Health -= 1;
            mBoss.HitFlash = 0.15f;
            PushEvent(EventType::BoltBurst, -1, bolt.X, bolt.Z);
            if (mBoss.Health <= 0)
                KillBoss();
            bolt.Active = false;
            consumed = true;
        }

        if (consumed)
            continue;

        // Ranged soul-fire cannot harm pylons: it only shatters on them.
        for (int i = 0; i < mActivePylonCount; ++i)
        {
            const Pylon& pylon = mPylons[(size_t)i];
            if (!pylon.InUse || !pylon.Alive)
                continue;
            if (segmentHitsCircle(bolt, pylon.X, pylon.Z, PylonRadius))
            {
                PushEvent(EventType::BoltBurst, i, bolt.X, bolt.Z);
                bolt.Active = false;
                consumed = true;
                break;
            }
        }

        if (consumed)
            continue;

        for (const CircleCollider& collider : mStaticColliders)
        {
            if (segmentHitsCircle(bolt, collider.X, collider.Z, collider.R))
            {
                PushEvent(EventType::BoltBurst, -1, bolt.X, bolt.Z);
                bolt.Active = false;
                consumed = true;
                break;
            }
        }
    }
}

int SurvivalGame::AcquireSkullSlotForGuard()
{
    const int freeSlot = FirstFreeEnemySlot();
    if (freeSlot >= 0)
        return freeSlot;

    // Pools are full: conscript the farthest ambient skull (outside 22 m and
    // not mid-windup) so late-game pylon guards never silently fail to spawn.
    int best = -1;
    float bestDist = 22.0f;
    for (int i = 0; i < MaxEnemies; ++i)
    {
        const Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active || enemy.Phase == EnemyPhase::Windup)
            continue;
        const float dist = Length2(enemy.X - mPlayer.X, enemy.Z - mPlayer.Z);
        if (dist > bestDist)
        {
            bestDist = dist;
            best = i;
        }
    }
    if (best >= 0)
        NotifyGuardRemoved(mEnemies[(size_t)best].GuardPylonIndex);
    return best;
}

int SurvivalGame::AcquireZombieSlotForGuard()
{
    const int freeSlot = FirstFreeZombieSlot();
    if (freeSlot >= 0)
        return freeSlot;

    int best = -1;
    float bestDist = 22.0f;
    for (int i = 0; i < MaxZombies; ++i)
    {
        const Zombie& zombie = mZombies[(size_t)i];
        if (!zombie.Active)
            continue;
        const float dist = Length2(zombie.X - mPlayer.X, zombie.Z - mPlayer.Z);
        if (dist > bestDist)
        {
            bestDist = dist;
            best = i;
        }
    }
    if (best >= 0)
        NotifyGuardRemoved(mZombies[(size_t)best].GuardPylonIndex);
    return best;
}

void SurvivalGame::NotifyGuardRemoved(int pylonIndex)
{
    if (pylonIndex < 0 || pylonIndex >= MaxPylons)
        return;
    Pylon& pylon = mPylons[(size_t)pylonIndex];
    if (pylon.GuardAlive > 0)
        --pylon.GuardAlive;
}

void SurvivalGame::NotifyGuardKilled(int pylonIndex, float x, float z)
{
    if (pylonIndex < 0 || pylonIndex >= MaxPylons)
        return;
    Pylon& pylon = mPylons[(size_t)pylonIndex];
    if (pylon.GuardAlive > 0)
        --pylon.GuardAlive;
    ++pylon.GuardKilled;
    if (!pylon.GuardCleared && pylon.GuardSpawned > 0 &&
        pylon.GuardAlive == 0 && pylon.GuardKilled >= pylon.GuardSpawned)
    {
        // Clear bonus: extra shards and score at the last guard's position.
        pylon.GuardCleared = true;
        DropShards(x, z, GuardClearShards);
        AddScore(ScoreGuardWaveCleared);
        PushEvent(EventType::GuardWaveCleared, pylonIndex, x, z);
    }
}

void SurvivalGame::UpdatePylons(float dt)
{
    for (int i = 0; i < mActivePylonCount; ++i)
    {
        Pylon& pylon = mPylons[(size_t)i];
        if (!pylon.InUse)
            continue;

        pylon.HitFlash = std::max(0.0f, pylon.HitFlash - dt);
        if (pylon.ResonanceTimer > 0.0f)
            pylon.ResonanceTimer = std::max(0.0f, pylon.ResonanceTimer - dt);

        if (!pylon.Alive)
            continue;

        if (pylon.Health <= 0)
        {
            pylon.Alive = false;
            pylon.Health = 0;
            pylon.ResonanceTimer = 0.0f;
            ++mDestroyedPylonCount;
            AddScore(ScorePylonDestroyed);
            AddSoul(SoulPerPylon);
            PushEvent(EventType::PylonDestroyed, i, pylon.X, pylon.Z);

            if (mActivePylonCount > 0 && mDestroyedPylonCount >= mActivePylonCount)
            {
                // The ring breaks: the Hollow King rises instead of instant victory.
                BeginBossIntro();
                return;
            }

            // Every non-final pylon opens the three-choice upgrade shop and
            // freezes the simulation until the player continues.
            OpenShop();
            return;
        }

        if (pylon.GuardTriggered)
            continue;

        const float dx = mPlayer.X - pylon.X;
        const float dz = mPlayer.Z - pylon.Z;
        if (Length2(dx, dz) > PylonGuardRadius)
            continue;

        pylon.GuardTriggered = true;
        const int pylonIndex = i;

        auto spawnGuardSkull = [&](float minRadius, float maxRadius,
                                   bool quickVolley) -> bool
        {
            const int slot = AcquireSkullSlotForGuard();
            if (slot < 0)
                return false;
            ActivateEnemyNear(slot, pylon.X, pylon.Z, minRadius, maxRadius);
            Enemy& enemy = mEnemies[(size_t)slot];
            if (!enemy.Active)
                return false;
            if (quickVolley)
            {
                // BoneVolley skulls deploy ready to fire a fast opening volley.
                enemy.Phase = EnemyPhase::Reposition;
                enemy.SpawnTimer = 1.5f;
                enemy.PhaseTimer = 0.0f;
                enemy.AttackCooldown = 0.6f;
            }
            enemy.GuardPylonIndex = (int8_t)pylonIndex;
            ++pylon.GuardSpawned;
            ++pylon.GuardAlive;
            return true;
        };

        auto spawnGuardZombie = [&](float minRadius, float maxRadius) -> bool
        {
            const int slot = AcquireZombieSlotForGuard();
            if (slot < 0)
                return false;
            ActivateZombieNear(slot, pylon.X, pylon.Z, minRadius, maxRadius);
            Zombie& zombie = mZombies[(size_t)slot];
            if (!zombie.Active)
                return false;
            zombie.GuardPylonIndex = (int8_t)pylonIndex;
            ++pylon.GuardSpawned;
            ++pylon.GuardAlive;
            return true;
        };

        auto placeGuardHex = [&](float hx, float hz)
        {
            const int hexSlot = FirstFreeHexSlot();
            if (hexSlot < 0)
                return;
            HexZone& hex = mHexes[(size_t)hexSlot];
            hex = {};
            hex.Active = true;
            hex.X = hx;
            hex.Z = hz;
            ClampToWorld(hex.X, hex.Z, WorldRadius - 2.0f);
            PushEvent(EventType::HexSpawned, -1, hex.X, hex.Z);
        };

        switch (pylon.Archetype)
        {
        case PylonArchetype::BoneVolley:
            // Two fast-firing skulls at 7-10 m; standard/nightmare adds a risen.
            spawnGuardSkull(7.0f, 10.0f, true);
            spawnGuardSkull(7.0f, 10.0f, true);
            if (mPreset != DifficultyPreset::Relaxed)
                spawnGuardZombie(6.0f, 9.0f);
            break;

        case PylonArchetype::RisenPack:
        {
            const int zombieCount =
                (mPreset == DifficultyPreset::Relaxed) ? 2 : 3;
            for (int z = 0; z < zombieCount; ++z)
                spawnGuardZombie(5.5f, 8.5f);
            break;
        }

        case PylonArchetype::HexWard:
            // Cursed ground at the knight's predicted feet and under the pylon
            // (reuses the hex pool) plus one risen and one skull.
            placeGuardHex(mPlayer.X + mPlayer.VelX * 0.35f,
                          mPlayer.Z + mPlayer.VelZ * 0.35f);
            placeGuardHex(pylon.X, pylon.Z);
            spawnGuardZombie(6.0f, 9.0f);
            spawnGuardSkull(6.0f, 9.0f, false);
            break;
        }

        PushEvent(EventType::GuardTriggered, i, pylon.X, pylon.Z);
    }
}

void SurvivalGame::KillSkull(int index, float x, float z)
{
    if (index < 0 || index >= MaxEnemies)
        return;

    const int guardPylon = mEnemies[(size_t)index].GuardPylonIndex;
    mEnemies[(size_t)index] = {};
    ++mKillCount;
    AddScore(ScoreSkullKill);
    AddSoul(SoulPerSkullKill);
    DropShards(x, z, ShardsPerSkull);
    PushEvent(EventType::EnemyKilled, index, x, z);
    if (guardPylon >= 0)
        NotifyGuardKilled(guardPylon, x, z);

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    mReinforceTimer = std::max(mReinforceTimer, difficulty.ReinforceDelay);
}

void SurvivalGame::KillZombie(int index, float x, float z)
{
    if (index < 0 || index >= MaxZombies)
        return;

    Zombie& zombie = mZombies[(size_t)index];
    const int guardPylon = zombie.GuardPylonIndex;
    zombie.Active = false;
    zombie.Health = 0;
    ++mKillCount;
    AddScore(ScoreZombieKill);
    AddSoul(SoulPerZombieKill);
    DropShards(x, z, ShardsPerZombie);
    PushEvent(EventType::ZombieKilled, index, x, z);
    if (guardPylon >= 0)
        NotifyGuardKilled(guardPylon, x, z);

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    mReinforceTimer = std::max(mReinforceTimer, difficulty.ReinforceDelay);
}

void SurvivalGame::KillWarden(int index, float x, float z)
{
    if (index < 0 || index >= MaxWardens)
        return;

    Warden& warden = mWardens[(size_t)index];
    const int guardPylon = warden.GuardPylonIndex;
    warden.Active = false;
    warden.Health = 0;
    ++mKillCount;
    AddScore(ScoreWardenKill);
    AddSoul(SoulPerWardenKill);
    DropShards(x, z, ShardsPerWarden);
    PushEvent(EventType::WardenKilled, index, x, z);
    if (guardPylon >= 0)
        NotifyGuardKilled(guardPylon, x, z);

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    mEliteReinforceTimer = std::max(mEliteReinforceTimer, difficulty.ReinforceDelay);
}

void SurvivalGame::KillLich(int index, float x, float z)
{
    if (index < 0 || index >= MaxLiches)
        return;

    Lich& lich = mLiches[(size_t)index];
    const int guardPylon = lich.GuardPylonIndex;
    lich.Active = false;
    lich.Health = 0;
    ++mKillCount;
    AddScore(ScoreLichKill);
    AddSoul(SoulPerLichKill);
    DropShards(x, z, ShardsPerLich);
    PushEvent(EventType::LichKilled, index, x, z);
    if (guardPylon >= 0)
        NotifyGuardKilled(guardPylon, x, z);

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    mEliteReinforceTimer = std::max(mEliteReinforceTimer, difficulty.ReinforceDelay);
}

void SurvivalGame::AddScore(int amount)
{
    mBonusScore += (float)amount;
    mScore = std::floor(mSurvivalTime * 10.0f) + mBonusScore;
}

void SurvivalGame::ApplyPlayerHit()
{
    mHealth = std::max(0, mHealth - 1);
    mInvulnerableTimer = InvulnerableTime;
    mHitFlash = 0.35f;
    mAttackSilence = 1.2f;
    mBufferedMelee = false;

    PushEvent(EventType::PlayerHit);
    CancelPendingAttacks();

    if (mHealth <= 0)
    {
        mState = RunState::GameOver;
        PushEvent(EventType::PlayerDied);
    }
}

void SurvivalGame::CancelPendingAttacks()
{
    bool cancelled = false;
    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active || enemy.Phase != EnemyPhase::Windup)
            continue;

        enemy.Phase = EnemyPhase::Reposition;
        enemy.PhaseTimer = 0.0f;
        enemy.ChargeProgress = 0.0f;
        enemy.AttackCooldown = std::max(enemy.AttackCooldown, 0.8f);
        cancelled = true;
    }

    if (cancelled)
        PushEvent(EventType::ChargeCancelled);
}

void SurvivalGame::ResolveBodySeparation()
{
    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& a = mEnemies[(size_t)i];
        if (!a.Active)
            continue;

        for (int j = i + 1; j < mActiveEnemyCount; ++j)
        {
            Enemy& b = mEnemies[(size_t)j];
            if (!b.Active)
                continue;

            float dx = b.X - a.X;
            float dz = b.Z - a.Z;
            float dist = Length2(dx, dz);
            constexpr float minDist = 2.6f;
            if (dist >= minDist)
                continue;

            if (dist < 1e-4f)
            {
                dx = 1.0f;
                dz = 0.0f;
                dist = 1.0f;
            }

            const float push = (minDist - dist) * 0.5f;
            a.X -= dx / dist * push;
            a.Z -= dz / dist * push;
            b.X += dx / dist * push;
            b.Z += dz / dist * push;
        }

        const float dx = mPlayer.X - a.X;
        const float dz = mPlayer.Z - a.Z;
        const float dist = Length2(dx, dz);
        constexpr float minDist = PlayerRadius + 0.9f;
        if (dist < minDist && dist > 1e-4f)
        {
            mPlayer.X += dx / dist * (minDist - dist);
            mPlayer.Z += dz / dist * (minDist - dist);
        }

        ClampToWorld(a.X, a.Z, WorldRadius - 1.0f);
        ResolveStaticColliders(a.X, a.Z, 0.9f);
    }

    // The risen push each other and the skulls around, but never the player:
    // their contact handshake needs to reach ZombieContactRadius.
    for (int i = 0; i < mActiveZombieCount; ++i)
    {
        Zombie& a = mZombies[(size_t)i];
        if (!a.Active)
            continue;

        for (int j = i + 1; j < mActiveZombieCount; ++j)
        {
            Zombie& b = mZombies[(size_t)j];
            if (!b.Active)
                continue;

            float dx = b.X - a.X;
            float dz = b.Z - a.Z;
            float dist = Length2(dx, dz);
            constexpr float minDist = 2.2f;
            if (dist >= minDist || dist < 1e-4f)
                continue;

            const float push = (minDist - dist) * 0.5f;
            a.X -= dx / dist * push;
            a.Z -= dz / dist * push;
            b.X += dx / dist * push;
            b.Z += dz / dist * push;
        }

        for (int j = 0; j < mActiveEnemyCount; ++j)
        {
            const Enemy& enemy = mEnemies[(size_t)j];
            if (!enemy.Active)
                continue;

            float dx = enemy.X - a.X;
            float dz = enemy.Z - a.Z;
            float dist = Length2(dx, dz);
            constexpr float minDist = 2.4f;
            if (dist >= minDist || dist < 1e-4f)
                continue;

            // Only the zombie yields; skulls keep their formation untouched.
            const float push = minDist - dist;
            a.X -= dx / dist * push;
            a.Z -= dz / dist * push;
        }

        ClampToWorld(a.X, a.Z, WorldRadius - 0.8f);
        ResolveStaticColliders(a.X, a.Z, 0.8f);
    }

    // Wardens shoulder each other aside and shove the knight out of their
    // bodies; a charging warden never pushes, it only hits (M5-2 ruled).
    for (int i = 0; i < MaxWardens; ++i)
    {
        Warden& a = mWardens[(size_t)i];
        if (!a.Active)
            continue;

        for (int j = i + 1; j < MaxWardens; ++j)
        {
            Warden& b = mWardens[(size_t)j];
            if (!b.Active)
                continue;

            float dx = b.X - a.X;
            float dz = b.Z - a.Z;
            float dist = Length2(dx, dz);
            constexpr float minDist = 2.8f;
            if (dist >= minDist)
                continue;
            if (dist < 1e-4f)
            {
                dx = 1.0f;
                dz = 0.0f;
                dist = 1.0f;
            }

            const float push = (minDist - dist) * 0.5f;
            a.X -= dx / dist * push;
            a.Z -= dz / dist * push;
            b.X += dx / dist * push;
            b.Z += dz / dist * push;
        }

        if (a.Phase != WardenPhase::Charge)
        {
            const float dx = mPlayer.X - a.X;
            const float dz = mPlayer.Z - a.Z;
            const float dist = Length2(dx, dz);
            constexpr float minDist = 1.35f;
            if (dist < minDist && dist > 1e-4f)
            {
                mPlayer.X += dx / dist * (minDist - dist);
                mPlayer.Z += dz / dist * (minDist - dist);
            }
        }

        ClampToWorld(a.X, a.Z, WorldRadius - 1.2f);
        ResolveStaticColliders(a.X, a.Z, 0.9f);
    }

    for (int i = 0; i < MaxLiches; ++i)
    {
        Lich& a = mLiches[(size_t)i];
        if (!a.Active)
            continue;

        for (int j = i + 1; j < MaxLiches; ++j)
        {
            Lich& b = mLiches[(size_t)j];
            if (!b.Active)
                continue;

            float dx = b.X - a.X;
            float dz = b.Z - a.Z;
            float dist = Length2(dx, dz);
            constexpr float minDist = 3.0f;
            if (dist >= minDist || dist < 1e-4f)
                continue;

            const float push = (minDist - dist) * 0.5f;
            a.X -= dx / dist * push;
            a.Z -= dz / dist * push;
            b.X += dx / dist * push;
            b.Z += dz / dist * push;
        }
    }

    // The Hollow King is a solid body except while charging (the charge is a
    // damage-only pass, like the warden).
    if (mBoss.Active && mBoss.State != BossState::Charge)
    {
        const float dx = mPlayer.X - mBoss.X;
        const float dz = mPlayer.Z - mBoss.Z;
        const float dist = Length2(dx, dz);
        const float minDist = BossRadius + PlayerRadius;
        if (dist < minDist && dist > 1e-4f)
        {
            mPlayer.X += dx / dist * (minDist - dist);
            mPlayer.Z += dz / dist * (minDist - dist);
        }
    }

    ClampToWorld(mPlayer.X, mPlayer.Z, WorldRadius - PlayerRadius);
    ResolveStaticColliders(mPlayer.X, mPlayer.Z, PlayerRadius);
    ClampToWorld(mPlayer.X, mPlayer.Z, WorldRadius - PlayerRadius);
}

void SurvivalGame::ResolveStaticColliders(float& x, float& z, float radius) const
{
    auto pushOut = [&](float centerX, float centerZ, float colliderRadius)
    {
        const float minDist = colliderRadius + radius;
        float dx = x - centerX;
        float dz = z - centerZ;
        const float distSq = dx * dx + dz * dz;
        if (distSq >= minDist * minDist)
            return;

        float dist = std::sqrt(distSq);
        if (dist < 1e-4f)
        {
            dx = 1.0f;
            dz = 0.0f;
            dist = 1.0f;
        }

        x = centerX + dx / dist * minDist;
        z = centerZ + dz / dist * minDist;
    };

    // Two passes resolve the common case of standing in two overlapping prop
    // circles at once (a headstone beside a fence, a pylon beside a tree).
    for (int pass = 0; pass < 2; ++pass)
    {
        for (const CircleCollider& collider : mStaticColliders)
            pushOut(collider.X, collider.Z, collider.R);

        for (const Pylon& pylon : mPylons)
        {
            if (pylon.InUse && pylon.Alive)
                pushOut(pylon.X, pylon.Z, PylonRadius);
        }
    }
}

bool SurvivalGame::IsBlockedAt(float x, float z, float radius) const
{
    if (Length2(x, z) > WorldRadius - radius - 0.1f)
        return true;

    for (const CircleCollider& collider : mStaticColliders)
    {
        const float minDist = collider.R + radius;
        const float dx = x - collider.X;
        const float dz = z - collider.Z;
        if (dx * dx + dz * dz < minDist * minDist)
            return true;
    }

    for (const Pylon& pylon : mPylons)
    {
        if (!pylon.InUse || !pylon.Alive)
            continue;
        const float minDist = PylonRadius + radius;
        const float dx = x - pylon.X;
        const float dz = z - pylon.Z;
        if (dx * dx + dz * dz < minDist * minDist)
            return true;
    }

    return false;
}

void SurvivalGame::ClampToWorld(float& x, float& z, float radius) const
{
    const float dist = Length2(x, z);
    if (dist <= radius || dist < 1e-5f)
        return;

    x = x / dist * radius;
    z = z / dist * radius;
}

int SurvivalGame::GetActiveFireballCount() const
{
    int count = 0;
    for (const auto& fireball : mFireballs)
    {
        if (fireball.Active)
            ++count;
    }
    return count;
}

int SurvivalGame::GetActiveBoltCount() const
{
    int count = 0;
    for (const auto& bolt : mBolts)
    {
        if (bolt.Active)
            ++count;
    }
    return count;
}

float SurvivalGame::GetMeleeCooldown01() const
{
    const float t = mMeleeCooldown / MeleeCooldownTime;
    return 1.0f - (t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t));
}

float SurvivalGame::GetBoltCooldown01() const
{
    const float t = mBoltCooldown / BoltCooldownValue();
    return 1.0f - (t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t));
}

float SurvivalGame::GetBlockCharge01() const
{
    const float t = mPlayer.BlockCooldown / BlockCooldownValue();
    return 1.0f - (t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t));
}

int SurvivalGame::GetWindupCount() const
{
    int count = 0;
    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        const Enemy& enemy = mEnemies[(size_t)i];
        if (enemy.Active && enemy.Phase == EnemyPhase::Windup)
            ++count;
    }
    return count;
}

int SurvivalGame::FirstFreeEnemySlot() const
{
    for (int i = 0; i < MaxEnemies; ++i)
    {
        if (!mEnemies[(size_t)i].Active)
            return i;
    }
    return -1;
}

int SurvivalGame::FirstFreeZombieSlot() const
{
    for (int i = 0; i < MaxZombies; ++i)
    {
        if (!mZombies[(size_t)i].Active)
            return i;
    }
    return -1;
}

int SurvivalGame::FirstFreeWardenSlot() const
{
    for (int i = 0; i < MaxWardens; ++i)
    {
        if (!mWardens[(size_t)i].Active)
            return i;
    }
    return -1;
}

int SurvivalGame::FirstFreeLichSlot() const
{
    for (int i = 0; i < MaxLiches; ++i)
    {
        if (!mLiches[(size_t)i].Active)
            return i;
    }
    return -1;
}

int SurvivalGame::FirstFreeHexSlot() const
{
    for (int i = 0; i < MaxHexes; ++i)
    {
        if (!mHexes[(size_t)i].Active)
            return i;
    }
    return -1;
}

int SurvivalGame::FirstFreePickupSlot() const
{
    for (int i = 0; i < MaxPickups; ++i)
    {
        if (!mPickups[(size_t)i].Active)
            return i;
    }
    return -1;
}

int SurvivalGame::FirstFreeBolt() const
{
    for (int i = 0; i < MaxBolts; ++i)
    {
        if (!mBolts[(size_t)i].Active)
            return i;
    }
    return -1;
}

int SurvivalGame::CountActiveEnemies() const
{
    int count = 0;
    for (const auto& enemy : mEnemies)
    {
        if (enemy.Active)
            ++count;
    }
    return count;
}

int SurvivalGame::CountActiveZombies() const
{
    int count = 0;
    for (const auto& zombie : mZombies)
    {
        if (zombie.Active)
            ++count;
    }
    return count;
}

int SurvivalGame::CountActiveWardens() const
{
    int count = 0;
    for (const auto& warden : mWardens)
    {
        if (warden.Active)
            ++count;
    }
    return count;
}

int SurvivalGame::CountActiveLiches() const
{
    int count = 0;
    for (const auto& lich : mLiches)
    {
        if (lich.Active)
            ++count;
    }
    return count;
}

int SurvivalGame::CountSkullFireballs() const
{
    int count = 0;
    for (const auto& fireball : mFireballs)
    {
        if (fireball.Active && fireball.OwnerKind == 0)
            ++count;
    }
    return count;
}

void SurvivalGame::PushEvent(EventType type, int enemyIndex, float x, float z)
{
    if (mEventCount >= MaxEvents)
        return;

    mEvents[(size_t)mEventCount] = { type, enemyIndex, x, z };
    ++mEventCount;
}

int SurvivalGame::FirstFreeFireball() const
{
    for (int i = 0; i < MaxFireballs; ++i)
    {
        if (!mFireballs[(size_t)i].Active)
            return i;
    }
    return -1;
}

float SurvivalGame::RandomRange(float a, float b)
{
    std::uniform_real_distribution<float> dist(a, b);
    return dist(mRng);
}

SurvivalGame::Player SurvivalGame::GetPlayerRender() const
{
    Player result = mPlayer;
    const float alpha = Clampf(GetRenderAlpha(), 0.0f, 1.0f);
    result.X = mPlayer.PrevX + (mPlayer.X - mPlayer.PrevX) * alpha;
    result.Z = mPlayer.PrevZ + (mPlayer.Z - mPlayer.PrevZ) * alpha;
    return result;
}

SurvivalGame::Enemy SurvivalGame::GetEnemyRender(int index) const
{
    Enemy result = mEnemies[(size_t)index];
    const float alpha = Clampf(GetRenderAlpha(), 0.0f, 1.0f);
    result.X = result.PrevX + (result.X - result.PrevX) * alpha;
    result.Z = result.PrevZ + (result.Z - result.PrevZ) * alpha;
    return result;
}

SurvivalGame::Zombie SurvivalGame::GetZombieRender(int index) const
{
    Zombie result = mZombies[(size_t)index];
    const float alpha = Clampf(GetRenderAlpha(), 0.0f, 1.0f);
    result.X = result.PrevX + (result.X - result.PrevX) * alpha;
    result.Z = result.PrevZ + (result.Z - result.PrevZ) * alpha;
    return result;
}

SurvivalGame::Warden SurvivalGame::GetWardenRender(int index) const
{
    Warden result = mWardens[(size_t)index];
    const float alpha = Clampf(GetRenderAlpha(), 0.0f, 1.0f);
    result.X = result.PrevX + (result.X - result.PrevX) * alpha;
    result.Z = result.PrevZ + (result.Z - result.PrevZ) * alpha;
    return result;
}

SurvivalGame::Lich SurvivalGame::GetLichRender(int index) const
{
    Lich result = mLiches[(size_t)index];
    const float alpha = Clampf(GetRenderAlpha(), 0.0f, 1.0f);
    result.X = result.PrevX + (result.X - result.PrevX) * alpha;
    result.Z = result.PrevZ + (result.Z - result.PrevZ) * alpha;
    return result;
}

SurvivalGame::Boss SurvivalGame::GetBossRender() const
{
    Boss result = mBoss;
    const float alpha = Clampf(GetRenderAlpha(), 0.0f, 1.0f);
    result.X = result.PrevX + (result.X - result.PrevX) * alpha;
    result.Z = result.PrevZ + (result.Z - result.PrevZ) * alpha;
    return result;
}

SurvivalGame::Fireball SurvivalGame::GetFireballRender(int index) const
{
    Fireball result = mFireballs[(size_t)index];
    const float alpha = Clampf(GetRenderAlpha(), 0.0f, 1.0f);
    result.X = result.PrevX + (result.X - result.PrevX) * alpha;
    result.Z = result.PrevZ + (result.Z - result.PrevZ) * alpha;
    return result;
}

SurvivalGame::Bolt SurvivalGame::GetBoltRender(int index) const
{
    Bolt result = mBolts[(size_t)index];
    const float alpha = Clampf(GetRenderAlpha(), 0.0f, 1.0f);
    result.X = result.PrevX + (result.X - result.PrevX) * alpha;
    result.Z = result.PrevZ + (result.Z - result.PrevZ) * alpha;
    return result;
}

SurvivalGame::SimStats SurvivalGame::RunHeadless(float seconds, float fixedDt,
                                                  uint32_t seed, int preset,
                                                  bool autoPlay)
{
    if (fixedDt <= 1e-5f)
        fixedDt = FixedDt;
    if (preset < 0)
        preset = 0;
    if (preset > 2)
        preset = 2;

    SetSeed(seed);
    SetDifficultyPreset((DifficultyPreset)preset);
    ResetRun();
    StartRun();

    SimStats stats;
    const int maxSteps = (int)std::ceil(std::max(seconds, 0.0f) / fixedDt);

    for (int stepIndex = 0; stepIndex < maxSteps; ++stepIndex)
    {
        // The headless bot spends everything it can, then resumes.
        if (mPhase == GamePhase::Choosing)
        {
            bool bought = true;
            while (bought)
            {
                bought = false;
                for (int slot = 0; slot < 3; ++slot)
                {
                    if (mUpgradeOffers[(size_t)slot].Valid &&
                        mShards >= GetUpgradeCost(slot) &&
                        TryBuyUpgrade(slot))
                    {
                        bought = true;
                    }
                }
            }
            // One core card per shop is enforced by TryBuyUpgrade; spare
            // shards patch health when the bot is hurt.
            if (mHealth < mMaxHealth && mShards >= ShopMendCost)
                TryMendInShop();
            ContinueShopping();
            mEventCount = 0;
            continue;
        }

        const BotOutput input = autoPlay ? ComputeBot(*this) : BotOutput{};
        if (input.Block)
            ++stats.GuardRequests;
        Step(fixedDt, input.InputX, input.InputZ, input.Dash, input.Melee,
             input.Bolt, input.Block, input.Ultimate, input.AimX, input.AimZ);

        for (int e = 0; e < mEventCount; ++e)
        {
            switch (mEvents[(size_t)e].Type)
            {
            case EventType::PlayerHit: ++stats.Hits; break;
            case EventType::BoltFired: ++stats.BoltsFired; break;
            case EventType::MeleeSwung: ++stats.MeleeSwings; break;
            case EventType::BlockStarted: ++stats.Guards; break;
            case EventType::BlockSuccess: ++stats.Blocks; break;
            case EventType::PerfectBlock: ++stats.Blocks; break;
            case EventType::FireballReflected: ++stats.Reflects; break;
            case EventType::UltimateCast: ++stats.Ultimates; break;
            case EventType::WardenKilled: ++stats.WardensKilled; break;
            case EventType::LichKilled: ++stats.LichesKilled; break;
            case EventType::BossDefeated: ++stats.BossKills; break;
            default: break;
            }
        }
        mEventCount = 0;

        HashFloat(stats.StateHash, mSurvivalTime);
        HashFloat(stats.StateHash, mScore);
        HashValue(stats.StateHash, mHealth);
        HashFloat(stats.StateHash, mPlayer.X);
        HashFloat(stats.StateHash, mPlayer.Z);
        HashValue(stats.StateHash, mPlayer.Blocking);
        HashFloat(stats.StateHash, mPlayer.BlockCooldown);
        HashFloat(stats.StateHash, mPlayer.SoulMeter);
        HashFloat(stats.StateHash, mPlayer.AttackYaw);
        HashValue(stats.StateHash, (int)mMeleePhase);
        HashFloat(stats.StateHash, mMeleePhaseTimer);
        HashValue(stats.StateHash, mBufferedMelee);
        HashFloat(stats.StateHash, mParryGraceTimer);
        HashFloat(stats.StateHash, mRiposteTimer);
        HashValue(stats.StateHash, mMeleeRiposteActive);
        HashValue(stats.StateHash, mVeilConduitDashUsed);
        HashValue(stats.StateHash, mShopCoreBought);
        HashValue(stats.StateHash, mShopRerollCount);
        HashValue(stats.StateHash, mShopMendUsed);
        HashValue(stats.StateHash, mShopChosenSlot);
        HashValue(stats.StateHash, mActiveEnemyCount);
        HashValue(stats.StateHash, mActiveZombieCount);
        HashValue(stats.StateHash, mActiveWardenCount);
        HashValue(stats.StateHash, mActiveLichCount);
        HashValue(stats.StateHash, mActivePylonCount);
        HashValue(stats.StateHash, mDestroyedPylonCount);
        HashFloat(stats.StateHash, mHexSlow);
        HashValue(stats.StateHash, mHexBlocksDash);
        HashValue(stats.StateHash, (int)mPhase);
        HashFloat(stats.StateHash, mBossIntroTimer);
        HashValue(stats.StateHash, mBoss.Active);
        HashFloat(stats.StateHash, mBoss.X);
        HashFloat(stats.StateHash, mBoss.Z);
        HashValue(stats.StateHash, mBoss.Health);
        HashValue(stats.StateHash, mBoss.Phase);
        HashValue(stats.StateHash, (int)mBoss.State);
        HashValue(stats.StateHash, mShards);
        HashValue(stats.StateHash, mMaxHealth);
        for (int i = 0; i < (int)UpgradeKind::Count; ++i)
            HashValue(stats.StateHash, mUpgradeLevels[(size_t)i]);

        for (int i = 0; i < MaxEnemies; ++i)
        {
            const Enemy& enemy = mEnemies[(size_t)i];
            HashValue(stats.StateHash, enemy.Active);
            HashFloat(stats.StateHash, enemy.X);
            HashFloat(stats.StateHash, enemy.Z);
            HashValue(stats.StateHash, enemy.Health);
            HashValue(stats.StateHash, (int)enemy.Phase);
            HashValue(stats.StateHash, enemy.GuardPylonIndex);
        }

        for (int i = 0; i < MaxZombies; ++i)
        {
            const Zombie& zombie = mZombies[(size_t)i];
            HashValue(stats.StateHash, zombie.Active);
            HashFloat(stats.StateHash, zombie.X);
            HashFloat(stats.StateHash, zombie.Z);
            HashValue(stats.StateHash, zombie.Health);
            HashValue(stats.StateHash, (int)zombie.Phase);
            HashValue(stats.StateHash, zombie.GuardPylonIndex);
        }

        for (int i = 0; i < MaxWardens; ++i)
        {
            const Warden& warden = mWardens[(size_t)i];
            HashValue(stats.StateHash, warden.Active);
            HashFloat(stats.StateHash, warden.X);
            HashFloat(stats.StateHash, warden.Z);
            HashValue(stats.StateHash, warden.Health);
            HashValue(stats.StateHash, (int)warden.Phase);
            HashValue(stats.StateHash, warden.GuardPylonIndex);
        }

        for (int i = 0; i < MaxLiches; ++i)
        {
            const Lich& lich = mLiches[(size_t)i];
            HashValue(stats.StateHash, lich.Active);
            HashFloat(stats.StateHash, lich.X);
            HashFloat(stats.StateHash, lich.Z);
            HashValue(stats.StateHash, lich.Health);
            HashValue(stats.StateHash, (int)lich.Phase);
            HashValue(stats.StateHash, lich.GuardPylonIndex);
        }

        for (int i = 0; i < MaxHexes; ++i)
        {
            const HexZone& hex = mHexes[(size_t)i];
            HashValue(stats.StateHash, hex.Active);
            HashFloat(stats.StateHash, hex.X);
            HashFloat(stats.StateHash, hex.Z);
            HashFloat(stats.StateHash, hex.Age);
        }

        for (int i = 0; i < MaxPickups; ++i)
        {
            const Pickup& pickup = mPickups[(size_t)i];
            HashValue(stats.StateHash, pickup.Active);
            HashFloat(stats.StateHash, pickup.X);
            HashFloat(stats.StateHash, pickup.Z);
            HashFloat(stats.StateHash, pickup.Age);
        }

        for (int i = 0; i < MaxFireballs; ++i)
        {
            const Fireball& fireball = mFireballs[(size_t)i];
            HashValue(stats.StateHash, fireball.Active);
            HashValue(stats.StateHash, fireball.Reflected);
            HashFloat(stats.StateHash, fireball.X);
            HashFloat(stats.StateHash, fireball.Z);
        }

        for (int i = 0; i < MaxBolts; ++i)
        {
            const Bolt& bolt = mBolts[(size_t)i];
            HashValue(stats.StateHash, bolt.Active);
            HashFloat(stats.StateHash, bolt.X);
            HashFloat(stats.StateHash, bolt.Z);
        }

        for (int i = 0; i < MaxPylons; ++i)
        {
            const Pylon& pylon = mPylons[(size_t)i];
            HashValue(stats.StateHash, pylon.InUse);
            HashValue(stats.StateHash, pylon.Alive);
            HashValue(stats.StateHash, pylon.Health);
            HashFloat(stats.StateHash, pylon.ResonanceTimer);
            HashValue(stats.StateHash, (int)pylon.Archetype);
            HashValue(stats.StateHash, pylon.GuardTriggered);
            HashValue(stats.StateHash, pylon.GuardSpawned);
            HashValue(stats.StateHash, pylon.GuardKilled);
            HashValue(stats.StateHash, pylon.GuardAlive);
            HashValue(stats.StateHash, pylon.GuardCleared);
        }

        if (mState == RunState::GameOver || mState == RunState::Victory)
            break;
    }

    stats.Kills = mKillCount;
    stats.PylonsDestroyed = mDestroyedPylonCount;
    stats.Score = GetScore();
    stats.SurvivalTime = mSurvivalTime;
    stats.Victory = mState == RunState::Victory;
    stats.Shards = mShards;
    for (int level : mUpgradeLevels)
        stats.Upgrades += level;
    return stats;
}
