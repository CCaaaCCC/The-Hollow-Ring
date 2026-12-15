#pragma once

#include <cstdint>
#include <vector>

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

// Small self-contained XAudio2 wrapper. All sounds are synthesized at startup,
// so the game does not depend on any WAV files or the DirectXTK Audio library.
class ProceduralAudio
{
public:
    ProceduralAudio() = default;
    ProceduralAudio(const ProceduralAudio&) = delete;
    ProceduralAudio& operator=(const ProceduralAudio&) = delete;
    ~ProceduralAudio();

    bool Initialize();

    bool IsEnabled() const { return mEnabled; }

    void SetPaused(bool paused);
    void ResetTransientSounds();

    void StartCharge(int enemyIndex, float pan);
    void StopCharge(int enemyIndex);
    void StopAllCharges();
    void PlayFireball(float pan);
    void PlayPlayerHit();
    void PlayPlayerDied();
    void PlayDash();
    void PlayZombieGroan(float pan);
    void PlaySwing();
    void PlayMeleeHit();
    void PlayBoltFire(float pan);
    void PlayEnemyDeath(float pan);
    void PlayZombieDeath(float pan);
    void PlayPylonHit(float pan);
    void PlayPylonBreak(float pan);
    void PlayVictory();
    void PlayBlock(float pan);
    void PlayPerfectBlock(float pan);
    void PlayReflect(float pan);
    void PlayUltimate();

    // M10-2: dedicated voices for the elite enemies and the boss so they are
    // audibly distinct from skulls, the risen and the pylon effects.
    void PlayWardenCharge(float pan);
    void PlayWardenDeath(float pan);
    void PlayLichCast(float pan);
    void PlayLichBolt(float pan);
    void PlayBossRoar();
    void PlayBossPhase();
    void PlayPickup(float pan);

private:
    void Shutdown();
    void GenerateSounds();
    void PlayOneShot(const std::vector<int16_t>& data, float pan, float volume);

private:
    bool mEnabled = false;
    bool mComInitialized = false;
    bool mPaused = false;

    IXAudio2* mEngine = nullptr;
    IXAudio2MasteringVoice* mMasteringVoice = nullptr;
    IXAudio2SourceVoice* mAmbientVoice = nullptr;
    IXAudio2SourceVoice* mChargeVoices[2] = {};
    static constexpr int EffectVoiceCount = 12;
    IXAudio2SourceVoice* mEffectVoices[EffectVoiceCount] = {};

    int mChargeEnemy[2] = { -1, -1 };
    int mNextEffectVoice = 0;
    uint32_t mOutputChannels = 2;

    std::vector<int16_t> mAmbient;
    std::vector<int16_t> mCharge;
    std::vector<int16_t> mFireball;
    std::vector<int16_t> mHit;
    std::vector<int16_t> mDeath;
    std::vector<int16_t> mDash;
    std::vector<int16_t> mGroan;
    std::vector<int16_t> mSwing;
    std::vector<int16_t> mMeleeHit;
    std::vector<int16_t> mBoltFire;
    std::vector<int16_t> mEnemyDeath;
    std::vector<int16_t> mZombieDeath;
    std::vector<int16_t> mPylonHit;
    std::vector<int16_t> mPylonBreak;
    std::vector<int16_t> mVictory;
    std::vector<int16_t> mBlock;
    std::vector<int16_t> mPerfectBlock;
    std::vector<int16_t> mReflect;
    std::vector<int16_t> mUltimate;
    std::vector<int16_t> mWardenCharge;
    std::vector<int16_t> mWardenDeath;
    std::vector<int16_t> mLichCast;
    std::vector<int16_t> mLichBolt;
    std::vector<int16_t> mBossRoar;
    std::vector<int16_t> mBossPhase;
    std::vector<int16_t> mPickup;
};
