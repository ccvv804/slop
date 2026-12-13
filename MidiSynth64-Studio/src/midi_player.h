#pragma once
#include "midi_engine.h"
#include <filesystem>
#include <string>
#include <vector>

namespace Aica {
struct MidiEvent {
    uint64_t frame;
    uint32_t tempo;
    uint8_t status, a, b;
    uint32_t packet = 0;
    uint8_t port = 0;
};
class MidiPlayer {
    MidiEngine *engine;
    std::mutex mutex;
    std::vector<MidiEvent> events;
    std::vector<std::vector<uint8_t>> packets;
    std::wstring title;
    size_t next = 0;
    void RenderLocked(int16_t *out, size_t frames);
    std::atomic<uint64_t> position{0};
    uint64_t duration = 0;
    unsigned portNotes[4]{};
    std::atomic<bool> playing{false}, paused{false};

  public:
    explicit MidiPlayer(MidiEngine *e) : engine(e) {}
    bool LoadFile(const std::filesystem::path &path);
    bool LoadMemory(const uint8_t *data, size_t size, const std::wstring &name);
    void CloneTo(MidiPlayer &p);
    void Seek(uint64_t frame);
    std::atomic<bool> repeat{false}, cancel{false};
    void Play();
    void Stop();
    void Unload();
    void TogglePause();
    void Render(int16_t *out, size_t frames);
    // Offline only, before starting the audio thread.
    bool Export(const std::filesystem::path &path);
    bool IsPlaying() const { return playing; }
    bool IsPaused() const { return paused; }
    uint64_t Position() const { return position; }
    unsigned Notes(unsigned port) const { return port < 4 ? portNotes[port] : 0; }
    uint64_t Duration() const { return duration; }
    const std::wstring &GetCurrentTitle() const { return title; }
};
} // namespace Aica
