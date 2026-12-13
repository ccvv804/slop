#ifndef MIDISYNTH64_H
#define MIDISYNTH64_H
#include <stdint.h>
#include <stddef.h>
#if defined(MS64_BUILD_DLL)
#define MS64_API __declspec(dllexport)
#elif defined(MS64_STATIC)
#define MS64_API
#else
#define MS64_API __declspec(dllimport)
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef struct MS64 MS64;
enum { MS64_RATE = 44100, MS64_VOICES = 64, MS64_CHANNELS = 16 };

// Allocate one handle per synth. Serialize calls on each handle.
// The initial instruments are empty. All int functions except counts
// return 1 on success and 0 on failure.
MS64_API MS64 *ms64_create(void);
MS64_API void ms64_destroy(MS64 *s);
MS64_API const char *ms64_version(void);
MS64_API void ms64_reset(MS64 *s); // stop voices, retain instruments

// Copy signed mono PCM16 at 44100 Hz. Set drum=0 for melodic program 0..127,
// drum=1 for channel 10 key 0..127. Loop from loop_start to end, or -1 for
// one shot. root_key plays the original pitch. Configure before playback.
// Changing a sample stops all voices. Loaded PCM overrides SF2 and SKMB.
MS64_API int ms64_set_pcm(MS64 *s, int drum, int index, const int16_t *pcm,
                          int frames, int root_key, int loop_start);
// Optional legacy SKMB v1, 401 MPBs. Use trusted data only. No bank bundled.
MS64_API int ms64_load_bank(MS64 *s, const void *data, size_t size);
// Load SoundFont 2.x from a Windows path or a buffer (copied).
// Success replaces the previous SF2/SKMB and clears channel pins. PCM overrides remain.
// Failure leaves the current soundfont and playback intact.
MS64_API int ms64_load_sf2_file(MS64 *s, const wchar_t *path);
MS64_API int ms64_load_sf2(MS64 *s, const void *data, size_t size);
typedef struct MS64_Preset {
    int bank, program;
    char name[21]; // original 20-byte SoundFont name, NUL terminated
} MS64_Preset;
MS64_API int ms64_sf2_count(MS64 *s);
MS64_API int ms64_sf2_preset(MS64 *s, int index, MS64_Preset *out);
// Pin a channel (0..15) across reset/export, overriding MIDI program changes.
// Pass bank = program = -1 to restore MIDI selection.
MS64_API int ms64_sf2_pin(MS64 *s, int channel, int bank, int program);
MS64_API int ms64_midi(MS64 *s, const uint8_t *bytes, size_t count);
// Caller provides 2*frames int16_t samples, interleaved L,R.
MS64_API int ms64_render(MS64 *s, int16_t *stereo, size_t frames);
MS64_API int ms64_voices(MS64 *s);
MS64_API void ms64_volume(MS64 *s, int percent);
MS64_API void ms64_reverb(MS64 *s, int enabled);
// Synchronous SMF 0/1 export. Resets playback, never overwrites existing WAV.
MS64_API int ms64_export(MS64 *s, const wchar_t *midi, const wchar_t *wav);
#ifdef __cplusplus
}
#endif
#endif
