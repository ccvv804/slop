#include "paint.h"
#include <filesystem>
#include <fstream>
#include <string>
#include <bcrypt.h>
// Optional test target. The receiver does not load this executable or any test data.
static int fixtures(const filesystem::path &dir) {
    ifstream events(dir / "events.jsonl");
    ifstream data(dir / "payloads.bin", ios::binary);
    if (!events || !data)
        return 1;
    string line;
    Bytes decoded;
    int n = 0;
    Media m(
        [&](auto p, int frames, int rate, long long) {
            decoded.insert(decoded.end(), (uint8_t *)p, (uint8_t *)p + frames * 4);
            n++;
        },
        [](Picture, long long) {});
    uint8_t h[] = {0xb2, 0x11, 0x0f, 0, 0};
    while (getline(events, line)) {
        if (line.find("audio") == string::npos)
            continue;
        size_t z = line.find("\"size\""), off = line.find("\"offset\"");
        if (z == string::npos || off == string::npos)
            return 1;
        unsigned length = stoul(line.substr(line.find(':', z) + 1));
        if (length > 2047 || length < 8)
            return 1;
        Bytes raw(length);
        data.seekg(stoul(line.substr(line.find(':', off) + 1)));
        if (!data.read((char *)raw.data(), length))
            return 1;
        m.sound(h, raw, 0);
    }
    uint8_t digest[32];
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))
        return 1;
    auto rc = BCryptHash(alg, nullptr, 0, decoded.data(), decoded.size(), digest, 32);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (rc)
        return 1;
    string hash;
    for (auto b : digest) {
        char temp[4];
        snprintf(temp, sizeof temp, "%02x", b);
        hash += temp;
    }
    printf("BSAC frames=%d PCM bytes=%zu SHA256=%s\n", n, decoded.size(), hash.c_str());
    return n != 321 || hash != "0d37e609d2a10173bcc4de4f262120c83958348bb9800fdfdefb4f5518b7fe6c";
}
static bool verifyDisplay() {
    auto r = FindResourceW(nullptr, MAKEINTRESOURCEW(102), RT_DIALOG);
    if (!r) return false;
    auto raw = static_cast<const wchar_t *>(LockResource(LoadResource(nullptr, r)));
    if (!raw) return false;
    wstring_view dialog(raw, SizeofResource(nullptr, r) / sizeof(wchar_t));
    for (auto text : {L"수신 설정", L"입력 장치", L"USB 장치 번호", L"서버 IPv4 / 포트",
                      L"수신 이득", L"영상 보정", L"DMB 화면 비율", L"FM 스테레오 자동 전환",
                      L"USB 수신은", L"적용", L"취소"})
        if (dialog.find(text) == wstring_view::npos) return false;
    for (Box area : {Box{28, 100, 732, 405}, Box{0, 0, 1920, 1080}, Box{0, 0, 800, 700},
                     Box{0, 0, 2560, 1080}}) {
        for (bool wide : {true, false}) {
            auto v = Draw::videoRect(area, 320, 240, wide);
            if (abs(v.w / v.h - (wide ? 16.f / 9.f : 4.f / 3.f)) > .0001f ||
                abs(v.cx() - area.cx()) > .001f || abs(v.cy() - area.cy()) > .001f ||
                v.w > area.w + .001f || v.h > area.h + .001f ||
                (abs(v.w - area.w) > .001f && abs(v.h - area.h) > .001f)) return false;
        }
    }
    return true;
}
int wmain(int argc, wchar_t **argv) {
    if (!verifyDisplay()) return 7;
    puts("Korean settings resource and 16:9 / original video geometry OK");
    RS rs;
    for (int i = 1; i <= 8; i++) {
        uint8_t word[204] = {};
        for (int j = 0; j < i; j++)
            word[(j * 43 + 9) % 204] = 119 + j;
        if (!rs.fix(word) || ranges::any_of(word, [](auto b) { return b != 0; }))
            return 2;
    }
    puts("RS(204,188) correction 1..8 OK");
    double phase = 0;
    Bytes iq;
    for (int i = 0; i < 1200000; i++) {
        double t = tau * i / 1200000;
        double a = .23 * sin(1000 * t), b = .19 * sin(2200 * t);
        double mod = (a + b) + .1 * sin(19000 * t) + (a - b) * sin(38000 * t);
        phase += tau * (75000 * mod - 300000) / 1200000;
        iq.push_back(lround(127.5 + 80 * cos(phase)));
        iq.push_back(lround(127.5 + 80 * sin(phase)));
    }
    FM fm;
    fm.decode(iq, true);
    if (fm.pcm.size() != 96000)
        return 3;
    auto tone = [&](int ch, int hz) {
        complex<double> sum{};
        for (int i = 24000; i < 48000; i++)
            sum += double(fm.pcm[i * 2 + ch]) * polar(1., tau * hz * i / 48000);
        return abs(sum) / 12000;
    };
    double l = tone(0, 1000), r = tone(1, 2200), a = tone(0, 2200), b = tone(1, 1000);
    printf("FM pilot=%.3f L(1000/2200) %.1f %.1f R(1000/2200) %.1f %.1f\n", fm.blend, l, a, b, r);
    if (l < 1000 || r < 1000 || l < 5 * a || r < 5 * b || fm.blend < .9)
        return 4;
    if (argc > 1 && fixtures(argv[1]))
        return 5;
    for (int i = 2; i < argc; i++) {
        Engine e(L"");
        e.volume = 0;
        Job j;
        j.path = argv[i];
        j.fm = j.path.ends_with(L".wav");
        e.start(j);
        auto start = GetTickCount64();
        Snapshot s;
        do {
            Sleep(10);
            s = e.snapshot();
        } while (s.running && GetTickCount64() - start < 20000);
        printf("Playback audio=%d video=%d rate=%d elapsed=%llu ms\n", s.audio, s.frames, s.rate,
               GetTickCount64() - start);
        if (s.running || !s.audio || (!j.fm && !s.frames))
            return 6;
    }
    return 0;
}
