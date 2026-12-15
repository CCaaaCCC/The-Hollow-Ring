#include "ProceduralAudio.h"

#define NOMINMAX
#include <windows.h>
#include <xaudio2.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>

#pragma comment(lib, "xaudio2.lib")

namespace
{
    constexpr int SampleRate = 22050;
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float TwoPi = 6.28318530717958647692f;

    int16_t EncodeSample(float sample)
    {
        sample = std::max(-1.0f, std::min(1.0f, sample));
        return static_cast<int16_t>(sample * 32767.0f);
    }

    float ClampPan(float pan)
    {
        return std::max(-1.0f, std::min(1.0f, pan));
    }
}

ProceduralAudio::~ProceduralAudio()
{
    Shutdown();
}

bool ProceduralAudio::Initialize()
{
    if (mEnabled && mEngine != nullptr)
        return true;

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    mComInitialized = SUCCEEDED(comResult);

    HRESULT hr = XAudio2Create(&mEngine, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr))
    {
        Shutdown();
        return false;
    }

    hr = mEngine->CreateMasteringVoice(&mMasteringVoice);
    if (FAILED(hr))
    {
        Shutdown();
        return false;
    }

    XAUDIO2_VOICE_DETAILS masterDetails = {};
    mMasteringVoice->GetVoiceDetails(&masterDetails);
    mOutputChannels = masterDetails.InputChannels > 0 ? masterDetails.InputChannels : 2u;

    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = SampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = (WORD)(format.nChannels * format.wBitsPerSample / 8);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

    GenerateSounds();

    mEngine->CreateSourceVoice(&mAmbientVoice, &format);
    for (auto& voice : mChargeVoices)
        mEngine->CreateSourceVoice(&voice, &format);
    for (auto& voice : mEffectVoices)
        mEngine->CreateSourceVoice(&voice, &format);

    if (mAmbientVoice != nullptr && !mAmbient.empty())
    {
        XAUDIO2_BUFFER buffer = {};
        buffer.AudioBytes = (UINT32)(mAmbient.size() * sizeof(int16_t));
        buffer.pAudioData = reinterpret_cast<const BYTE*>(mAmbient.data());
        buffer.LoopBegin = 0;
        buffer.LoopLength = (UINT32)mAmbient.size();
        buffer.LoopCount = XAUDIO2_LOOP_INFINITE;

        if (SUCCEEDED(mAmbientVoice->SubmitSourceBuffer(&buffer)))
        {
            mAmbientVoice->SetVolume(0.55f);
            mAmbientVoice->Start(0);
        }
    }

    mEnabled = true;
    mPaused = false;
    return true;
}

void ProceduralAudio::Shutdown()
{
    if (mEngine != nullptr)
        mEngine->StopEngine();

    auto destroyVoice = [](IXAudio2SourceVoice*& voice)
    {
        if (voice != nullptr)
        {
            voice->Stop(0);
            voice->FlushSourceBuffers();
            voice->DestroyVoice();
            voice = nullptr;
        }
    };

    destroyVoice(mAmbientVoice);
    for (auto& voice : mChargeVoices)
        destroyVoice(voice);
    for (auto& voice : mEffectVoices)
        destroyVoice(voice);

    for (int& enemy : mChargeEnemy)
        enemy = -1;

    if (mMasteringVoice != nullptr)
    {
        mMasteringVoice->DestroyVoice();
        mMasteringVoice = nullptr;
    }

    if (mEngine != nullptr)
    {
        mEngine->Release();
        mEngine = nullptr;
    }

    if (mComInitialized)
    {
        CoUninitialize();
        mComInitialized = false;
    }

    mEnabled = false;
    mPaused = false;
}

void ProceduralAudio::SetPaused(bool paused)
{
    if (!mEnabled || mEngine == nullptr || mPaused == paused)
        return;

    if (paused)
        mEngine->StopEngine();
    else
        mEngine->StartEngine();

    mPaused = paused;
}

void ProceduralAudio::ResetTransientSounds()
{
    if (!mEnabled)
        return;

    StopAllCharges();

    for (auto* voice : mEffectVoices)
    {
        if (voice != nullptr)
        {
            voice->Stop(0);
            voice->FlushSourceBuffers();
        }
    }
}

