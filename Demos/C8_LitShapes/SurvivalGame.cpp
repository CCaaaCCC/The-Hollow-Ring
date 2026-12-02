#include "SurvivalGame.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float TwoPi = 6.28318530717958647692f;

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
    : mRng(std::random_device{}())
{
    ResetRun();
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
    mState = RunState::Ready;
    mPlayer = {};
    mHealth = MaxHealth;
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
    mReinforceTimer = 0.0f;
    mNewBestScore = false;
    mKillCount = 0;
    mDestroyedPylonCount = 0;
    mEventCount = 0;

    const Difficulty start = DifficultyAt(0.0f);
    mActiveEnemyCount = start.EnemyCount;
    mActiveZombieCount = 0;

    mActivePylonCount = std::min<int>((int)mPylonSpots.size(), MaxPylons);
    mActivePylonCount = std::min(mActivePylonCount, start.PylonCount);

    for (auto& enemy : mEnemies)
        enemy = {};

    for (auto& zombie : mZombies)
        zombie = {};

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

    for (int i = 0; i < mActiveEnemyCount; ++i)
        ActivateEnemy(i, false);

    mEventCount = 0;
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

    mEventCount = 0;
}

void SurvivalGame::SetPaused(bool paused)
{
    if (paused && mState == RunState::Playing)
    {
        mState = RunState::Paused;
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

void SurvivalGame::Update(float dt, float inputX, float inputZ, bool dashRequested,
                          bool meleeRequested, bool boltRequested,
                          float aimX, float aimZ)
{
    if (mState != RunState::Playing)
        return;

    dt = Clampf(dt, 0.0f, 0.05f);
    mEventCount = 0;

    mSurvivalTime += dt;
    mDayTime += dt;
    if (mDayTime >= DayCycleLength)
        mDayTime -= DayCycleLength;
    mScore = std::floor(mSurvivalTime * 10.0f) + mBonusScore;

    mInvulnerableTimer = std::max(0.0f, mInvulnerableTimer - dt);
    mHitFlash = std::max(0.0f, mHitFlash - dt);
    mFormationAngle += 0.09f * dt;

    mPlayer.DashCooldown = std::max(0.0f, mPlayer.DashCooldown - dt);
    mMeleeCooldown = std::max(0.0f, mMeleeCooldown - dt);
    mBoltCooldown = std::max(0.0f, mBoltCooldown - dt);
    mReinforceTimer = std::max(0.0f, mReinforceTimer - dt);

    if (dashRequested)
        TryDash(inputX, inputZ);

    UpdatePlayer(dt, inputX, inputZ);

    if (meleeRequested)
        TryMelee();
    if (boltRequested)
        TryFireBolt(aimX, aimZ);

    SpawnReinforcements();

    UpdateEnemies(dt);
    UpdateZombies(dt);
    UpdateAttacks(dt);
    UpdateFireballs(dt);
    UpdateBolts(dt);
    UpdatePylons(dt);
    ResolveBodySeparation();
}

bool SurvivalGame::TryDash(float dirX, float dirZ)
{
    if (mState != RunState::Playing)
        return false;
    if (mPlayer.DashCooldown > 0.0f || mPlayer.DashTime > 0.0f)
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
    mPlayer.DashCooldown = DashCooldownTime;
    // A dash grants i-frames; the existing invulnerability path consumes any
    // fireball it passes through without dealing damage.
    mInvulnerableTimer = std::max(mInvulnerableTimer, DashDuration + 0.03f);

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

    if (tierTime < 20.0f)
    {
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
                           mPlayer.X + std::cos(angle) * 12.0f,
                           mPlayer.Z + std::sin(angle) * 12.0f,
                           false);
        return;
    }

    float bestX = mPlayer.X + 17.0f;
    float bestZ = mPlayer.Z;
    float bestScore = -1.0f;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const float angle = RandomRange(0.0f, TwoPi);
        const float radius = RandomRange(17.0f, 19.0f);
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

        if (minPlayerDist >= 12.0f && minEnemyDist >= 5.0f)
            break;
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

        if (minPlayerDist >= 12.0f && minOtherDist >= 5.0f)
            break;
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

void SurvivalGame::SpawnReinforcements()
{
    if (mReinforceTimer > 0.0f)
        return;

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);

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
            // Weave sideways while shambling so the approach does not read as a
            // straight line.
            const float sway = 0.25f * std::sin(mSurvivalTime * 1.3f + zombie.SwayPhase);
            const float speed = difficulty.ZombieSpeed * speedScale * mobility;
            desiredX = (nx - nz * sway) * speed;
            desiredZ = (nz + nx * sway) * speed;
        }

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

void SurvivalGame::UpdatePlayer(float dt, float inputX, float inputZ)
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

    mPlayer.VelX = inputX * PlayerSpeed;
    mPlayer.VelZ = inputZ * PlayerSpeed;
    mPlayer.X += mPlayer.VelX * dt;
    mPlayer.Z += mPlayer.VelZ * dt;

    if (len > 0.05f)
        mPlayer.Yaw = std::atan2(inputX, inputZ);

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
        const float formationRadius = mActiveEnemyCount <= 4 ? 12.0f : 14.0f;
        const float angle = mFormationAngle + TwoPi * (float)i / count +
                            std::sin(mSurvivalTime * 0.6f + enemy.SwayPhase) * 0.12f;

        enemy.TargetX = mPlayer.X + std::cos(angle) * formationRadius;
        enemy.TargetZ = mPlayer.Z + std::sin(angle) * formationRadius;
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
                const float speed = difficulty.EnemySpeed * speedScale *
                                    Clampf(dist / 3.0f, 0.0f, 1.0f);
                desiredX = dx / dist * speed;
                desiredZ = dz / dist * speed;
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
    const int activeFireballs = GetActiveFireballCount();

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
            if (dist < 8.0f || dist > 15.0f)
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
        if (GetActiveFireballCount() >= difficulty.MaxActiveFireballs)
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
    const float spread = RandomRange(-3.0f, 3.0f) * Pi / 180.0f;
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

        if (degrees < 60.0f || degrees > 150.0f)
            return false;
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

        const float hitRadius = PlayerRadius + FireballRadius;
        const float distSq = PointSegmentDistanceSq(
            mPlayer.X, mPlayer.Z,
            fireball.PrevX, fireball.PrevZ,
            fireball.X, fireball.Z);

        if (distSq <= hitRadius * hitRadius)
        {
            PushEvent(EventType::FireballBurst, fireball.Owner, fireball.X, fireball.Z);
            fireball.Active = false;
            if (mInvulnerableTimer <= 0.0f && mState == RunState::Playing)
                ApplyPlayerHit();
        }
    }
}

