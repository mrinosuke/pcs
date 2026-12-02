#include "Audio.h"
#include <SDL.h>
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace {

constexpr int   kRate      = 48000;
constexpr int   kMaxVoices = 24;
constexpr float kTwoPi     = 6.28318530718f;

const char* kSfxNames[(int)Sfx::COUNT] = {
    "move", "tab", "select", "back", "open", "close", "toggle", "error",
    "launch", "boot", "connect", "disconnect", "remove", "success"
};

// per-sound loudness (UI ticks quiet, big moments louder) - also applied to custom WAVs
const float kLevel[(int)Sfx::COUNT] = {
    0.42f, 0.45f, 0.65f, 0.55f, 0.50f, 0.45f, 0.50f, 0.65f,   // move tab select back open close toggle error
    0.75f, 0.70f, 0.55f, 0.55f, 0.60f, 0.60f                  // launch boot connect disconnect remove success
};

struct Voice {
    const std::vector<float>* buf = nullptr;
    double pos = 0.0;
    float  step = 1.0f;
    float  gain = 1.0f;
    bool   active = false;
};

SDL_AudioDeviceID g_dev = 0;
bool   g_ready   = false;
bool   g_enabled = true;
float  g_volume  = 0.7f;
Voice  g_voices[kMaxVoices];
std::vector<float> g_bank[(int)Sfx::COUNT];

// ---------------------------------------------------------------------------
// Tiny synth helpers
// ---------------------------------------------------------------------------
void Ensure(std::vector<float>& b, size_t n) { if (b.size() < n) b.resize(n, 0.0f); }

// Pitched tone with attack, exponential decay and optional harmonics.
void Tone(std::vector<float>& b, float start, float dur, float f0, float f1, float amp,
          float attack, float decay, float h2 = 0.0f, float h3 = 0.0f) {
    size_t s0 = (size_t)(start * kRate);
    size_t n  = (size_t)(dur * kRate);
    Ensure(b, s0 + n);
    float phase = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        float t = (float)i / kRate;
        float u = (float)i / (float)std::max<size_t>(n, 1);
        float f = f0 * std::pow(f1 / f0, u);                     // exponential glide
        phase += kTwoPi * f / kRate;
        float s = std::sin(phase) + h2 * std::sin(2.0f * phase) + h3 * std::sin(3.0f * phase);
        float env = std::min(1.0f, t / std::max(attack, 0.0005f)) * std::exp(-decay * t);
        float rel = std::min(1.0f, (dur - t) / 0.008f);          // 8 ms release - no clicks
        b[s0 + i] += s * env * std::max(rel, 0.0f) * amp;
    }
}

// Filtered noise "whoosh": low-pass coefficient glides from lp0 to lp1.
void Noise(std::vector<float>& b, float start, float dur, float amp, float lp0, float lp1) {
    size_t s0 = (size_t)(start * kRate);
    size_t n  = (size_t)(dur * kRate);
    Ensure(b, s0 + n);
    uint32_t rng = 0x1234567u + (uint32_t)s0;
    float y = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        rng = rng * 1664525u + 1013904223u;
        float w = ((rng >> 8) & 0xFFFF) / 32768.0f - 1.0f;
        float u = (float)i / (float)std::max<size_t>(n, 1);
        float a = lp0 + (lp1 - lp0) * u;
        y += a * (w - y);
        float env = std::sin(3.14159265f * u);                   // fade in + out
        b[s0 + i] += y * env * amp;
    }
}

void Normalize(std::vector<float>& b, float peakTarget = 0.8f) {
    float peak = 0.0f;
    for (float v : b) peak = std::max(peak, std::fabs(v));
    if (peak > peakTarget && peak > 0.0f) {
        float k = peakTarget / peak;
        for (float& v : b) v *= k;
    }
}

