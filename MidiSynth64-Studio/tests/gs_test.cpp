#include "fixture.h"
#include <cstdio>
#include <fstream>
#include <cstring>
#include <chrono>
using Bytes = std::vector<uint8_t>;
static int checked = 0;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        ++checked;                                                                                           \
        if (!(x)) {                                                                                          \
            printf("Failed at line %d: %s\n", __LINE__, #x);                                                 \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)
Bytes dt1(int a, int b, int c, Bytes data) {
    Bytes v = {0xf0, 0x41, 0x10, 0x42, 0x12, uint8_t(a), uint8_t(b), uint8_t(c)};
    v.insert(v.end(), data.begin(), data.end());
    int sum = 0;
    for (size_t i = 5; i < v.size(); i++)
        sum += v[i];
    v.push_back(uint8_t((-sum) & 127));
    v.push_back(0xf7);
    return v;
}
Bytes makeFile(bool corrupt = false) {
    Bytes x = dt1(64, 0, 4, {0});
    if (corrupt)
        x[9] ^= 1;
    // Format 0. The second fragment arrives after 500 ms. A second
    // complete F0 packet inside an F7 escape restores level at 1 second.
    Bytes track = {0, 0x90, 60, 100, 0, 0xf0, 4};
    track.insert(track.end(), x.begin() + 1, x.begin() + 5);
    track.insert(track.end(), {96, 0xf7, 6});
    track.insert(track.end(), x.begin() + 5, x.end());
    x = dt1(64, 0, 4, {127});
    track.insert(track.end(), {96, 0xf7, 11});
    track.insert(track.end(), x.begin(), x.end());
    track.insert(track.end(), {96, 0x80, 60, 0, 0, 0xff, 0x2f, 0});
    Bytes f = {'M', 'T', 'h', 'd', 0,   0,   0,   6, 0, 0, 0,
               1,   0,   96,  'M', 'T', 'r', 'k', 0, 0, 0, uint8_t(track.size())};
    f.insert(f.end(), track.begin(), track.end());
    return f;
}
int wmain(int argc, wchar_t **argv) {
    TestSession s;
    auto &e = s.engine;
    auto &p = s.player;
    auto &m = s.meter;
    auto send = [&](Bytes msg, int source = Pipe) {
        e.ProcessMidiPacket(msg.data(), msg.size(), source);
        s.Tick();
    };
    auto write = [&](int b, int c, Bytes data) { send(dt1(64, b, c, data)); };
    auto reset = dt1(64, 0, 127, {0});
    auto map = dt1(64, 26, 21, {2});
    auto render = [&](int frames) {
        std::vector<int16_t> pcm(2 * frames);
        p.Render(pcm.data(), frames);
        s.Tick();
        return pcm;
    };
    auto sound = [](const auto &pcm) {
        return std::any_of(pcm.begin(), pcm.end(), [](int16_t v) { return v != 0; });
    };
    CHECK(reset[9] == 65 && map[9] == 15);
    send({0x90, 60, 100});
    CHECK(m.count == 1);
    send(reset);
    CHECK(m.gs && m.count == 0 && m.stats.accepted == 1 && m.drums[9] == 1 && m.drums[10] == 0);
    for (size_t i = 0; i < map.size(); ++i) {
        send({map[i]});
        send({0xf8});
        if (i + 1 < map.size())
            CHECK(!m.drums[10]);
    }
    CHECK(m.drums[10] == 2 && m.preset[10] == 5);
    send({0x9a, 36, 100, 0x8a, 36, 0});
    CHECK(sound(render(2048)) && m.level[10] > 0);
    write(16, 21, {0});
    CHECK(!m.drums[9] && m.preset[9] == 0);
    send(reset);
    auto bad = map;
    bad[9] ^= 5;
    send(bad);
    CHECK(!m.drums[10] && m.stats.bad == 1);
    auto foreign = map;
    foreign[3] = 0x43;
    send(foreign);
    CHECK(!m.drums[10]);
    send({0xf0, 0x41, 0x10, 0x42, 0x12, 64, 26});
    send({0x91, 60, 99});
    CHECK(m.count == 1 && !m.drums[10]);
    send(Bytes(map.begin(), map.begin() + 6));
    send(Bytes(map.begin() + 6, map.end()), WinInput);
    CHECK(!m.drums[10]);
    send(Bytes(map.begin() + 6, map.end()));
    CHECK(m.drums[10] == 2);
    Bytes large(600, 0);
    large.front() = 0xf0;
    large.back() = 0xf7;
    send(large);
    send(reset);
    CHECK(!m.drums[10]);
    write(0, 4, {43, 127});
    CHECK(m.master == 127 && m.stats.skipped == 1);
    write(17, 0, {1, 0});
    CHECK(m.preset[0] == 4);
    write(17, 0, {6, 0});
    CHECK(m.preset[0] == 0);
    write(17, 25, {80, 64, 64, 1, 60, 72});
    CHECK(m.levels[0] == 80 && m.pan[0] == 1);
    send({0x90, 59, 100});
    CHECK(m.count == 0);
    send({0x90, 60, 100});
    CHECK(sound(render(2048)) && m.lr[0] > m.lr[1] * 10);
    write(0, 4, {0});
    CHECK(!sound(render(2048)) && e.GetMasterVolume() == 100);
    send({0x7f, 0x7f});
    CHECK(m.master == 0);
    send({0xf0, 0x7f, 0x7f, 4, 1, 0, 127, 0xf7});
    CHECK(m.master == 127);
    send(reset);
    write(17, 2, {3});
    write(20, 2, {16});
    send({0x90, 60, 100});
    CHECK(m.count == 0);
    send({0x93, 60, 80});
    CHECK(m.count == 1 && m.keys[60]);
    write(17, 8, {0});
    CHECK(m.count == 0);
    send({0x93, 60, 80});
    CHECK(m.count == 0);
    send(reset);
    write(17, 5, {0});
    send({0xc0, 48});
    CHECK(m.program[0] == 0);
    send(reset);
    send(map);
    send(dt1(65, 0x18, 36, {0}));
    send({0x9a, 36, 110});
    CHECK(!m.count);
    send({0x99, 36, 110});
    CHECK(m.count == 1);
    send(reset);
    send(map);
    send({0xba, 99, 26, 98, 36, 6, 0, 0x9a, 36, 100});
    CHECK(!sound(render(1024)));
    send({0xf0, 0x7e, 0x7f, 9, 1, 0xf7});
    CHECK(!m.gs && m.gm && m.drums[10] == 0);
    send({0xb0, 0, 1, 0xc0, 0});
    CHECK(m.preset[0] == 0);
    send(reset);
    send({0xb0, 0, 1, 0xc0, 0});
    CHECK(m.preset[0] == 4);
    s.reverb = false;
    s.Apply();
    auto cycles = [&]() {
        send({0x90, 60, 50});
        auto pcm = render(4410);
        int count = 0;
        for (size_t i = 2; i < pcm.size(); i += 2)
            count += pcm[i] > 0 && pcm[i - 2] <= 0;
        return count;
    };
    send(reset);
    CHECK(cycles() == 25);
    send(reset);
    write(0, 5, {76});
    CHECK(cycles() == 50);
    send(reset);
    write(17, 22, {52});
    CHECK(cycles() == 13);
    send(reset);
    write(17, 0x40, {114, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64});
    CHECK(cycles() == 26);
    send(reset);
    send({0x90, 60, 90});
    auto plain = render(15000);
    send(reset);
    write(17, 0x21, {100});
    send({0x90, 60, 90});
    CHECK(plain != render(15000));
    send(reset);
    write(17, 0x21, {100});
    write(1, 0x3a, {0});
    send({0x90, 60, 90});
    CHECK(plain == render(15000));
    s.reverb = true;
    s.Apply();
    send(reset);
    write(1, 0x33, {0});
    send({0x90, 60, 90});
    CHECK(plain == render(15000));
    send(reset);
    write(1, 0x30, {2});
    write(1, 0x33, {110, 82});
    send({0x90, 60, 90});
    CHECK(plain != render(15000));
    send(reset);
    CHECK(e.Pin(1, 0, 48));
    send(reset);
    CHECK(m.preset[1] == 3);
    e.Pin(1, -1, -1);
    for (bool corrupt : {false, true}) {
        auto smf = makeFile(corrupt);
        CHECK(p.LoadMemory(smf.data(), smf.size(), L"split.mid"));
        p.Play();
        CHECK(sound(render(22050)) && m.master == 127);
        CHECK(sound(render(22050)) == corrupt && m.master == (corrupt ? 127 : 0));
        CHECK(sound(render(2048)) && m.master == 127 && m.stats.bad == unsigned(corrupt));
    }
    s.SetGs(true, true);
    send(bad);
    CHECK(m.stats.bad == 1 && !m.drums[10]);
    p.Play();
    render(22050);
    CHECK(!sound(render(22050)) && m.stats.recovered == 1);
    s.SetGs(false, false);
    send(map);
    CHECK(!m.drums[10]);
    s.SetGs(true, false);
    send(dt1(0, 0, 127, {1}));
    CHECK(m.gs && m.stats.accepted == 1);
    write(17, 0x19, {0, 64, 64, 5, 80, 20});
    CHECK(m.levels[0] == 0);
    write(17, 0x19, {78, 64, 64, 22, 40, 80, 111});
    CHECK(m.levels[0] == 0 && m.stats.skipped == 1);
    send(reset);
    write(17, 0x16, {76});
    write(0, 5, {52});
    CHECK(cycles() == 25);
    send(reset);
    write(0, 0, {0, 7, 14, 8});
    CHECK(cycles() == 27);
    send(reset);
    write(0, 0, {0, 16, 0, 0});
    CHECK(cycles() == 25);
    send(reset);
    write(0, 6, {127});
    send({0x90, 60, 100});
    s.reverb = false;
    s.Apply();
    render(6000);
    CHECK(m.lr[1] > 0 && m.lr[0] == 0);
    send(reset);
    write(0x21, 0x10, {76});
    send({0xe0, 127, 127});
    CHECK(cycles() == 50);
    send(reset);
    write(17, 2, {1});
    send({0x91, 60, 100});
    CHECK(m.count == 2);
    send({0x81, 60, 0});
    render(44100);
    CHECK(m.count == 0);
    send(reset);
    write(0x11, 0x0c, {0});
    send({0xb0, 7, 0});
    CHECK(m.levels[0] == 100);
    send(reset);
    write(0x11, 0x13, {0});
    send({0x90, 60, 100, 62, 100});
    CHECK(m.count == 1);
    send(reset);
    CHECK(e.SetPolyphony(64));
    write(0x01, 0x10, {0, 1});
    send({0x90, 60, 100});
    for (int j = 0; j < 90; ++j)
        send({0x91, uint8_t(j), 100});
    CHECK(m.count == 64 && m.keys[60] && m.stats.steals == 27 && m.stats.peakVoices == 64);
    CHECK(e.SetPolyphony(DEFAULT_VOICES));
    send(reset);
    write(0x21, 0x25, {110});
    send({0xd0, 127, 0x90, 60, 90});
    CHECK(plain != render(15000));
    send(reset);
    send({0xb0, 99, 1, 98, 32, 6, 5, 0x90, 60, 90});
    CHECK(plain != render(15000));
    send(reset);
    send(map);
    send(dt1(65, 0x12, 36, {0, 0}));
    send({0x9a, 36, 100, 37, 110});
    CHECK(!sound(render(3000)));
    send(reset);
    send({0x9a, 36, 90});
    CHECK(m.preset[10] == 0);
    s.reverb = true;
    s.Apply();
    s.SetGs(true, false);
    CHECK(s.GsDemo());
    p.Play();
    auto early = render(24000);
    CHECK(m.gs && m.stats.accepted == 13 && !m.stats.bad && !m.stats.skipped && m.drums[10] == 2);
    CHECK(m.rev == 76 && m.chorus == 64 && m.pan[2] == 88);
    p.Seek(6 * SAMPLE_RATE);
    CHECK(sound(render(2048)) && m.drums[10] == 2 && m.pan[2] == 25 && m.stats.accepted == 14);
    p.repeat = true;
    p.Seek(p.Duration() - 50);
    render(100);
    CHECK(m.gs && !m.drums[10] && m.stats.accepted == 1);
    p.repeat = false;
    p.Play();
    auto expected = render(int(p.Duration()));
    CHECK(sound(expected));
    Path wav = L"export-gs-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
               std::to_wstring(GetTickCount64()) + L".wav";
    CHECK(!fs::exists(wav));
    Exporter out;
    out.Start(s, wav);
    out.worker.join();
    CHECK(out.state == 1 && fs::file_size(wav) == expected.size() * 2 + 44);
    std::ifstream file(wav, std::ios::binary);
    file.seekg(44);
    std::vector<int16_t> actual(expected.size());
    CHECK(file.read(reinterpret_cast<char *>(actual.data()), actual.size() * 2) && actual == expected);
    file.close();
    fs::remove(wav);
    // A drum map can be installed before its first program change.
    s.SetGs(true, false);
    send(reset);
    send(map);
    send(dt1(0x49, 0x1e, 0, {4, 5, 4, 12}));
    CHECK(m.names[1][0] == 'E' && m.names[1][1] == 'L');
    send(dt1(0x49, 0x1c, 72, {0, 0, 1, 1}));
    send({0xca, 24, 0x9a, 36, 100});
    CHECK(!m.count && m.stats.bulk == 2 && m.names[1][0] == 'E');
    send({0x9a, 37, 100});
    CHECK(m.count == 1);
    send({0xca, 0});
    CHECK(m.names[1][0] == 0);
    send(dt1(0x41, 0x10, 0, {'K', 'I', 'T'}));
    CHECK(m.names[1][0] == 'K' && m.names[1][2] == 'T');
    send(dt1(0x49, 0x1e, 0, {5, 1, 5, 16}));
    CHECK(m.names[1][0] == 'K' && m.stats.skipped == 1);
    send(dt1(0x49, 0x1c, 72, {0, 0, 1, 2}));
    send(dt1(0x49, 0x10, 1, {1, 2}));
    send(dt1(0x49, 0x1e, 24, {1, 2}));
    CHECK(m.stats.skipped == 4);
    send(reset);
    send(dt1(0x49, 2, 0, Bytes(128, 0)));
    send({0x99, 36, 100});
    CHECK(!sound(render(2048)));
    send(reset);
    send(dt1(0x49, 3, 0, {7, 15}));
    CHECK(m.stats.bulk == 4);
    for (int mode = 0; mode < 3; mode++) {
        send(reset);
        write(17, 0x14, {uint8_t(mode)});
        send({0x90, 60, 90, 60, 90, 60, 90});
        CHECK(m.count == mode + 1 && m.assign[0] == mode);
    }
    send(reset);
    write(17, 0x17, {8, 0});
    CHECK(cycles() == 25);
    send(reset);
    write(17, 0x17, {15, 8});
    CHECK(cycles() > 25);
    send(reset);
    send({0x90, 60, 90});
    render(2048);
    auto sustained = render(4096);
    send(reset);
    send({0x90, 60, 90});
    render(2048);
    send({0xb0, 99, 1, 98, 32, 6, 10});
    CHECK(m.cutoff[0] == -54 && m.stats.nrpn == 1 && m.count == 1);
    auto filtered = render(4096);
    CHECK(filtered != sustained && sound(filtered));
    send(reset);
    send({0x90, 60, 90});
    render(2048);
    write(17, 0x32, {10});
    CHECK(render(4096) == filtered);
    send(reset);
    send({0x90, 60, 90});
    render(2048);
    send({0xb0, 67, 127});
    CHECK(render(4096) != sustained);
    send(reset);
    send({0x90, 60, 90, 0xb0, 66, 127, 0x80, 60, 0});
    render(88200);
    CHECK(m.count == 1);
    send({0xb0, 66, 0});
    render(88200);
    CHECK(!m.count);
    send(reset);
    send({0xb0, 65, 127, 5, 90, 84, 48});
    CHECK(cycles() < 18 && m.stats.glides == 1);
    send(reset);
    write(17, 0x10, {0});
    send({0xb0, 65, 127, 5, 90, 84, 48});
    CHECK(cycles() == 25 && m.stats.glides == 1);
    send(reset);
    send({0xb0, 91, 127, 0x90, 60, 90});
    auto normal = render(26000);
    send(reset);
    write(1, 0x36, {127});
    send({0xb0, 91, 127, 0x90, 60, 90});
    CHECK(normal != render(26000) && m.stats.skipped == 4);
    CHECK(s.GsDemo());
    send(reset);
    write(0x21, 0x20, {76});
    send({0xd0, 127});
    CHECK(cycles() == 50);
    send(reset);
    write(0x21, 0x40, {52});
    write(0x11, 0x1f, {74});
    send({0xb0, 74, 127});
    CHECK(cycles() == 13);
    send(reset);
    write(0x21, 0x32, {0});
    send({0x90, 60, 90, 0xa0, 60, 127});
    CHECK(!sound(render(1024)));
    send({0x90, 62, 90});
    CHECK(sound(render(1024)));
    send(reset);
    write(0x21, 0x28, {80});
    send({0xd0, 127, 0x90, 60, 90});
    CHECK(plain != render(15000));
    send(reset);
    write(0x11, 7, {0});
    write(0x21, 0x32, {0});
    send({0x90, 60, 90, 0xa0, 60, 127});
    CHECK(sound(render(1024)));
    CHECK(s.GsDemo());
    s.SetGs(true, false);
    s.reverb = false;
    s.Apply();
    send(dt1(0, 0, 127, {0}));
    CHECK(!m.dual && m.drums[9] == 1 && m.drums[25] == 1);
    send({0xc0, 48, 0x90, 60, 100}, PipeB);
    send({0x90, 60, 100});
    CHECK(m.program[16] == 48 && !m.program[0] && m.active[0] == 1 && m.active[1] > 0);
    send({0x80, 60, 0});
    render(30000);
    CHECK(!m.active[0] && m.active[1]);
    send(dt1(0x50, 17, 25, {33}));
    CHECK(m.levels[16] == 33 && m.levels[0] == 100);
    send(dt1(0x50, 17, 25, {44}), PipeB);
    send(dt1(0x40, 17, 25, {55}), PipeB);
    CHECK(m.levels[0] == 44 && m.levels[16] == 55);
    int voicesB = m.active[1];
    send(dt1(0x51, 8, 36, {0}));
    send({0x99, 36, 90}, PipeB);
    CHECK(m.active[1] == voicesB);
    send({0x99, 36, 90});
    CHECK(m.active[0] && m.active[1] == voicesB);
    send(dt1(0, 1, 17, {0}));
    send(reset);
    CHECK(m.ports[16] == 0);
    send({0xb0, 7, 31});
    CHECK(m.levels[16] == 31 && m.levels[0] == 31);
    send(dt1(0, 1, 17, {1, 2}));
    CHECK(m.ports[16] == 0);
    send(dt1(0, 1, 17, {1}));
    send({0x9f, 60, 114}, PipeB);
    CHECK(m.active[1] == 1);
    s.muted = 0x80000000u;
    s.Apply();
    CHECK(!sound(render(1024)));
    s.muted = 0;
    s.Apply();
    CHECK(sound(render(1024)));
    CHECK(e.Pin(31, 0, 48));
    s.Tick();
    CHECK(m.preset[31] == 3 && m.preset[15] == 0);
    e.Pin(31, -1, -1);
    send(dt1(0, 0, 127, {1}));
    CHECK(m.dual);
    send(dt1(0x40, 0, 4, {0}), PipeB);
    send({0x90, 60, 100}, PipeB);
    CHECK(!sound(render(2048)) && m.master == 127);
    send({0x90, 60, 100});
    CHECK(sound(render(2048)));
    send(reset, PipeB);
    CHECK(m.active[0] == 1 && !m.active[1]);
    send(dt1(0, 0, 127, {0}));
    CHECK(!m.dual && !m.count);
    // Interleaved running status and fragmented SysEx across two ports.
    auto msgB = dt1(64, 17, 25, {23});
    send(Bytes(msgB.begin(), msgB.begin() + 6), PipeB);
    send({0xb0, 7, 77});
    send(Bytes(msgB.begin() + 6, msgB.end()), PipeB);
    send({10, 9});
    CHECK(m.levels[0] == 77 && m.levels[16] == 23 && m.pan[0] == 9 && m.pan[16] == 64);
    // Port changes within a format 0 track override the Roland track name.
    Bytes track = {0,   255, 3,    10, 'P',  'a',  'r',  't', 'B', ' ', '1', 'c',  'h', '.', 0,
                   255, 33,  1,    0,  0,    0x90, 60,   90,  0,   255, 33,  1,    1,   0,   0xc0,
                   48,  0,   0x90, 60, 100,  0,    255,  33,  1,   0,   96,  0x80, 60,  0,   0,
                   255, 33,  1,    1,  0x84, 64,   0x80, 60,  0,   0,   255, 47,   0};
    Bytes ports = {'M', 'T', 'h', 'd', 0,   0,   0,   6, 0, 0, 0,
                   1,   0,   96,  'M', 'T', 'r', 'k', 0, 0, 0, uint8_t(track.size())};
    ports.insert(ports.end(), track.begin(), track.end());
    CHECK(p.LoadMemory(ports.data(), ports.size(), L"ports.mid") && p.Notes(0) == 1 && p.Notes(1) == 1);
    p.Play();
    render(512);
    CHECK(m.active[0] && m.active[1] && m.program[16] == 48);
    p.Seek(2 * SAMPLE_RATE);
    render(512);
    CHECK(!m.active[0] && m.active[1] && m.program[16] == 48);
    p.repeat = true;
    p.Seek(p.Duration() - 100);
    render(600);
    CHECK(m.active[0] && m.active[1]);
    p.repeat = false;
    p.Stop();
    // Echo timing, EQ bypass and invalid multi-byte writes.
    send(reset);
    send({0x90, 60, 100});
    auto dry = render(22000);
    send(reset);
    send({0xb0, 94, 127, 0x90, 60, 100});
    auto echo = render(22000);
    CHECK(dry != echo && std::equal(dry.begin(), dry.begin() + 2 * 14994, echo.begin()));
    send(reset);
    write(2, 0, {1, 71, 0, 67});
    send({0x90, 60, 100});
    CHECK(m.eqLow == 7 && m.eqHigh == 3 && render(22000) != dry);
    send(reset);
    write(2, 0, {1, 71, 0, 67});
    write(0x41, 0x20, {0});
    send({0x90, 60, 100});
    CHECK(render(22000) == dry);
    write(1, 0x58, {41});
    CHECK(m.delay == 41);
    write(1, 0x52, {117});
    CHECK(m.stats.lastSkipped == 0x400152);
    write(2, 0, {0, 64, 2, 65});
    CHECK(m.eqLow == 7 && m.eqHigh == 3);
    s.reverb = true;
    s.Apply();
    CHECK(s.GsDemo());
    s.SetGs(true, false);
    s.reverb = false;
    s.Apply();
    send(reset);
    send({0x90, 60, 100});
    auto clean = render(22000);
    auto guitar = [&]() {
        send(reset);
        write(3, 0, {4, 2});
        write(0x41, 0x22, {1});
        write(3, 0x1b, {16, 127});
        send({0x90, 60, 100});
    };
    guitar();
    CHECK(m.effect == 0x402 && m.assigned == 1);
    auto standard = render(22000);
    CHECK(sound(standard) && standard != clean);
    guitar();
    auto beforeCC = m.stats.controls;
    send({0xb1, 16, 100});
    CHECK(m.stats.controls == beforeCC);
    send({0xb0, 16, 100});
    CHECK(m.stats.controls == beforeCC + 1 && render(22000) != standard);
    write(3, 0x19, {41});
    write(3, 0x19, {99, 1});
    CHECK(m.effectSend[2] == 41 && m.stats.lastSkipped == 0x400319);
    write(3, 0, {127, 127});
    CHECK(m.effect == 0x402 && m.stats.lastSkipped == 0x400300);
    send(dt1(80, 0x41, 0x22, {1}));
    CHECK(m.assigned == 0x10001);
    s.efx = false;
    s.Apply();
    guitar();
    CHECK(render(22000) == clean);
    s.efx = true;
    s.Apply();
    send(reset);
    CHECK(!m.assigned && !m.effect);
    write(3, 0, {1, 0x72});
    write(0x40, 0x22, {1});
    send({0x90, 60, 100});
    CHECK(m.assigned == 512 && render(22000) == clean);
    write(0x41, 0x23, {4, 2});
    CHECK(m.partType[0] == 0x402 && m.effect == 0x172);
    send(reset);
    CHECK(!m.partType[0]);
    for (int id :
         {0x100, 0x101, 0x102, 0x103,  0x110,  0x111,  0x120,  0x121,  0x122,  0x123,  0x124,  0x125, 0x126,
          0x130, 0x131, 0x140, 0x141,  0x142,  0x143,  0x144,  0x150,  0x151,  0x152,  0x153,  0x154, 0x155,
          0x156, 0x157, 0x160, 0x161,  0x170,  0x171,  0x172,  0x173,  0x200,  0x201,  0x202,  0x203, 0x204,
          0x205, 0x206, 0x207, 0x208,  0x209,  0x20a,  0x20b,  0x300,  0x400,  0x401,  0x402,  0x403, 0x404,
          0x405, 0x406, 0x500, 0x1100, 0x1101, 0x1102, 0x1103, 0x1104, 0x1105, 0x1106, 0x1107, 0x1108}) {
        send(reset);
        write(3, 0, {uint8_t(id >> 8), uint8_t(id & 255)});
        write(0x41, 0x22, {1});
        send({0x90, 60, 100});
        auto wet = render(22000);
        if (wet == clean || !sound(wet))
            printf("Effect %04X ", id);
        CHECK(m.effect == id && sound(wet) && wet != clean);
        // Level is applied after both serial and parallel algorithms.
        write(3, 22, {0});
        CHECK(!sound(render(1024)));
    }
    send(reset);
    write(3, 0, {2, 12});
    CHECK(m.effect == 0x300);
    // Compare isolated left and right taps, before any cross feedback.
    GsInsert delay;
    delay.Reset();
    const uint8_t stereo[]{1, 0x50}, times[]{60, 70, 64}, mix[]{127};
    CHECK(delay.Write(0, stereo, 2, true) && delay.Write(3, times, 3, true) && delay.Write(18, mix, 1, true));
    int firstLeft = -1, firstRight = -1;
    for (int i = 0; i <= 900; ++i) {
        int left = i == 0 ? 10000 : 0, right = left;
        delay.Step(left, right);
        if (left && firstLeft < 0)
            firstLeft = i;
        if (right && firstRight < 0)
            firstRight = i;
    }
    CHECK(firstLeft == 441 && firstRight == 882);
    write(0x41, 1, {2});
    CHECK(m.toneMap[0] == 2 && m.mapZero[0] == 2);
    send({0xb0, 32, 1});
    CHECK(m.toneMap[0] == 2);
    send({0xc0, 0});
    CHECK(m.toneMap[0] == 1);
    send(reset);
    CHECK(m.toneMap[0] == 2 && m.toneMap[16] == 3);
    send(dt1(80, 0x41, 0, {1, 2}));
    CHECK(m.toneMap[16] == 1 && m.mapZero[16] == 2);
    write(0x41, 0, {3, 0});
    CHECK(m.toneMap[0] == 2 && m.mapZero[0] == 2);
    write(0x41, 1, {3});
    s.reverb = true;
    s.Apply();
    CHECK(s.GsDemo());
    CHECK(s.InsertDemo());
    p.Seek(p.Duration() - 1);
    s.Tick();
    CHECK(m.effect == 0x1108 && m.stats.changes == 64 && m.stats.skipped == 0 && m.stats.bad == 0);
    CHECK(s.GsDemo());
    CHECK(m.voiceLimit == DEFAULT_VOICES && !e.SetPolyphony(0) && !e.SetPolyphony(1025));
    auto chord = [&](int size) {
        for (int j = 0; j < size; ++j) {
            int group = j & 1, channel = (j / 2) % 8, note = 32 + j / 16;
            uint8_t msg[] = {uint8_t(0x90 + channel), uint8_t(note), 40};
            e.ProcessMidiPacket(msg, sizeof msg, group ? PipeB : Pipe);
        }
        s.Tick();
    };
    for (int cap : VOICE_LIMITS) {
        e.Reset();
        CHECK(e.SetPolyphony(cap));
        send(reset);
        chord(cap);
        CHECK(m.voiceLimit == cap && m.count == cap && m.active[0] == cap / 2 && m.active[1] == cap / 2);
        CHECK(m.stats.peakVoices == cap && !m.stats.steals);
        CHECK(sound(render(96)));
        send({0x80, 32, 0});
        send({0x90, 24, 50});
        CHECK(m.stats.steals == 1 && m.stats.releaseSteals == 1 && m.count == cap);
        auto copy = std::make_unique<Exporter>();
        p.CloneTo(copy->player);
        Monitor saved;
        copy->engine.Snapshot(saved, 0);
        CHECK(saved.voiceLimit == cap && saved.count == 0);
    }
    CHECK(e.SetPolyphony(128));
    s.Tick();
    CHECK(m.count == 128 && m.stats.trimmed == 896 && m.stats.steals == 1);
    CHECK(e.SetPolyphony(512) && sound(render(128)) && m.count == 128);
    e.ReleaseSource(PipeB, true);
    e.ReleaseSource(Pipe, true);
    s.Tick();
    CHECK(m.count == 0);
    e.Reset();
    CHECK(e.SetPolyphony(DEFAULT_VOICES));
    CHECK(s.GsDemo());
    CHECK(s.PolyDemo() && p.Notes(0) == 512 && p.Notes(1) == 512);
    p.Play();
    render(113000);
    CHECK(m.active[0] > 32 && m.active[1] > 32 && m.count >= 128 && m.stats.steals == 0);
    CHECK(e.SetPolyphony(64));
    p.Play();
    render(113000);
    CHECK(m.stats.steals > 0 && m.stats.peakVoices == 64);
    p.Stop();
    CHECK(e.SetPolyphony(DEFAULT_VOICES));
    CHECK(s.GsDemo());
    if (argc > 2 && Text(argv[1]) == L"--voices") {
        CHECK(e.SetPolyphony(_wtoi(argv[2])));
        argc -= 2;
        argv += 2;
    }
    printf("GS: %d checks passed\n", checked);
    if (argc == 3 && Text(argv[1]) == L"--survey") {
        std::ifstream list(argv[2]);
        std::string fileName;
        std::vector<Path> files;
        while (std::getline(list, fileName))
            files.push_back(fs::u8path(fileName));
        for (bool loose : {false, true}) {
            int ok = 0, gsSongs = 0, map2 = 0;
            GsStats total;
            s.SetGs(true, loose);
            for (auto &path : files) {
                if (!p.LoadFile(path))
                    continue;
                ++ok;
                p.Seek(p.Duration() - 1);
                s.Tick();
                total.accepted += m.stats.accepted;
                total.bad += m.stats.bad;
                total.recovered += m.stats.recovered;
                total.skipped += m.stats.skipped;
                gsSongs += m.stats.accepted > 0;
                map2 += m.drums[10] == 2;
            }
            printf("Survey loose=%d loaded=%d/%zu GSfiles=%d applied=%u bad=%u recovered=%u skipped=%u "
                   "finalCH11map2=%d\n",
                   int(loose), ok, files.size(), gsSongs, total.accepted, total.bad, total.recovered,
                   total.skipped, map2);
        }
        return 0;
    }
    auto addBank = [&](Sf2Bank &main, const wchar_t *path) {
        Sf2Bank extra;
        extra.LoadFile(path);
        main.Supplement(std::move(extra));
    };
    if (argc == 3 && Text(argv[1]) == L"--bench") {
        Sf2Bank bank;
        bank.LoadFile(argv[2]);
        s.SetBank(std::move(bank), argv[2]);
        for (int cap : VOICE_LIMITS) {
            e.SetPolyphony(cap);
            e.Reset();
            send(reset);
            chord(cap);
            int start = m.count;
            auto t = std::chrono::steady_clock::now();
            auto samples = render(SAMPLE_RATE * 2);
            auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
            CHECK(sound(samples));
            printf("limit=%d start=%d end=%d for two seconds: %.4fs, %.2fx real time\n", cap, start, m.count,
                   seconds, 2 / seconds);
        }
        return 0;
    }
    if ((argc == 5 || argc == 6) && Text(argv[1]) == L"--wav") {
        if (argc == 6 && Text(argv[5]) == L"dry") {
            s.efx = false;
            s.Apply();
        } else if (argc == 6 && !Path(argv[5]).has_extension()) {
            CHECK(Text(argv[5]) == L"A" || Text(argv[5]) == L"B");
            s.groupMute = Text(argv[5]) == L"A" ? 0xffff0000u : 0x0000ffffu;
            s.Apply();
        }
        Sf2Bank bank;
        bank.LoadFile(argv[2]);
        if (argc == 6 && Path(argv[5]).has_extension())
            addBank(bank, argv[5]);
        s.SetBank(std::move(bank), argv[2]);
        s.SetGs(true, false);
        CHECK(p.LoadFile(argv[3]));
        Exporter exporter;
        exporter.Start(s, argv[4]);
        exporter.worker.join();
        CHECK(exporter.state == 1);
        std::ifstream audio(argv[4], std::ios::binary);
        audio.seekg(44);
        p.Play();
        while (p.IsPlaying()) {
            int n = int(std::min<uint64_t>(p.Duration() - p.Position(), 1536));
            int16_t live[3072], saved[3072];
            p.Render(live, n);
            CHECK(audio.read(reinterpret_cast<char *>(saved), n * 4) && !memcmp(live, saved, n * 4));
        }
        CHECK(audio.peek() == EOF);
        printf("PCM match %llu frames\n", p.Duration());
        return 0;
    }
    if ((argc == 4 || argc == 5) &&
        (Text(argv[1]) == L"--sc55" || Text(argv[1]) == L"--sc88" || Text(argv[1]) == L"--pro")) {
        Sf2Bank bank;
        bank.LoadFile(argv[2]);
        if (argc == 5)
            addBank(bank, argv[4]);
        s.SetBank(std::move(bank), argv[2]);
        s.SetGs(true, false);
        std::ifstream list(argv[3]);
        std::string name;
        puts("file,frames,DT1,skipped,bad,bulk,NRPN,glides,fallback,peak,clipped,notesA,notesB,peakA,peakB,"
             "lastSkipped,efxWrites,types,controls,different,supplement,shaped,misses,emptyNotes,filled,"
             "limit,voicePeak,steals,releaseSteals");
        while (std::getline(list, name)) {
            auto inputFile = fs::u8path(name);
            CHECK(p.LoadFile(inputFile));
            std::unique_ptr<Exporter> bypass;
            bool different = false;
            if (Text(argv[1]) == L"--pro") {
                bypass = std::make_unique<Exporter>();
                p.CloneTo(bypass->player);
                bypass->engine.InsertEnabled(false);
                bypass->player.Play();
            }
            p.Play();
            int peak = 0;
            uint64_t clipped = 0;
            int16_t pcm[8192];
            while (p.IsPlaying()) {
                p.Render(pcm, 4096);
                if (bypass) {
                    int16_t comparison[8192];
                    bypass->player.Render(comparison, 4096);
                    different |= memcmp(pcm, comparison, sizeof pcm) != 0;
                }
                for (auto x : pcm) {
                    peak = std::max(peak, std::abs(int(x)));
                    clipped += x >= 32767 || x <= -32768;
                }
            }
            s.Tick();
            auto g = m.stats;
            CHECK(g.notes[0] == p.Notes(0) && g.notes[1] == p.Notes(1));
            float peakA = *std::max_element(m.level, m.level + 16);
            float peakB = *std::max_element(m.level + 16, m.level + 32);
            CHECK(peakA > 0 && bool(peakB) == bool(p.Notes(1)));
            printf("%s,%llu,%u,%u,%u,%u,%u,%u,%u,%d,%llu,%u,%u,%.6f,%.6f,%06X,%u,%u,%u,%d,%u,%u,%u,%u,%u,%d,%"
                   "d,%u,%u\n",
                   inputFile.filename().u8string().c_str(), p.Duration(), g.accepted, g.skipped, g.bad,
                   g.bulk, g.nrpn, g.glides, g.fallback, peak, clipped, p.Notes(0), p.Notes(1), peakA, peakB,
                   g.lastSkipped, g.effectWrites, g.changes, g.controls, bypass ? int(different) : -1,
                   g.supplement, g.shaped, g.misses, g.emptyNotes, g.filled, m.voiceLimit, g.peakVoices,
                   g.steals, g.releaseSteals);
            fflush(stdout);
            CHECK(peak > 0);
        }
        return 0;
    }
    if (argc >= 3) {
        Sf2Bank bank;
        bank.LoadFile(argv[1]);
        s.SetBank(std::move(bank), argv[1]);
        if (!p.Export(argv[2]))
            return 2;
        p.Stop();
        for (int i = 3; i < argc; ++i) {
            if (!p.LoadFile(argv[i])) {
                printf("Load failed: input %d\n", i);
                return 3;
            }
            p.Play();
            auto pcm = render(int(std::min<uint64_t>(p.Duration(), SAMPLE_RATE * 12)));
            printf("Input %d: DT1 %u invalid %u skipped %u CH11 map %d, sound %d, peak on CH11 %.4f\n", i,
                   m.stats.accepted, m.stats.bad, m.stats.skipped, m.drums[10], int(sound(pcm)), m.level[10]);
            s.SetGs(true, true);
            p.Play();
            render(int(std::min<uint64_t>(p.Duration(), SAMPLE_RATE * 12)));
            printf("          Loose: accepted %u recovered %u CH11 map %d\n", m.stats.accepted,
                   m.stats.recovered, m.drums[10]);
            s.SetGs(true, false);
        }
    }
    return 0;
}
