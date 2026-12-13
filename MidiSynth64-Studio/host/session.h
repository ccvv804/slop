#pragma once
#include "audio_output.h"
#include "virtual_midi.h"
#include <filesystem>
#include <thread>
namespace fs = std::filesystem;
using namespace Aica;
using Text = std::wstring;
using Path = fs::path;

struct Session {
    MidiEngine engine;
    MidiPlayer player{&engine};
    AudioOutput audio{&player};
    VirtualMidiServer midi{&engine};
    std::array<int, Parts> pins{};
    Aica::XgMode xgMode = Aica::XgMode::Auto;
    uint64_t muted = 0, groupMute = 0;
    int solo = -1, channel = 0, gain = 0, device[2] = {-1, -1};
    bool efx = true;
    bool gsEnabled = true, loose = false;
    bool limiter = true, linear = false, reverb = true;
    Path fontPath, supplementPath;
    Monitor meter;
    Session() {
        pins.fill(-1);
        engine.Reset();
    }
    bool HasFont() const { return engine.FontCount() > 0; }
    bool HasSong() const { return player.Duration() > 0; }
    void SetGs(bool enabled, bool allowBad) {
        player.Stop();
        gsEnabled = enabled;
        loose = allowBad;
        engine.GsOptions(enabled, allowBad);
        Tick();
    }
    void SetBank(Sf2Bank &&font, Path path, Path supplement = {}) {
        player.Stop();
        engine.SetFont(std::move(font));
        pins.fill(-1);
        fontPath = std::move(path);
        supplementPath = std::move(supplement);
    }
    uint64_t Silence() const { return solo < 0 ? (muted | groupMute) : (UINT64_MAX ^ (1ull << solo)); }
    void Apply() {
        engine.InsertEnabled(efx);
        engine.Settings(Silence(), gain, limiter, linear, reverb, solo < 0 ? muted & ~groupMute : 0);
    }
    void Toggle() {
        if (player.IsPlaying())
            player.TogglePause();
        else
            player.Play();
    }
    void Pin(int index) {
        MS64_Preset p{};
        if (index < 0)
            p.bank = p.program = -1;
        else if (!engine.FontInfo(index, p))
            return;
        if (engine.Pin(channel, p.bank, p.program))
            pins[channel] = index;
    }
    void Tick() {
        engine.Snapshot(meter, channel);
        if (solo < 0)
            muted &= meter.partMuteMask | groupMute;
    }
};
struct Exporter {
    MidiEngine engine;
    MidiPlayer player{&engine};
    std::thread worker;
    std::atomic<int> state{0};
    void Start(Session &s, const Path &path) {
        s.player.CloneTo(player);
        worker = std::thread([this, path] {
            try {
                state = player.Export(path) ? 1 : -1;
            } catch (...) {
                state = -1;
            }
        });
    }
    ~Exporter() {
        player.cancel = true;
        if (worker.joinable())
            worker.join();
    }
};