// Scale a buffer so its loudest sample hits `target` (boosts quiet sounds too).
void NormalizeTo(std::vector<float>& b, float target) {
    float peak = 0.0f;
    for (float v : b) peak = std::max(peak, std::fabs(v));
    if (peak > 0.0001f) {
        float k = target / peak;
        for (float& v : b) v *= k;
    }
}


// Bell tone: fundamental + inharmonic partials that decay faster than the
// fundamental - the "premium UI ding" recipe (v4 sound pass).
void Bell(std::vector<float>& b, float start, float dur, float freq, float amp, float decay) {
    Tone(b, start, dur, freq, freq, amp, 0.002f, decay, 0.0f, 0.0f);
    Tone(b, start, dur * 0.55f, freq * 2.76f, freq * 2.76f, amp * 0.28f, 0.001f, decay * 2.4f);
    Tone(b, start, dur * 0.32f, freq * 5.40f, freq * 5.40f, amp * 0.10f, 0.001f, decay * 4.0f);
}

void BuildSounds() {
    // ---- v4 sound pass: layered bells, soft sub support, airy whooshes.
    // Every sound stays fully synthesized (no audio files needed); custom
    // WAV overrides in the "sounds" folder still replace any of them.

    // Move: feather-soft tick with a tiny air click on top
    { auto& b = g_bank[(int)Sfx::Move];
      Tone(b, 0.0f, 0.045f, 1560, 1120, 0.26f, 0.001f, 70);
      Noise(b, 0.0f, 0.018f, 0.05f, 0.55f, 0.30f); }

    // Tab (sort / top bar): two-note glass tap, minor third up
    { auto& b = g_bank[(int)Sfx::Tab];
      Bell(b, 0.00f, 0.16f, 1046.5f, 0.20f, 26);
      Bell(b, 0.05f, 0.20f, 1318.5f, 0.17f, 22); }

    // Select: warm bell, perfect fifth up, gentle shimmer tail
    { auto& b = g_bank[(int)Sfx::Select];
      Bell(b, 0.00f, 0.42f, 659.25f, 0.27f, 10);
      Bell(b, 0.06f, 0.50f, 987.77f, 0.24f, 8);
      Tone(b, 0.06f, 0.30f, 329.6f, 329.6f, 0.07f, 0.004f, 12); }

    // Back: soft falling blip, rounder than v3 (less "beep")
    { auto& b = g_bank[(int)Sfx::Back];
      Tone(b, 0.0f, 0.16f, 690, 415, 0.27f, 0.003f, 19, 0.10f);
      Tone(b, 0.0f, 0.16f, 345, 208, 0.12f, 0.003f, 19); }

    // Open panel: rising airy whoosh + soft major lift
    { auto& b = g_bank[(int)Sfx::Open];
      Noise(b, 0.0f, 0.30f, 0.20f, 0.015f, 0.42f);
      Tone(b, 0.0f, 0.28f, 320, 960, 0.10f, 0.05f, 6);
      Bell(b, 0.10f, 0.26f, 1568.0f, 0.06f, 14); }

    // Close panel: falling whoosh + low settle
    { auto& b = g_bank[(int)Sfx::Close];
      Noise(b, 0.0f, 0.25f, 0.18f, 0.42f, 0.015f);
      Tone(b, 0.0f, 0.22f, 880, 290, 0.10f, 0.01f, 9); }

    // Toggle: two-stage mechanical click (down + spring back)
    { auto& b = g_bank[(int)Sfx::Toggle];
      Tone(b, 0.0f, 0.035f, 2050, 1600, 0.24f, 0.001f, 100);
      Tone(b, 0.028f, 0.045f, 1250, 980, 0.16f, 0.001f, 80);
      Noise(b, 0.0f, 0.02f, 0.06f, 0.5f, 0.2f); }

    // Error: two low, soft "no" notes (buzz removed, harmonics tamed)
    { auto& b = g_bank[(int)Sfx::Error];
      Tone(b, 0.00f, 0.12f, 220.0f, 207.0f, 0.28f, 0.003f, 17, 0.25f, 0.08f);
      Tone(b, 0.13f, 0.16f, 185.0f, 164.0f, 0.28f, 0.003f, 15, 0.25f, 0.08f); }

    // Launch: rising arpeggio into a bright chord hit + whoosh + sub swell
    { auto& b = g_bank[(int)Sfx::Launch];
      const float notes[4] = { 523.25f, 659.25f, 783.99f, 1046.5f };
      for (int i = 0; i < 4; ++i)
          Bell(b, 0.07f * i, 0.42f, notes[i], 0.17f, 7);
      Bell(b, 0.28f, 0.65f, 1318.5f, 0.15f, 5);
      Tone(b, 0.28f, 0.60f, 659.25f, 659.25f, 0.10f, 0.003f, 5, 0.2f);
      Noise(b, 0.0f, 0.65f, 0.15f, 0.01f, 0.50f);
      Tone(b, 0.0f, 0.70f, 110, 330, 0.17f, 0.15f, 3); }

    // Boot: the PC Station chime - swelling C-major pad, sub root, sparkles
    { auto& b = g_bank[(int)Sfx::Boot];
      const float chord[5] = { 261.63f, 329.63f, 392.0f, 523.25f, 659.25f };
      for (int i = 0; i < 5; ++i)
          Tone(b, 0.05f * i, 2.7f, chord[i], chord[i], 0.12f, 0.38f, 1.35f, 0.18f);
      Tone(b, 0.0f, 2.5f, 65.4f, 65.4f, 0.20f, 0.50f, 1.15f);
      Tone(b, 0.0f, 2.5f, 130.8f, 130.8f, 0.10f, 0.45f, 1.25f);
      const float sparkle[4] = { 1046.5f, 1318.5f, 1568.0f, 2093.0f };
      for (int i = 0; i < 4; ++i)
          Bell(b, 0.55f + 0.16f * i, 0.55f, sparkle[i], 0.055f, 7);
      Noise(b, 0.0f, 1.3f, 0.045f, 0.02f, 0.20f); }

    // Controller connected: friendly major-third rise
    { auto& b = g_bank[(int)Sfx::Connect];
      Bell(b, 0.00f, 0.18f, 783.99f, 0.22f, 15);
      Bell(b, 0.085f, 0.28f, 1046.5f, 0.22f, 11); }

    // Controller disconnected: gentle fall
    { auto& b = g_bank[(int)Sfx::Disconnect];
      Bell(b, 0.00f, 0.16f, 1046.5f, 0.20f, 15);
      Bell(b, 0.085f, 0.28f, 698.5f, 0.20f, 11); }

    // Remove: soft thud + brushed noise (less harsh than v3)
    { auto& b = g_bank[(int)Sfx::Remove];
      Noise(b, 0.0f, 0.12f, 0.16f, 0.38f, 0.05f);
      Tone(b, 0.0f, 0.22f, 280, 82, 0.32f, 0.002f, 16, 0.15f); }

    // Success: bright two-bell confirmation
    { auto& b = g_bank[(int)Sfx::Success];
      Bell(b, 0.00f, 0.36f, 1046.5f, 0.21f, 10);
      Bell(b, 0.075f, 0.48f, 1568.0f, 0.20f, 8); }

    for (int i = 0; i < (int)Sfx::COUNT; ++i) NormalizeTo(g_bank[i], kLevel[i]);
}

