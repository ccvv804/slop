#include "midi_player.h"
#include <fstream>
#include <cstdio>
#include <cstring>

namespace Aica {
namespace {
struct BadMidi {};
void require(bool ok) {
    if (!ok)
        throw BadMidi{};
}
struct Span {
    const uint8_t *p, *end;
    size_t left() const { return end - p; }
    Span take(size_t n) {
        require(n <= left());
        auto start = p;
        p += n;
        return {start, p};
    }
    uint8_t byte() {
        require(p < end);
        return *p++;
    }
    uint32_t read(int size) {
        uint32_t x = 0;
        while (size--)
            x = (x << 8) | byte();
        return x;
    }
    uint32_t vlq() {
        uint32_t x = 0;
        for (int i = 0; i < 4; ++i) {
            auto v = byte();
            x = (x << 7) | (v & 127);
            if (v < 128)
                return x;
        }
        throw BadMidi{};
    }
    Span chunk(const char *tag) {
        require(!memcmp(take(4).p, tag, 4));
        return take(read(4));
    }
};
constexpr uint64_t MaxFrames = uint64_t(SAMPLE_RATE) * 60 * 60 * 6;
void parseSong(Span &file, std::vector<MidiEvent> &events, std::vector<std::vector<uint8_t>> &packets,
               uint64_t &base) {
    auto h = file.chunk("MThd");
    unsigned format = h.read(2), tracks = h.read(2), div = h.read(2);
    require(format <= 1 && tracks && (format || tracks == 1) && div);
    bool smpte = (div & 32768) != 0;
    int fps = 256 - (div >> 8);
    if (smpte)
        require((fps == 24 || fps == 25 || fps == 29 || fps == 30) && (div & 255));
    size_t start = events.size();
    bool notes = false;
    uint64_t endTick = 0;
    for (unsigned t = 0; t < tracks; ++t) {
        auto tr = file.chunk("MTrk");
        uint64_t tick = 0;
        uint8_t running = 0, port = 0;
        bool explicitPort = false;
        SysExBuffer buffers[4];
        size_t trackStart = events.size();
        bool eot = false;
        while (tr.left()) {
            tick += tr.vlq();
            require(events.size() < 2000000);
            auto status = tr.byte();
            if (status == 0xff) {
                auto type = tr.byte();
                auto value = tr.take(tr.vlq());
                if (type == 0x21 && value.left() == 1) {
                    port = value.byte();
                    explicitPort = true;
                }
                // Yamaha SMF sequencer-specific port prefix. An explicit FF 21 has precedence.
                if (!explicitPort && type == 0x7f && value.left() == 4 && value.p[0] == 0x43 &&
                    value.p[1] == 0 && value.p[2] == 1 && value.p[3] < 4)
                    port = value.p[3];
                // Roland Y4002 files use "PartA 1ch." / "PartB 16ch." without FF 21.
                if (!explicitPort && type == 3 && value.left() >= 10 && value.left() <= 11) {
                    std::string name(reinterpret_cast<const char *>(value.p), value.left());
                    for (int j = 1; j <= 16; j++)
                        if (name == "PartB " + std::to_string(j) + "ch.") {
                            port = 1;
                            for (auto k = trackStart; k < events.size(); ++k)
                                events[k].port = 1;
                        }
                }
                if (type == 0x2f) {
                    require(!value.left());
                    eot = true;
                    break;
                }
                if (type == 0x51) {
                    require(value.left() == 3);
                    auto tempo = value.read(3);
                    require(tempo != 0);
                    events.push_back({tick, tempo, 0, 0, 0});
                }
                continue;
            }
            if (status == 0xf0 || status == 0xf7) {
                auto fragment = tr.take(tr.vlq());
                if (port > 3)
                    continue;
                auto &sysex = buffers[port];
                auto complete = [&](const uint8_t *p, size_t n) {
                    if (p[0] != 0x43 && p[0] != 0x41 && p[0] != 0x7e && p[0] != 0x7f)
                        return;
                    require(packets.size() < 200000 && events.size() < 2000000);
                    events.push_back({tick, 0, 0xf0, 0, 0, uint32_t(packets.size()), port});
                    packets.emplace_back(p, p + n);
                };
                if (status == 0xf0)
                    sysex.feed(status, complete);
                while (fragment.left())
                    sysex.feed(fragment.byte(), complete);
                running = 0;
                continue;
            }
            if (port < 4)
                buffers[port].open = false;
            if (status < 128) {
                status = running;
                --tr.p;
            }
            require(status >= 128 && status < 240);
            running = status;
            uint8_t a = tr.byte(), b = 0;
            int type = status & 240;
            if (type != 0xc0 && type != 0xd0)
                b = tr.byte();
            require(a < 128 && b < 128);
            if (port > 3)
                continue;
            if (type == 0x90 && b)
                notes = true;
            events.push_back({tick, 0, status, a, b, 0, port});
        }
        require(eot);
        endTick = std::max(endTick, tick);
    }
    require(notes);
    events.push_back({endTick, 0, 0, 0, 0}); // release even if the file omitted note-offs
    std::stable_sort(events.begin() + start, events.end(),
                     [](auto &a, auto &b) { return a.frame < b.frame; });
    uint64_t last = 0;
    double frame = double(base), tempo = 500000;
    for (size_t i = start; i < events.size(); ++i) {
        auto &ev = events[i];
        double perTick =
            smpte ? 1.0 / ((fps == 29 ? 30000.0 / 1001 : fps) * (div & 255)) : tempo / (div * 1e6);
        frame += (ev.frame - last) * perTick * SAMPLE_RATE;
        require(frame <= MaxFrames);
        last = ev.frame;
        ev.frame = uint64_t(std::llround(frame));
        if (ev.tempo)
            tempo = ev.tempo;
    }
    base = events.back().frame;
}
} // namespace
bool MidiPlayer::LoadFile(const std::filesystem::path &path) {
    try {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        auto size = in.tellg();
        require(size > 0 && size <= 64 * 1024 * 1024);
        std::vector<uint8_t> data(static_cast<size_t>(size));
        in.seekg(0);
        require(bool(in.read(reinterpret_cast<char *>(data.data()), size)));
        return LoadMemory(data.data(), data.size(), path.filename().wstring());
    } catch (...) {
        return false;
    }
}
bool MidiPlayer::LoadMemory(const uint8_t *data, size_t size, const std::wstring &label) {
    try {
        require(data && size && size <= 64 * 1024 * 1024);
        Span file{data, data + size};
        std::vector<MidiEvent> parsed;
        std::vector<std::vector<uint8_t>> messages;
        uint64_t end = 0;
        for (;;) {
            parseSong(file, parsed, messages, end);
            while (file.left() && !*file.p)
                ++file.p;
            if (!file.left())
                break;
            // SegaKara JINGURU.MID contains successive, zero-padded SMFs.
            end += SAMPLE_RATE / 2;
            parsed.push_back({end, 0, 1, 0, 0});
        }
        auto name = label;
        std::lock_guard lock(mutex);
        playing = false;
        paused = false;
        title = std::move(name);
        events.swap(parsed);
        std::fill_n(portNotes, 4, 0);
        for (auto &ev : events)
            if ((ev.status & 240) == 0x90 && ev.b)
                ++portNotes[ev.port];
        packets.swap(messages);
        duration = end + 2 * SAMPLE_RATE;
        next = 0;
        position = 0;
        engine->Reset();
        return true;
    } catch (...) {
        return false;
    }
}
void MidiPlayer::CloneTo(MidiPlayer &p) {
    std::lock_guard lock(mutex);
    p.events = events;
    std::copy_n(portNotes, 4, p.portNotes);
    p.packets = packets;
    p.duration = duration;
    p.title = title;
    engine->CloneTo(*p.engine);
}
void MidiPlayer::Seek(uint64_t frame) {
    std::lock_guard lock(mutex);
    if (events.empty())
        return;
    frame = std::min(frame, duration - 1);
    bool hold = !playing || paused;
    playing = true;
    paused = false;
    engine->Reset();
    next = 0;
    // Chase earlier program/controller changes and held notes. Only render
    // the last second of audio so jumping through a long song stays responsive.
    uint64_t start = frame > SAMPLE_RATE ? frame - SAMPLE_RATE : 0;
    position = start;
    // Do not replay old percussion hits or note pairs that have already ended.
    // Track the latest outstanding key and pedal state on each channel.
    struct Key {
        uint8_t velocity = 0;
        bool down = false;
    };
    struct Chase {
        Key notes[128]{};
        bool pedal = false;
    };
    std::array<Chase, Parts> chase{};
    while (next < events.size() && events[next].frame < start) {
        const auto &ev = events[next++];
        if (ev.tempo)
            continue;
        if (ev.status <= 1) {
            chase = {};
            if (ev.status == 1)
                engine->Reset();
            continue;
        }
        if (ev.status == 0xf0) {
            uint64_t clear = engine->FileExclusive(packets[ev.packet], ev.port);
            for (int i = 0; i < Parts; ++i)
                if (clear & (1ull << i))
                    chase[i] = {};
            continue;
        }
        int type = ev.status & 240;
        uint64_t targets = engine->FileTargets(ev.status, ev.a, ev.port);
        for (int ch = 0; ch < Parts; ++ch) {
            if (!(targets & (1ull << ch)))
                continue;
            auto &c = chase[ch];
            if (type == 0x90 || type == 0x80) {
                auto &key = c.notes[ev.a];
                if (type == 0x90 && ev.b)
                    key = {ev.b, true};
                else {
                    key.down = false;
                    if (!c.pedal)
                        key.velocity = 0;
                }
                continue;
            }
            if (type == 0xb0) {
                if (ev.a == 64 || ev.a == 121)
                    c.pedal = ev.a == 64 && ev.b >= 64;
                if (ev.a == 64 || ev.a >= 120)
                    for (auto &key : c.notes) {
                        if (ev.a == 120 || (ev.a >= 123 && ev.a <= 127))
                            key.down = false;
                        if (ev.a == 120 || (!key.down && !c.pedal))
                            key.velocity = 0;
                    }
            }
            engine->FilePartEvent(ch, type, ev.a, ev.b);
        }
    }
    Monitor snapshot;
    engine->Snapshot(snapshot, 0);
    for (int ch = 0; ch < Parts; ++ch)
        if (!snapshot.drums[ch])
            for (int note = 0; note < 128; ++note) {
                const auto &key = chase[ch].notes[note];
                if (!key.velocity)
                    continue;
                engine->FilePartEvent(ch, 0x90, note, key.velocity);
                if (!key.down)
                    engine->FilePartEvent(ch, 0x80, note, 0);
            }
    int16_t scratch[2048];
    while (position < frame)
        RenderLocked(scratch, std::min<uint64_t>(1024, frame - position.load()));
    paused = hold;
}
void MidiPlayer::Play() {
    std::lock_guard lock(mutex);
    if (events.empty())
        return;
    engine->Reset();
    next = 0;
    position = 0;
    paused = false;
    playing = true;
}
void MidiPlayer::Stop() {
    std::lock_guard lock(mutex);
    playing = false;
    paused = false;
    position = 0;
    next = 0;
    engine->Reset();
}
void MidiPlayer::Unload() {
    std::lock_guard lock(mutex);
    playing = paused = false;
    repeat = false;
    position = next = duration = 0;
    title.clear();
    events.clear();
    packets.clear();
    std::fill_n(portNotes, 4, 0);
    engine->Reset();
}
void MidiPlayer::TogglePause() {
    std::lock_guard lock(mutex);
    if (playing)
        paused = !paused;
}
void MidiPlayer::Render(int16_t *out, size_t frames) {
    std::lock_guard lock(mutex);
    RenderLocked(out, frames);
}
void MidiPlayer::RenderLocked(int16_t *out, size_t frames) {
    if (paused) {
        std::fill_n(out, frames * 2, int16_t(0));
        return;
    }
    while (frames && playing) {
        uint64_t now = position;
        while (next < events.size() && events[next].frame <= now) {
            auto &ev = events[next++];
            if (ev.tempo)
                continue;
            if (ev.status == 0xf0)
                engine->FileExclusive(packets[ev.packet], ev.port);
            else if (ev.status == 0)
                engine->ReleaseSource(File);
            else if (ev.status == 1)
                engine->Reset();
            else
                engine->FileEvent(ev.status, ev.a, ev.b, ev.port);
        }
        auto until = next < events.size() ? events[next].frame : duration;
        size_t n = std::min<uint64_t>(frames, until - now);
        engine->Render(out, n);
        out += 2 * n;
        frames -= n;
        position = now + n;
        if (now + n >= duration) {
            if (repeat) {
                engine->Reset();
                position = 0;
                next = 0;
            } else {
                playing = false;
                engine->ReleaseSource(File, true);
            }
        }
    }
    if (frames)
        engine->Render(out, frames);
}
bool MidiPlayer::Export(const std::filesystem::path &path) {
    if (events.empty() || path.extension().empty() || _wcsicmp(path.extension().c_str(), L".wav"))
        return false;
    FILE *f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wbx") || !f)
        return false;
    uint32_t bytes = uint32_t(4 * duration);
    uint32_t header[] = {0x46464952,  36 + bytes,      0x45564157, 0x20746d66, 16,   0x20001,
                         SAMPLE_RATE, SAMPLE_RATE * 4, 0x100004,   0x61746164, bytes};
    bool ok = fwrite(header, 1, sizeof(header), f) == sizeof(header);
    Play();
    int16_t block[4096];
    while (ok && playing) {
        if (cancel) {
            ok = false;
            break;
        }
        size_t n = std::min<uint64_t>(2048, duration - position.load());
        Render(block, n);
        ok = fwrite(block, 4, n, f) == n;
    }
    if (fclose(f) != 0)
        ok = false;
    if (!ok) {
        Stop();
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    return ok;
}
} // namespace Aica