bool SurvivalGame::TryMelee()
{
    if (mMeleeCooldown > 0.0f)
        return false;

    mMeleeCooldown = MeleeCooldownTime;
    PushEvent(EventType::MeleeSwung);

    const float dirX = std::sin(mPlayer.Yaw);
    const float dirZ = std::cos(mPlayer.Yaw);
    bool hitAnything = false;
    float hitX = mPlayer.X + dirX * MeleeRange;
    float hitZ = mPlayer.Z + dirZ * MeleeRange;

    auto inArc = [&](float x, float z, float radius, float& outDist)
    {
        const float dx = x - mPlayer.X;
        const float dz = z - mPlayer.Z;
        outDist = Length2(dx, dz);
        if (outDist > radius)
            return false;
        if (outDist < 1e-4f)
            return true;
        return (dx * dirX + dz * dirZ) / outDist >= MeleeArcCos;
    };

    for (int i = 0; i < mActiveEnemyCount; ++i)
    {
        Enemy& enemy = mEnemies[(size_t)i];
        if (!enemy.Active)
            continue;

        float dist = 0.0f;
        if (!inArc(enemy.X, enemy.Z, MeleeRange, dist))
            continue;

        enemy.Health -= 1;
        enemy.HitFlash = 0.15f;
        enemy.VelX = dirX * MeleeKnockback;
        enemy.VelZ = dirZ * MeleeKnockback;
        hitAnything = true;
        hitX = enemy.X;
        hitZ = enemy.Z;

        if (enemy.Health <= 0)
            KillSkull(i, enemy.X, enemy.Z);
    }

    for (int i = 0; i < mActiveZombieCount; ++i)
    {
        Zombie& zombie = mZombies[(size_t)i];
        if (!zombie.Active)
            continue;

        float dist = 0.0f;
        if (!inArc(zombie.X, zombie.Z, MeleeRange + 0.2f, dist))
            continue;

        zombie.Health -= 1;
        zombie.HitFlash = 0.15f;
        zombie.VelX = dirX * MeleeKnockback;
        zombie.VelZ = dirZ * MeleeKnockback;
        hitAnything = true;
        hitX = zombie.X;
        hitZ = zombie.Z;

        if (zombie.Health <= 0)
            KillZombie(i, zombie.X, zombie.Z);
    }

    for (int i = 0; i < mActivePylonCount; ++i)
    {
        Pylon& pylon = mPylons[(size_t)i];
        if (!pylon.InUse || !pylon.Alive)
            continue;

        float dist = 0.0f;
        if (!inArc(pylon.X, pylon.Z, MeleeRange + PylonRadius, dist))
            continue;

        pylon.Health -= 1;
        pylon.HitFlash = 0.15f;
        hitAnything = true;
        hitX = pylon.X;
        hitZ = pylon.Z;
        PushEvent(EventType::PylonDamaged, i, pylon.X, pylon.Z);
    }

    if (hitAnything)
        PushEvent(EventType::MeleeHit, -1, hitX, hitZ);
    return true;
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

    mBoltCooldown = BoltCooldownTime;
    PushEvent(EventType::BoltFired, -1, bolt.X, bolt.Z);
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

void SurvivalGame::UpdatePylons(float dt)
{
    for (int i = 0; i < mActivePylonCount; ++i)
    {
        Pylon& pylon = mPylons[(size_t)i];
        if (!pylon.InUse)
            continue;

        pylon.HitFlash = std::max(0.0f, pylon.HitFlash - dt);

        if (!pylon.Alive)
            continue;

        if (pylon.Health <= 0)
        {
            pylon.Alive = false;
            pylon.Health = 0;
            ++mDestroyedPylonCount;
            AddScore(ScorePylonDestroyed);
            PushEvent(EventType::PylonDestroyed, i, pylon.X, pylon.Z);

            if (mActivePylonCount > 0 && mDestroyedPylonCount >= mActivePylonCount)
            {
                AddScore(ScoreVictoryBonus);
                mState = RunState::Victory;
                PushEvent(EventType::VictoryReached, i, pylon.X, pylon.Z);
                return;
            }
            continue;
        }

        if (pylon.GuardTriggered)
            continue;

        const float dx = mPlayer.X - pylon.X;
        const float dz = mPlayer.Z - pylon.Z;
        if (Length2(dx, dz) > PylonGuardRadius)
            continue;

        pylon.GuardTriggered = true;

        const Difficulty difficulty = DifficultyAt(mSurvivalTime);
        int spawnedZombies = 0;
        while (spawnedZombies < difficulty.GuardWaveZombies)
        {
            const int slot = FirstFreeZombieSlot();
            if (slot < 0)
                break;
            ActivateZombieNear(slot, pylon.X, pylon.Z, 6.0f, 9.0f);
            ++spawnedZombies;
        }

        const int skullSlot = FirstFreeEnemySlot();
        if (skullSlot >= 0)
            ActivateEnemyNear(skullSlot, pylon.X, pylon.Z, 6.0f, 9.0f);

        PushEvent(EventType::GuardTriggered, i, pylon.X, pylon.Z);
    }
}

void SurvivalGame::KillSkull(int index, float x, float z)
{
    if (index < 0 || index >= MaxEnemies)
        return;

    mEnemies[(size_t)index] = {};
    ++mKillCount;
    AddScore(ScoreSkullKill);
    PushEvent(EventType::EnemyKilled, index, x, z);

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    mReinforceTimer = std::max(mReinforceTimer, difficulty.ReinforceDelay);
}

void SurvivalGame::KillZombie(int index, float x, float z)
{
    if (index < 0 || index >= MaxZombies)
        return;

    Zombie& zombie = mZombies[(size_t)index];
    zombie.Active = false;
    zombie.Health = 0;
    ++mKillCount;
    AddScore(ScoreZombieKill);
    PushEvent(EventType::ZombieKilled, index, x, z);

    const Difficulty difficulty = DifficultyAt(mSurvivalTime);
    mReinforceTimer = std::max(mReinforceTimer, difficulty.ReinforceDelay);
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
    const float t = mBoltCooldown / BoltCooldownTime;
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