// Optional user override: sounds\<name>.wav next to the exe.
bool LoadCustomWav(const std::string& path, std::vector<float>& out) {
    SDL_AudioSpec spec;
    Uint8* data = nullptr;
    Uint32 len = 0;
    if (!SDL_LoadWAV(path.c_str(), &spec, &data, &len)) return false;
    SDL_AudioStream* st = SDL_NewAudioStream(spec.format, spec.channels, spec.freq,
                                             AUDIO_F32SYS, 1, kRate);
    if (!st) { SDL_FreeWAV(data); return false; }
    bool ok = (SDL_AudioStreamPut(st, data, (int)len) == 0);
    SDL_AudioStreamFlush(st);
    int avail = SDL_AudioStreamAvailable(st);
    avail = std::min(avail, kRate * 10 * (int)sizeof(float));   // max 10 s
    if (ok && avail > 0) {
        out.assign((size_t)avail / sizeof(float), 0.0f);
        SDL_AudioStreamGet(st, out.data(), avail);
    } else {
        ok = false;
    }
    SDL_FreeAudioStream(st);
    SDL_FreeWAV(data);
    if (ok) Normalize(out, 0.9f);
    return ok && !out.empty();
}

void LoadCustomOverrides() {
    char exe[MAX_PATH] = {};
    if (!::GetModuleFileNameA(nullptr, exe, MAX_PATH)) return;
    std::string dir(exe);
    size_t slash = dir.find_last_of("\\/");
    if (slash == std::string::npos) return;
    dir = dir.substr(0, slash) + "\\sounds\\";
    for (int i = 0; i < (int)Sfx::COUNT; ++i) {
        std::vector<float> custom;
        if (LoadCustomWav(dir + kSfxNames[i] + ".wav", custom)) {
            NormalizeTo(custom, kLevel[i]);
            g_bank[i] = std::move(custom);
        }
    }
}

