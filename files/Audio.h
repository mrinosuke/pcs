#pragma once

// UI sound effects. Every sound is synthesized in code at startup (no audio files
// needed). To use your own sounds, drop WAV files into a "sounds" folder next to
// PCStation.exe, named like the entries in kSfxNames (move.wav, select.wav, boot.wav ...).
enum class Sfx {
    Move, Tab, Select, Back, Open, Close, Toggle, Error,
    Launch, Boot, Connect, Disconnect, Remove, Success,
    COUNT
};

namespace Audio {
    bool Init();                 // false = no audio device (app keeps working silently)
    void Shutdown();
    void Play(Sfx s, float gain = 1.0f, float pitch = 1.0f);
    void SetEnabled(bool on);
    void SetVolume(float v01);   // 0..1
}
