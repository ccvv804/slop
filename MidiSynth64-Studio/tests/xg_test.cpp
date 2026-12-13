#include "fixture.h"
#include <fstream>
#include <iostream>
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            fprintf(stderr, "Failed %d %s\n", __LINE__, #x);                                                 \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)
int wmain(int argc, wchar_t **argv) {
    TestSession s;
    auto &e = s.engine;
    auto &m = s.meter;
    auto &p = s.player;
    if (argc == 4 || argc == 5) {
        if (argc == 5)
            CHECK(e.SetPolyphony(_wtoi(argv[4])));
        Sf2Bank bank, extra;
        bank.LoadFile(argv[1]);
        extra.LoadFile(argv[2]);
        bank.Supplement(std::move(extra));
        s.SetBank(std::move(bank), argv[1]);
        CHECK(e.HasSupplement());
        std::ifstream f(argv[3]);
        CHECK(f);
        std::string line;
        puts("file,XG,reset,accepted,FX,parts,drums,NRPN,display,native,other,last,invalid,bankFallback,"
             "keyFallback,empty,supplement,filled,notesA,notesB,notesC,notesD,voicePeak,steals,peak,clipped");
        while (std::getline(f, line)) {
            auto path = fs::u8path(line);
            CHECK(p.LoadFile(path));
            p.Play();
            int peak = 0, clipped = 0;
            int16_t pcm[8192];
            while (p.IsPlaying()) {
                p.Render(pcm, 4096);
                for (auto v : pcm) {
                    peak = std::max(peak, abs(int(v)));
                    clipped += v == 32767 || v == -32768;
                }
            }
            s.Tick();
            auto a = m.xs;
            auto g = m.stats;
            std::cout << path.filename().u8string();
            auto emit = [](auto v) { std::cout << "," << v; };
            emit(m.xg);
            emit(a.reset);
            emit(a.accepted);
            emit(a.fx);
            emit(a.part);
            emit(a.drums);
            emit(a.nrpn);
            emit(a.ignored);
            emit(a.native);
            emit(a.other);
            emit(a.last);
            emit(a.invalid);
            emit(a.fallback);
            emit(a.keyFallback);
            emit(a.empty);
            emit(g.supplement);
            emit(g.filled);
            for (int i = 0; i < 4; i++) {
                emit(g.notes[i]);
                CHECK(g.notes[i] == p.Notes(i));
            }
            emit(g.peakVoices);
            emit(g.steals);
            emit(peak);
            emit(clipped);
            std::cout << std::endl;
            CHECK(peak);
        }
        return 0;
    }
    auto send = [&](Packet data) {
        e.ProcessMidiPacket(data.data(), data.size());
        s.Tick();
    };
    auto cmd = [&](Packet data) {
        Packet x = {0x43, 0x10, 76};
        x.insert(x.end(), data.begin(), data.end());
        e.FileExclusive(x, 0);
        s.Tick();
    };
    auto on = [&]() { cmd({0, 0, 126, 0}); };
    send({240, 67, 16, 76, 0, 248});
    CHECK(!m.xg);
    send({0, 126, 0, 247});
    CHECK(m.xg && m.xs.reset == 1 && m.drums[9]);
    e.FileEvent(0xb0, 32, 64, 3);
    e.FileEvent(0xc0, 4, 0, 3);
    s.Tick();
    CHECK(m.program[48] == 4 && m.lsb[48] == 64 && m.program[0] == 0);
    cmd({8, 63, 4, 48});
    e.FileEvent(0xb0, 7, 88, 3);
    s.Tick();
    CHECK(m.levels[63] == 88 && m.levels[48] == 88 && m.levels[0] == 100);
    cmd({8, 63, 11, 30, 64, 64, 0, 40});
    CHECK(m.levels[63] == 30);
    cmd({8, 63, 11, 12, 64, 64, 64, 30, 90, 0, 0, 0, 0, 0, 0, 0, 0,
         0, 0,  0,  0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0});
    CHECK(m.levels[63] == 30 && m.xs.other == 1);
    cmd({8, 63, 9, 5});
    CHECK(m.xs.other == 2);
    cmd({6, 0, 0, 65});
    CHECK(m.xs.ignored == 1);
    cmd({0, 0, 4, 74});
    CHECK(m.master == 74);
    e.FileExclusive({67, 0, 76, 0, 1, 0, 0, 4, 79, 44}, 0);
    s.Tick();
    CHECK(m.master == 79 && m.xs.bulk == 1);
    e.FileExclusive({67, 0, 76, 0, 1, 0, 0, 4, 20, 44}, 0);
    s.Tick();
    CHECK(m.master == 79 && m.xs.invalid == 1);
    cmd({48, 36, 10, 0});
    CHECK(m.xs.drums == 1);
    e.FileEvent(0x99, 36, 100);
    s.Tick();
    CHECK(!m.count);
    send({0xb9, 99, 24, 98, 36, 6, 63});
    CHECK(m.xs.nrpn == 1);
    auto play = [&](int fx) {
        on();
        if (fx == 1) {
            cmd({3, 0, 0, 73, 0});
            cmd({3, 0, 12, 0});
        }
        if (fx == 2) {
            cmd({2, 1, 64, 65, 0});
            cmd({2, 1, 90, 1});
            e.FileEvent(0xb0, 94, 127);
        }
        if (fx == 3)
            cmd({2, 64, 0, 3});
        e.FileEvent(0x90, 60, 108);
        std::vector<int16_t> pcm(16384);
        e.Render(pcm.data(), pcm.size() / 2);
        return pcm;
    };
    on();
    e.FileEvent(0xc0, 40, 0);
    s.Tick();
    CHECK(m.preset[0] >= 0);
    e.FileEvent(0xb0, 76, 78);
    s.Tick();
    CHECK(m.rate[0] == 14);
    auto dry = play(0);
    CHECK(*std::max_element(dry.begin(), dry.end()) > 0);
    CHECK(dry != play(1));
    CHECK(dry != play(2));
    CHECK(dry != play(3));
    CHECK(dry == play(0));
    send({240, 126, 127, 9, 1, 247});
    CHECK(!m.xg && m.gm);
    on();
    send({240, 65, 16, 66, 18, 64, 0, 127, 0, 65, 247});
    CHECK(!m.xg && m.gs);
    e.SetXg(XgMode::Off);
    on();
    CHECK(!m.xg);
    e.SetXg(XgMode::Force);
    send({240, 126, 127, 9, 1, 247});
    CHECK(m.xg);
    e.Reset();
    s.Tick();
    CHECK(m.xg);
    return 0;
}