void ProceduralAudio::StartCharge(int enemyIndex, float pan)
{
    if (!mEnabled || mCharge.empty())
        return;

    for (int i = 0; i < 2; ++i)
    {
        if (mChargeEnemy[i] == enemyIndex && mChargeVoices[i] != nullptr)
            return;
    }

    int slot = -1;
    for (int i = 0; i < 2; ++i)
    {
        if (mChargeVoices[i] != nullptr && mChargeEnemy[i] < 0)
        {
            slot = i;
            break;
        }
    }

    if (slot < 0)
        return;

    IXAudio2SourceVoice* voice = mChargeVoices[slot];
    voice->Stop(0);
    voice->FlushSourceBuffers();

    const float clampedPan = ClampPan(pan);
    std::vector<float> matrix((size_t)mOutputChannels, 1.0f);
    if (mOutputChannels > 0)
        matrix[0] = 1.0f - std::max(0.0f, clampedPan);
    if (mOutputChannels > 1)
        matrix[1] = 1.0f - std::max(0.0f, -clampedPan);
    voice->SetOutputMatrix(nullptr, 1, mOutputChannels, matrix.data());

    XAUDIO2_BUFFER buffer = {};
    buffer.AudioBytes = (UINT32)(mCharge.size() * sizeof(int16_t));
    buffer.pAudioData = reinterpret_cast<const BYTE*>(mCharge.data());
    buffer.LoopBegin = 0;
    buffer.LoopLength = (UINT32)mCharge.size();
    buffer.LoopCount = XAUDIO2_LOOP_INFINITE;

    if (SUCCEEDED(voice->SubmitSourceBuffer(&buffer)))
    {
        voice->SetVolume(0.6f);
        voice->Start(0);
        mChargeEnemy[slot] = enemyIndex;
    }
}

void ProceduralAudio::StopCharge(int enemyIndex)
{
    if (!mEnabled)
        return;

    for (int i = 0; i < 2; ++i)
    {
        if (mChargeEnemy[i] != enemyIndex)
            continue;

        // Finish the current loop iteration instead of cutting mid-sample:
        // a hard Stop() here was the source of the charge-truncation pop.
        if (mChargeVoices[i] != nullptr)
            mChargeVoices[i]->ExitLoop(0);
        mChargeEnemy[i] = -1;
    }
}

void ProceduralAudio::StopAllCharges()
{
    if (!mEnabled)
        return;

    for (int i = 0; i < 2; ++i)
    {
        if (mChargeVoices[i] != nullptr)
            mChargeVoices[i]->ExitLoop(0);
        mChargeEnemy[i] = -1;
    }
}

void ProceduralAudio::PlayFireball(float pan)
{
    PlayOneShot(mFireball, pan, 0.8f);
}

void ProceduralAudio::PlayPlayerHit()
{
    PlayOneShot(mHit, 0.0f, 0.9f);
}

void ProceduralAudio::PlayPlayerDied()
{
    PlayOneShot(mDeath, 0.0f, 1.0f);
}

void ProceduralAudio::PlayDash()
{
    PlayOneShot(mDash, 0.0f, 0.6f);
}

void ProceduralAudio::PlayZombieGroan(float pan)
{
    PlayOneShot(mGroan, pan, 0.75f);
}

void ProceduralAudio::PlaySwing()
{
    PlayOneShot(mSwing, 0.0f, 0.55f);
}

void ProceduralAudio::PlayMeleeHit()
{
    PlayOneShot(mMeleeHit, 0.0f, 0.85f);
}

void ProceduralAudio::PlayBoltFire(float pan)
{
    PlayOneShot(mBoltFire, pan, 0.65f);
}

void ProceduralAudio::PlayEnemyDeath(float pan)
{
    PlayOneShot(mEnemyDeath, pan, 0.80f);
}

void ProceduralAudio::PlayZombieDeath(float pan)
{
    PlayOneShot(mZombieDeath, pan, 0.85f);
}

void ProceduralAudio::PlayPylonHit(float pan)
{
    PlayOneShot(mPylonHit, pan, 0.85f);
}

void ProceduralAudio::PlayPylonBreak(float pan)
{
    PlayOneShot(mPylonBreak, pan, 1.0f);
}

void ProceduralAudio::PlayVictory()
{
    PlayOneShot(mVictory, 0.0f, 0.90f);
}

void ProceduralAudio::PlayBlock(float pan)
{
    PlayOneShot(mBlock, pan, 0.80f);
}

