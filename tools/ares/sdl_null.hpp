// Silent stand-in for the SDL3 audio calls ares' ruby/audio/audio.cpp makes, so
// ares builds without SDL3 (Ubuntu 24.04 does not package it). Used only for the
// headless test harness: no sound is produced and output() never blocks, so the
// emulator runs unthrottled.
#pragma once
#include <cstdint>
#include <cstdlib>
using SDL_AudioDeviceID = std::uint32_t;
struct SDL_AudioStream { int unused; };
enum SDL_AudioFormat { SDL_AUDIO_F32 = 0x8120 };
struct SDL_AudioSpec { SDL_AudioFormat format; int channels; int freq; };
#define SDL_HINT_NO_SIGNAL_HANDLERS "SDL_NO_SIGNAL_HANDLERS"
#define SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES "SDL_AUDIO_DEVICE_SAMPLE_FRAMES"
#define SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK ((SDL_AudioDeviceID)0xFFFFFFFFu)
#define SDL_INIT_AUDIO 0x10u
#define SDL_AUDIO_FRAMESIZE(x) (4 * (x).channels)
inline bool SDL_SetHint(const char*, const char*) { return true; }
inline SDL_AudioDeviceID* SDL_GetAudioPlaybackDevices(int* count) { *count = 0; return nullptr; }
inline const char* SDL_GetAudioDeviceName(SDL_AudioDeviceID) { return "null"; }
inline void SDL_free(void* p) { std::free(p); }
inline bool SDL_ClearAudioStream(SDL_AudioStream*) { return true; }
inline int SDL_GetAudioStreamQueued(SDL_AudioStream*) { return 0; }
inline bool SDL_PutAudioStreamData(SDL_AudioStream*, const void*, int) { return true; }
inline bool SDL_InitSubSystem(std::uint32_t) { return true; }
inline std::uint32_t SDL_WasInit(std::uint32_t) { return SDL_INIT_AUDIO; }
inline void SDL_QuitSubSystem(std::uint32_t) {}
inline SDL_AudioStream* SDL_OpenAudioDeviceStream(SDL_AudioDeviceID, const SDL_AudioSpec*, void*, void*) {
  static SDL_AudioStream stream; return &stream;
}
inline SDL_AudioDeviceID SDL_GetAudioStreamDevice(SDL_AudioStream*) { return 1; }
inline bool SDL_ResumeAudioDevice(SDL_AudioDeviceID) { return true; }
inline void SDL_DestroyAudioStream(SDL_AudioStream*) {}
inline void SDL_CloseAudioDevice(SDL_AudioDeviceID) {}