void SDLCALL AudioCallback(void*, Uint8* stream, int len) {
    float* out = reinterpret_cast<float*>(stream);
    const int frames = len / (int)(sizeof(float) * 2);
    std::fill(out, out + frames * 2, 0.0f);

    const float master = g_enabled ? g_volume : 0.0f;
    for (Voice& v : g_voices) {
        if (!v.active || !v.buf) continue;
        const std::vector<float>& b = *v.buf;
        const double last = (double)b.size() - 1.0;
        for (int i = 0; i < frames; ++i) {
            if (v.pos >= last) { v.active = false; break; }
            size_t i0 = (size_t)v.pos;
            float frac = (float)(v.pos - (double)i0);
            float s = (b[i0] + (b[i0 + 1] - b[i0]) * frac) * v.gain * master;
            out[i * 2]     += s;
            out[i * 2 + 1] += s;
            v.pos += v.step;
        }
    }
    for (int i = 0; i < frames * 2; ++i) out[i] = std::tanh(out[i]);   // soft clip
}

} // namespace

namespace Audio {

bool Init() {
    if (g_ready) return true;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;

    BuildSounds();
    LoadCustomOverrides();

    SDL_AudioSpec want = {}, have = {};
    want.freq = kRate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = AudioCallback;
    g_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (g_dev == 0) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    SDL_PauseAudioDevice(g_dev, 0);
    g_ready = true;
    return true;
}

void Shutdown() {
    if (!g_ready) return;
    SDL_CloseAudioDevice(g_dev);
    g_dev = 0;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    g_ready = false;
}

void Play(Sfx s, float gain, float pitch) {
    if (!g_ready || !g_enabled || (int)s < 0 || (int)s >= (int)Sfx::COUNT) return;
    const std::vector<float>& buf = g_bank[(int)s];
    if (buf.size() < 2) return;

    SDL_LockAudioDevice(g_dev);
    Voice* slot = nullptr;
    for (Voice& v : g_voices) if (!v.active) { slot = &v; break; }
    if (!slot) slot = &g_voices[0];              // steal the first voice if all are busy
    slot->buf = &buf;
    slot->pos = 0.0;
    slot->step = std::clamp(pitch, 0.25f, 4.0f);
    slot->gain = gain;
    slot->active = true;
    SDL_UnlockAudioDevice(g_dev);
}

void SetEnabled(bool on) { g_enabled = on; }
void SetVolume(float v01) { g_volume = std::clamp(v01, 0.0f, 1.0f); }

} // namespace Audio