void ProceduralAudio::PlayPerfectBlock(float pan)
{
    PlayOneShot(mPerfectBlock, pan, 0.95f);
}

void ProceduralAudio::PlayReflect(float pan)
{
    PlayOneShot(mReflect, pan, 0.75f);
}

void ProceduralAudio::PlayUltimate()
{
    PlayOneShot(mUltimate, 0.0f, 1.0f);
}

void ProceduralAudio::PlayWardenCharge(float pan)
{
    PlayOneShot(mWardenCharge, pan, 0.90f);
}

void ProceduralAudio::PlayWardenDeath(float pan)
{
    PlayOneShot(mWardenDeath, pan, 0.95f);
}

void ProceduralAudio::PlayLichCast(float pan)
{
    PlayOneShot(mLichCast, pan, 0.80f);
}

void ProceduralAudio::PlayLichBolt(float pan)
{
    PlayOneShot(mLichBolt, pan, 0.70f);
}

void ProceduralAudio::PlayBossRoar()
{
    PlayOneShot(mBossRoar, 0.0f, 1.0f);
}

void ProceduralAudio::PlayBossPhase()
{
    PlayOneShot(mBossPhase, 0.0f, 0.95f);
}

void ProceduralAudio::PlayPickup(float pan)
{
    PlayOneShot(mPickup, pan, 0.55f);
}

void ProceduralAudio::PlayOneShot(const std::vector<int16_t>& data, float pan, float volume)
{
    if (!mEnabled || data.empty())
        return;

    IXAudio2SourceVoice* voice = nullptr;
    IXAudio2SourceVoice* fallback = nullptr;
    for (int i = 0; i < EffectVoiceCount; ++i)
    {
        const int index = (mNextEffectVoice + i) % EffectVoiceCount;
        IXAudio2SourceVoice* candidate = mEffectVoices[index];
        if (candidate == nullptr)
            continue;
        if (fallback == nullptr)
            fallback = candidate;

        XAUDIO2_VOICE_STATE state = {};
        candidate->GetState(&state);
        if (state.BuffersQueued == 0)
        {
            voice = candidate;
            break;
        }
    }

    // All voices busy: steal the next one in round-robin order.
    if (voice == nullptr)
        voice = fallback;

    if (voice == nullptr)
        return;

    mNextEffectVoice = (mNextEffectVoice + 1) % EffectVoiceCount;

    voice->Stop(0);
    voice->FlushSourceBuffers();

    const float clampedPan = ClampPan(pan);
    std::vector<float> matrix((size_t)mOutputChannels, 1.0f);
    if (mOutputChannels > 0)
        matrix[0] = 1.0f - std::max(0.0f, clampedPan);
    if (mOutputChannels > 1)
        matrix[1] = 1.0f - std::max(0.0f, -clampedPan);
    voice->SetOutputMatrix(nullptr, 1, mOutputChannels, matrix.data());

    XAUDIO2_BUFFER buffer = {};
    buffer.AudioBytes = (UINT32)(data.size() * sizeof(int16_t));
    buffer.pAudioData = reinterpret_cast<const BYTE*>(data.data());

    if (SUCCEEDED(voice->SubmitSourceBuffer(&buffer)))
    {
        voice->SetVolume(volume);
        voice->Start(0);
    }
}

