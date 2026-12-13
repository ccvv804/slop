#include "studio_version.h"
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
    if (argc > 1) {
        Sf2Bank bank;
        bank.LoadFile(argv[1]);
        s.SetBank(std::move(bank), argv[1]);
    }
    auto init = [&]() {
        e.Reset();
        send(reset);
    };
    init();
    CHECK(m.assign[9] == 1);
    printf("default A10 drum=%d assign=%d map=%d A01 map=%d\n", m.drums[9], m.assign[9], m.toneMap[9],
           m.toneMap[0]);
    send({0xb0, 0, 0, 32, 1, 0xc0, 0});
    write(0x11, 0x24, {0});
    send({0xb0, 0, 0, 32, 0, 0xc0, 0});
    CHECK(m.toneMap[0] == 3);
    printf("LSB Rx off A01 map=%d default=%d\n", m.toneMap[0], m.mapZero[0]);
    init();
    send({0xb9, 0, 1, 32, 0, 0xc9, 8});
    CHECK(m.program[9] == 0);
    printf("MSB=1 A10 PC=%d\n", m.program[9]);
    init();
    send({0xb0, 5, 50, 0x90, 60, 64});
    render(4000);
    int initialVoices = m.count;
    CHECK(m.count > 0);
    printf("CC84 before voices=%d ", m.count);
    send({0xb0, 84, 60, 0x90, 64, 64});
    render(1024);
    CHECK(m.count == initialVoices && m.stats.ties == 1 && !m.keys[60] && m.keys[64]);
    printf("after=%d key60=%d key64=%d\n", m.count, !!m.keys[60], !!m.keys[64]);
    for (uint8_t cc : Bytes{123, 124, 125}) {
        init();
        send({0x90, 60, 100, 0xb0, cc, 0});
        render(128);
        CHECK(!m.keys[60]);
        printf("CC%d key60=%d\n", int(cc), !!m.keys[60]);
    }
    init();
    send({0xfe, 0x90, 60, 100}, WinInput);
    Sleep(510);
    render(24000);
    CHECK(!m.keys[60] && m.stats.timeouts == 1);
    printf("FE after 510ms key60=%d voices=%d\n", !!m.keys[60], m.count);
    auto gscheck = [&](const char *label, Bytes x) {
        init();
        auto a = m.stats.accepted, b = m.stats.skipped;
        send(x);
        printf("%s accepted=%u skipped=%u\n", label, m.stats.accepted - a, m.stats.skipped - b);
    };
    auto disp = dt1(16, 0, 0, {'T', 'E', 'S', 'T'});
    disp[3] = 0x45;
    gscheck("Display45", disp);
    gscheck("PatchName", dt1(64, 1, 0, Bytes(16, 65)));
    gscheck("OutAssign", dt1(64, 0x41, 0x21, {1}));
    auto id = dt1(64, 0, 4, {0});
    id[2] = 0x11;
    gscheck("Device11", id);
    s.reverb = false;
    s.Apply();
    auto bend = [&](uint8_t l) {
        init();
        send({0xb0, 101, 0, 100, 0, 6, 2, 38, l, 0xe0, 127, 127, 0x90, 60, 100});
        return render(24000);
    };
    auto b0 = bend(0), b1 = bend(50);
    CHECK(b0 == b1 && sound(b0));
    printf("RPN 0 PCM nonzero=%d repeatSame=%d LSB0vs50same=%d\n", sound(b0), b0 == bend(0), b0 == b1);
    s.reverb = true;
    s.Apply();
    auto drum = [&](int mode) {
        init();
        write(1, 0x58, {127});
        send({0xb9, 91, 0, 93, 127, 94, 127});
        auto c = dt1(65, 6, 38, {127}), d = dt1(65, 9, 38, {127});
        if (mode == 1)
            c[8] = 0;
        if (mode == 2)
            d[8] = 0;
        c[9] = uint8_t((-65 - 6 - 38 - c[8]) & 127);
        d[9] = uint8_t((-65 - 9 - 38 - d[8]) & 127);
        if (mode == 3 || mode == 2) {
            send(d);
            send(c);
        } else {
            send(c);
            send(d);
        }
        send({0x99, 38, 100});
        return render(96000);
    };
    auto cd = drum(0), dc = drum(3), onlyD = drum(1), onlyC = drum(2);
    CHECK(cd != dc && cd == onlyD && dc == onlyC);
    printf("Drum38 PCM nonzero=%d repeatSame=%d CD=DC %d CD=onlyD %d DC=onlyC %d\n", sound(cd), cd == drum(0),
           cd == dc, cd == onlyD, dc == onlyC);
    auto eq = [&](uint8_t dual, uint8_t gain) {
        e.Reset();
        send(dt1(0, 0, 127, {dual}));
        write(2, 1, {gain});
        send({0x90, 60, 100});
        return render(24000);
    };
    auto eq0 = eq(1, 64), eq12 = eq(1, 76);
    CHECK(eq0 == eq12 && sound(eq0));
    printf("Mode2 EQ nonzero=%d repeatSame=%d gain0vs12same=%d\n", sound(eq0), eq0 == eq(1, 64), eq0 == eq12);
    send(dt1(0, 0, 127, {0}));
    for (int a : {-1, 0, 1}) {
        init();
        if (a >= 0)
            write(16, 20, {uint8_t(a)});
        send({0x99, 38, 100});
        render(512);
        int first = m.count;
        send({0x99, 38, 100});
        render(512);
        printf("Drum38 assign=%d first=%d second=%d\n", a, first, m.count);
    }

    init();
    write(17, 65, {70});
    CHECK(m.stats.skipped == 1);
    init();
    write(65, 33, {1});
    CHECK(m.stats.skipped == 1);
    init();
    send(disp);
    CHECK(m.stats.accepted == 1 && m.stats.skipped == 0);
    auto rq = [&](int h, int mid, int addr, Bytes v) {
        auto b = dt1(h, mid, addr, v);
        b[4] = 17;
        send(b);
    };
    init();
    write(64, 0, {1});
    CHECK(m.assign[9] == 0);
    write(64, 0, {2});
    CHECK(m.assign[9] == 1);
    send({192, 40, 144, 60, 100, 64, 100});
    if (argc > 1)
        CHECK(m.stats.legato > 0);
    init();
    auto o = e.Options();
    o.mode = 1;
    e.Configure(o);
    send({192, 7});
    CHECK(m.program[16] == 7);
    o.mode = 2;
    e.Configure(o);
    send({192, 8}, PipeB);
    CHECK(m.program[0] == 8);
    o.mode = 3;
    e.Configure(o);
    send({192, 9});
    CHECK(m.program[16] == 9);
    o.mode = 4;
    e.Configure(o);
    send({192, 10}, PipeB);
    CHECK(m.program[16] == 9);
    o.mode = 0;
    o.gs = false;
    e.Configure(o);
    send({192, 7});
    write(0, 127, {0});
    CHECK(m.program[0] == 7);
    o.gs = true;
    o.lockEq = true;
    e.Configure(o);
    write(2, 1, {76});
    write(0, 127, {0});
    CHECK(m.eqLow == 12 && m.program[0] == 0);
    o.lockEq = false;
    o.lockMute = false;
    e.Configure(o);
    s.muted = 1;
    s.Apply();
    write(0, 127, {0});
    CHECK(m.eqLow == 0 && s.muted == 0);
    auto foreign = dt1(64, 0, 4, {0});
    foreign[2] = 17;
    send(foreign);
    CHECK(m.master == 127);
    e.Output(true);
    send({240, 126, 127, 6, 1, 247});
    CHECK(e.NextReply() == Bytes({240, 126, 16, 6, 2, 65, 66, 0, 0, 0, STUDIO_VERSION_BYTES, 247}));
    write(0, 4, {90});
    rq(64, 0, 4, {0, 0, 1});
    CHECK(e.NextReply() == dt1(64, 0, 4, {90}));
    init();
    for (int i = 0; i < 128; i++) {
        CHECK(e.Slot(Store::Factory, i, 0, false));
        s.Tick();
        CHECK(m.patch[0] && m.program[0] >= 0 && m.program[0] < 128);
    }
    o.patchChannel = 0;
    e.Configure(o);
    send({192, 1});
    CHECK(m.program[0] == 27 && m.bank[0] == 16);
    o.patchChannel = -1;
    e.Configure(o);
    init();
    send({192, 40});
    int violin = m.preset[0];
    CHECK(e.Slot(Store::Instrument, 255, 0, true));
    init();
    send({176, 0, 65, 32, 3, 192, 127});
    CHECK(m.preset[0] == violin);
    send(dt1(32, 0, 2, {3}));
    send(dt1(32, 1, 2, {0}));
    send(dt1(32, 2, 2, {40}));
    send(dt1(32, 5, 2, {76}));
    send({176, 0, 64, 32, 3, 192, 2});
    CHECK(m.preset[0] == violin);
    write(3, 0, {1, 66});
    write(3, 22, {99});
    CHECK(e.Slot(Store::Effect, 63, 0, true));
    write(3, 0, {0, 0});
    write(3, 0, {64, 63});
    CHECK(m.effect == 322 && m.effectLevel == 99);
    send(dt1(65, 0, 0, {'S', 'N'}));
    send(dt1(65, 9, 38, {80}));
    CHECK(e.Slot(Store::Kit, 1, 9, true));
    init();
    send({201, 65});
    CHECK(m.names[0][0] == 'S');
    rq(65, 9, 38, {0, 0, 1});
    CHECK(e.NextReply() == dt1(65, 9, 38, {80}));
    write(1, 0, Bytes(16, 'Z'));
    write(0, 4, {89});
    send({192, 40, 193, 22});
    write(3, 0, {1, 66});
    write(3, 22, {103});
    CHECK(e.Slot(Store::Patch, 15, 0, true));
    init();
    CHECK(e.Slot(Store::Patch, 15, 0, false));
    s.Tick();
    CHECK(m.patch[0] == 'Z' && m.master == 89 && m.program[0] == 40 && m.program[1] == 22 &&
          m.effectLevel == 103);
    auto users = e.Dump(true);
    auto dump = e.Dump();
    CHECK(!users.empty() && dump.size() > users.size());
    auto backup = std::make_unique<Session>();
    auto &other = backup->engine;
    CHECK(other.Import(dump));
    CHECK(other.Dump(true) == users);
    backup->Tick();
    CHECK(backup->meter.master == 89 && backup->meter.program[0] == 40);
    CHECK(other.Slot(Store::Patch, 15, 0, false));
    CHECK(other.Slot(Store::Effect, 63, 0, false));
    CHECK(other.Slot(Store::Kit, 1, 9, false));
    CHECK(other.Slot(Store::Instrument, 255, 0, false));
    auto beforeImport = e.Dump();
    auto bad = dt1(64, 0, 4, {1});
    bad.insert(bad.end(), dump.begin(), dump.end());
    bad.back() = 0;
    CHECK(!e.Import(bad) && e.Dump() == beforeImport);
    auto invalid = dt1(64, 0, 4, {0, 0, 1});
    invalid[4] = 17;
    invalid[11] ^= 1;
    send(invalid);
    CHECK(e.NextReply().empty());
    rq(12, 0, 0, {0, 0, 0});
    Bytes reply;
    for (;;) {
        auto part = e.NextReply();
        if (part.empty())
            break;
        reply.insert(reply.end(), part.begin(), part.end());
    }
    CHECK(reply == dump);
    rq(12, 0, 0, {0, 1, 65});
    int nrows = 0;
    for (;;) {
        auto part = e.NextReply();
        if (part.empty())
            break;
        CHECK(part.size() == 138 && part[5] == 40);
        send(part);
        nrows++;
    }
    CHECK(nrows == 11);
    for (int list : {1, 2, 3, 4, 5}) {
        rq(12, 0, list, {0, uint8_t(list == 3 ? 3 : 0), 0});
        int records = 0;
        for (;;) {
            auto msg = e.NextReply();
            if (msg.empty())
                break;
            CHECK(msg[7] == list && msg.size() <= 138);
            records += int(msg.size() - 10) / (list >= 4 ? 20 : 16);
        }
        CHECK(list == 5 ? records == 128 : list == 4 ? records == 64 : records > 0);
    }
    send(dt1(0, 0, 127, {1}));
    send(dt1(80, 0, 4, {53}));
    CHECK(other.Import(e.Dump()));
    Monitor b;
    other.Snapshot(b, 16);
    CHECK(b.dual && b.master == 53);
    printf("SC-88Pro: %d checks passed\n", checked);
    return 0;
}