void ProceduralAudio::GenerateSounds()
{
    auto makeBuffer = [](float seconds, const std::function<float(float, int)>& sampleFn)
    {
        const int count = std::max(1, (int)(seconds * SampleRate));
        std::vector<int16_t> result((size_t)count);
        for (int i = 0; i < count; ++i)
        {
            const float t = (float)i / (float)SampleRate;
            result[(size_t)i] = EncodeSample(sampleFn(t, i));
        }
        return result;
    };

    std::mt19937 rng(1337u);
    std::uniform_real_distribution<float> noiseDist(-1.0f, 1.0f);
    float noise = noiseDist(rng);

    const float ambientDuration = 4.0f;
    mAmbient = makeBuffer(ambientDuration, [&](float t, int) -> float
    {
        noise = 0.985f * noise + 0.015f * noiseDist(rng);
        const float modulation = 0.62f + 0.38f * std::sin(TwoPi * 0.25f * t);
        const float drone =
            0.26f * std::sin(TwoPi * 43.0f * t) +
            0.16f * std::sin(TwoPi * 47.0f * t) +
            0.09f * std::sin(TwoPi * 86.0f * t);
        const float whisper = noise * 0.055f * modulation;

        float fade = 1.0f;
        const float edge = 0.3f;
        if (t < edge)
            fade = t / edge;
        else if (t > ambientDuration - edge)
            fade = (ambientDuration - t) / edge;

        return (drone * modulation + whisper) * 0.32f * fade;
    });

    mCharge = makeBuffer(1.2f, [&](float t, int) -> float
    {
        const float normalized = std::min(1.0f, t / 1.2f);
        const float frequency = 150.0f + 520.0f * normalized * normalized;
        const float phase = TwoPi * (150.0f * t + 0.5f * (frequency - 150.0f) * t);
        noise = 0.94f * noise + 0.06f * noiseDist(rng);
        const float envelope = std::min(1.0f, t / 0.08f) *
                               std::min(1.0f, (1.2f - t) / 0.08f);
        return (0.28f * std::sin(phase) + 0.07f * noise) * envelope;
    });

    mFireball = makeBuffer(0.38f, [&](float t, int) -> float
    {
        noise = 0.8f * noise + 0.2f * noiseDist(rng);
        const float hiss = noise * std::exp(-t * 11.0f) * 0.42f;
        const float thump = std::sin(TwoPi * 72.0f * t) * std::exp(-t * 13.0f) * 0.45f;
        return hiss + thump;
    });

    mHit = makeBuffer(0.55f, [&](float t, int) -> float
    {
        noise = 0.9f * noise + 0.1f * noiseDist(rng);
        const float impact = std::sin(TwoPi * 55.0f * t) * std::exp(-t * 9.0f) * 0.7f;
        const float grit = noise * std::exp(-t * 18.0f) * 0.28f;
        return impact + grit;
    });

    mDeath = makeBuffer(1.6f, [&](float t, int) -> float
    {
        const float normalized = std::min(1.0f, t / 1.6f);
        const float frequency = 170.0f - 125.0f * normalized;
        const float phase = TwoPi * (170.0f * t - 0.5f * 125.0f * t * normalized);
        noise = 0.96f * noise + 0.04f * noiseDist(rng);
        const float envelope = std::min(1.0f, t / 0.05f) *
                               std::min(1.0f, (1.6f - t) / 0.3f);
        return (0.34f * std::sin(phase) + 0.08f * noise) * envelope;
    });

    float dashPhase = 0.0f;
    mDash = makeBuffer(0.24f, [&](float t, int) -> float
    {
        const float normalized = std::min(1.0f, t / 0.24f);
        const float frequency = 240.0f + 880.0f * normalized * normalized;
        dashPhase += TwoPi * frequency / (float)SampleRate;
        noise = 0.88f * noise + 0.12f * noiseDist(rng);
        const float envelope = std::min(1.0f, t / 0.04f) * (1.0f - normalized);
        return (0.28f * std::sin(dashPhase) + 0.12f * noise) * envelope;
    });

    float groanPhase = 0.0f;
    mGroan = makeBuffer(1.05f, [&](float t, int) -> float
    {
        const float normalized = std::min(1.0f, t / 1.05f);
        const float vibrato = 1.0f + 0.06f * std::sin(TwoPi * 5.5f * t);
        const float frequency = (62.0f - 17.0f * normalized) * vibrato;
        groanPhase += TwoPi * frequency / (float)SampleRate;
        const float saw = std::fmod(groanPhase / TwoPi, 1.0f) * 2.0f - 1.0f;
        noise = 0.97f * noise + 0.03f * noiseDist(rng);
        const float envelope = std::min(1.0f, t / 0.12f) *
                               std::min(1.0f, (1.05f - t) / 0.25f);
        return (0.30f * saw + 0.22f * std::sin(groanPhase) + 0.06f * noise) * envelope;
    });

    float swingPhase = 0.0f;
    const float swingDuration = 0.28f;
    mSwing = makeBuffer(swingDuration, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / swingDuration);
        const float frequency = 340.0f + 620.0f * n;
        swingPhase += TwoPi * frequency / (float)SampleRate;
        noise = 0.82f * noise + 0.18f * noiseDist(rng);
        const float envelope = std::sin(Pi * n);
        return (0.16f * std::sin(swingPhase) + 0.24f * noise) * envelope;
    });

    mMeleeHit = makeBuffer(0.22f, [&](float t, int) -> float
    {
        noise = 0.65f * noise + 0.35f * noiseDist(rng);
        const float thump = std::sin(TwoPi * 92.0f * t) * std::exp(-t * 24.0f) * 0.55f;
        const float crunch = noise * std::exp(-t * 38.0f) * 0.38f;
        return thump + crunch;
    });

    float boltPhase = 0.0f;
    mBoltFire = makeBuffer(0.32f, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / 0.32f);
        const float frequency = 1250.0f - 860.0f * n;
        boltPhase += TwoPi * frequency / (float)SampleRate;
        noise = 0.72f * noise + 0.28f * noiseDist(rng);
        const float envelope = std::min(1.0f, t / 0.02f) * std::exp(-t * 9.0f);
        return (0.26f * std::sin(boltPhase) + 0.14f * noise) * envelope;
    });

    mEnemyDeath = makeBuffer(0.42f, [&](float t, int) -> float
    {
        noise = 0.70f * noise + 0.30f * noiseDist(rng);
        const float crack = noise * std::exp(-t * 30.0f) * 0.55f;
        const float rattle = std::sin(TwoPi * (620.0f - 380.0f * t) * t) *
                             std::exp(-t * 12.0f) * 0.22f;
        return crack + rattle;
    });

    float zombieDeathPhase = 0.0f;
    mZombieDeath = makeBuffer(1.05f, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / 1.05f);
        const float frequency = 96.0f - 48.0f * n;
        zombieDeathPhase += TwoPi * frequency / (float)SampleRate;
        const float saw = std::fmod(zombieDeathPhase / TwoPi, 1.0f) * 2.0f - 1.0f;
        noise = 0.93f * noise + 0.07f * noiseDist(rng);
        const float envelope = std::min(1.0f, t / 0.06f) *
                               std::min(1.0f, (1.05f - t) / 0.35f);
        return (0.28f * saw + 0.10f * noise) * envelope;
    });

    mPylonHit = makeBuffer(0.34f, [&](float t, int) -> float
    {
        noise = 0.80f * noise + 0.20f * noiseDist(rng);
        const float thunk = std::sin(TwoPi * 68.0f * t) * std::exp(-t * 17.0f) * 0.55f;
        const float ring = std::sin(TwoPi * 310.0f * t) * std::exp(-t * 10.0f) * 0.14f;
        const float grit = noise * std::exp(-t * 26.0f) * 0.22f;
        return thunk + ring + grit;
    });

    mPylonBreak = makeBuffer(1.35f, [&](float t, int) -> float
    {
        noise = 0.86f * noise + 0.14f * noiseDist(rng);
        const float chord =
            (std::sin(TwoPi * 98.0f * t) + 0.7f * std::sin(TwoPi * 147.0f * t) +
             0.5f * std::sin(TwoPi * 196.0f * t)) * std::exp(-t * 2.3f) * 0.20f;
        const float crack = noise * std::exp(-t * 26.0f) * 0.45f;
        const float debris = noise * std::exp(-t * 3.4f) * 0.22f;
        return chord + crack + debris;
    });

    const float victoryNotes[5] = { 261.63f, 329.63f, 392.00f, 523.25f, 659.25f };
    mVictory = makeBuffer(2.4f, [&](float t, int) -> float
    {
        float sum = 0.0f;
        for (int i = 0; i < 5; ++i)
        {
            const float noteTime = t - 0.26f * (float)i;
            if (noteTime < 0.0f || noteTime > 1.1f)
                continue;
            const float envelope = std::min(1.0f, noteTime / 0.02f) *
                                   std::exp(-noteTime * 3.2f);
            sum += 0.22f * std::sin(TwoPi * victoryNotes[i] * noteTime) * envelope;
        }
        const float fade = std::min(1.0f, t / 0.25f) *
                           std::min(1.0f, (2.4f - t) / 0.4f);
        sum += 0.07f * std::sin(TwoPi * 130.81f * t) * fade;
        return sum;
    });

    mBlock = makeBuffer(0.20f, [&](float t, int) -> float
    {
        noise = 0.55f * noise + 0.45f * noiseDist(rng);
        const float clang =
            (std::sin(TwoPi * 1180.0f * t) + 0.6f * std::sin(TwoPi * 1730.0f * t) +
             0.35f * std::sin(TwoPi * 2540.0f * t)) * std::exp(-t * 26.0f) * 0.30f;
        const float grit = noise * std::exp(-t * 55.0f) * 0.25f;
        return clang + grit;
    });

    mPerfectBlock = makeBuffer(0.55f, [&](float t, int) -> float
    {
        const float notes[3] = { 1046.5f, 1568.0f, 2093.0f };
        float sum = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            sum += 0.18f * std::sin(TwoPi * notes[i] * t) *
                   std::exp(-t * (5.0f + 2.5f * (float)i));
        }
        noise = 0.40f * noise + 0.60f * noiseDist(rng);
        sum += noise * std::exp(-t * 60.0f) * 0.20f;
        return sum;
    });

    float reflectPhase = 0.0f;
    mReflect = makeBuffer(0.30f, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / 0.30f);
        const float frequency = 420.0f + 960.0f * n;
        reflectPhase += TwoPi * frequency / (float)SampleRate;
        noise = 0.60f * noise + 0.40f * noiseDist(rng);
        const float envelope = std::min(1.0f, t / 0.015f) * std::exp(-t * 7.0f);
        return (0.22f * std::sin(reflectPhase) + 0.12f * noise) * envelope;
    });

    mUltimate = makeBuffer(1.5f, [&](float t, int) -> float
    {
        noise = 0.88f * noise + 0.12f * noiseDist(rng);
        const float boom = std::sin(TwoPi * 54.0f * t) * std::exp(-t * 2.6f) * 0.45f;
        const float sub = std::sin(TwoPi * 108.0f * t) * std::exp(-t * 4.0f) * 0.20f;
        const float crack = noise * std::exp(-t * 18.0f) * 0.32f;
        const float swell = std::sin(TwoPi * 392.0f * t) *
                            std::min(1.0f, t / 0.4f) * std::exp(-t * 1.6f) * 0.10f;
        const float fade = std::min(1.0f, (1.5f - t) / 0.35f);
        return (boom + sub + crack + swell) * fade;
    });

    // Warden charge: armour grinding forward, then a metallic rush of air.
    float wardenChargePhase = 0.0f;
    mWardenCharge = makeBuffer(0.60f, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / 0.60f);
        // Low growl: a slowed saw that slides down as the mass accelerates.
        const float growlFreq = 78.0f - 26.0f * n;
        wardenChargePhase += TwoPi * growlFreq / (float)SampleRate;
        const float saw = std::fmod(wardenChargePhase / TwoPi, 1.0f) * 2.0f - 1.0f;
        // Plate rattle: band-passed noise gated by a fast tremolo.
        noise = 0.86f * noise + 0.14f * noiseDist(rng);
        const float tremolo = 0.5f + 0.5f * std::sin(TwoPi * 23.0f * t);
        const float plates = noise * tremolo * 0.24f;
        // Air rush that peaks in the middle of the dash.
        const float rush = noise * std::sin(Pi * n) * 0.30f;
        const float envelope = std::min(1.0f, t / 0.05f) *
                               std::min(1.0f, (0.60f - t) / 0.16f);
        return (0.30f * saw + plates + rush) * envelope;
    });

    // Warden death: a full harness of plate collapsing.
    mWardenDeath = makeBuffer(1.20f, [&](float t, int) -> float
    {
        noise = 0.80f * noise + 0.20f * noiseDist(rng);
        const float impact = std::sin(TwoPi * 46.0f * t) * std::exp(-t * 6.0f) * 0.55f;
        // Several detuned clangs with staggered decays = plate falling apart.
        float clangs = 0.0f;
        const float partials[4] = { 233.0f, 371.0f, 587.0f, 941.0f };
        for (int i = 0; i < 4; ++i)
        {
            const float delay = 0.045f * (float)i;
            if (t < delay)
                continue;
            const float local = t - delay;
            clangs += std::sin(TwoPi * partials[i] * local) *
                      std::exp(-local * (9.0f + 3.0f * (float)i)) * 0.12f;
        }
        const float debris = noise * std::exp(-t * 4.5f) * 0.20f;
        return impact + clangs + debris;
    });

    // Lich cast: a rising reversed swell punctuated by a whispered chord.
    float lichSwellPhase = 0.0f;
    mLichCast = makeBuffer(0.85f, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / 0.85f);
        const float swellFreq = 190.0f + 520.0f * n * n;
        lichSwellPhase += TwoPi * swellFreq / (float)SampleRate;
        noise = 0.90f * noise + 0.10f * noiseDist(rng);
        const float swell = std::sin(lichSwellPhase) * n * n * 0.16f;
        const float chord =
            (std::sin(TwoPi * 311.1f * t) + 0.7f * std::sin(TwoPi * 466.2f * t) +
             0.5f * std::sin(TwoPi * 622.3f * t)) * std::exp(-t * 3.2f) * 0.10f;
        const float whisper = noise * std::min(1.0f, t / 0.3f) * 0.10f;
        const float fade = std::min(1.0f, (0.85f - t) / 0.18f);
        return (swell + chord + whisper) * fade;
    });

    // Lich ghost fire: a hollow wailing projectile rather than a fire hiss.
    float lichBoltPhase = 0.0f;
    mLichBolt = makeBuffer(0.52f, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / 0.52f);
        const float wailFreq = 620.0f - 260.0f * n +
                               18.0f * std::sin(TwoPi * 6.0f * t);
        lichBoltPhase += TwoPi * wailFreq / (float)SampleRate;
        noise = 0.84f * noise + 0.16f * noiseDist(rng);
        const float wail = std::sin(lichBoltPhase) * 0.20f;
        const float ghost = noise * std::exp(-t * 6.0f) * 0.14f;
        const float envelope = std::min(1.0f, t / 0.03f) *
                               std::min(1.0f, (0.52f - t) / 0.20f);
        return (wail + ghost) * envelope;
    });

    // Boss roar: sub-bass swell with a ragged upper harmonic layer.
    float bossRoarPhase = 0.0f;
    float bossGritPhase = 0.0f;
    mBossRoar = makeBuffer(1.70f, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / 1.70f);
        const float baseFreq = 46.0f + 12.0f * std::sin(TwoPi * 1.7f * t) -
                               10.0f * n;
        bossRoarPhase += TwoPi * baseFreq / (float)SampleRate;
        bossGritPhase += TwoPi * baseFreq * 3.02f / (float)SampleRate;
        const float sub = std::sin(bossRoarPhase) * 0.42f;
        const float grit = std::sin(bossGritPhase) * 0.10f;
        noise = 0.92f * noise + 0.08f * noiseDist(rng);
        const float rasp = noise * 0.13f;
        // Slow attack, long body, tail off at the end.
        const float attack = std::min(1.0f, t / 0.22f);
        const float fade = std::min(1.0f, (1.70f - t) / 0.55f);
        return (sub + grit + rasp) * attack * fade;
    });

    // Boss phase change: an ascending two-tone surge with a metallic edge.
    mBossPhase = makeBuffer(0.95f, [&](float t, int) -> float
    {
        const float n = std::min(1.0f, t / 0.95f);
        const float rootFreq = 130.8f * (1.0f + 0.35f * n);
        const float chord =
            (std::sin(TwoPi * rootFreq * t) +
             0.65f * std::sin(TwoPi * rootFreq * 1.5f * t) +
             0.45f * std::sin(TwoPi * rootFreq * 2.0f * t)) * 0.18f;
        noise = 0.75f * noise + 0.25f * noiseDist(rng);
        const float shiver = noise * std::exp(-t * 5.0f) * 0.14f;
        const float envelope = std::min(1.0f, t / 0.06f) *
                               std::min(1.0f, (0.95f - t) / 0.30f);
        return (chord + shiver) * envelope;
    });

    // Soul shard pickup: a short bright two-note chime.
    mPickup = makeBuffer(0.26f, [&](float t, int) -> float
    {
        float sum = 0.0f;
        const float notes[2] = { 1318.5f, 1975.5f };
        for (int i = 0; i < 2; ++i)
        {
            const float delay = 0.055f * (float)i;
            if (t < delay)
                continue;
            const float local = t - delay;
            sum += std::sin(TwoPi * notes[i] * local) *
                   std::exp(-local * (22.0f + 8.0f * (float)i)) * 0.16f;
        }
        noise = 0.35f * noise + 0.65f * noiseDist(rng);
        sum += noise * std::exp(-t * 90.0f) * 0.10f;
        return sum;
    });
}
