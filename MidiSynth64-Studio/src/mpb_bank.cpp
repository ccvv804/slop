#include "mpb_bank.h"
#include <cstring>
#include <map>
#include <tuple>
#include <numeric>

namespace Aica {
namespace {
struct InvalidBank {};
void check(bool ok) {
    if (!ok)
        throw InvalidBank{};
}
uint32_t word(const uint8_t *p) { return p[0] | (p[1] << 8); }
uint32_t dword(const uint8_t *p) { return word(p) | (word(p + 2) << 16); }
} // namespace

// SMPB v2. All pointers are relative to this MPB, including the split's
// discontinuous 23-bit sample address. The sample end is in decoded frames.
void MpbBankManager::Parse(const uint8_t *a, size_t size, std::vector<Split> &bank) {
    check(size >= 48 && !memcmp(a, "SMPB", 4) && dword(a + 4) == 2);
    const size_t end = dword(a + 8);
    check(end >= 48 && end <= size && !memcmp(a + end - 4, "ENDB", 4));
    check(std::accumulate(a + 4, a + end - 8, 0u) == dword(a + end - 8));
    auto get = [&](size_t p, size_t n) {
        check(p >= 48 && p <= end - 8 && n <= end - 8 - p);
        return a + p;
    };
    std::map<std::tuple<size_t, int, int>, const int16_t *> decoded;
    int count = dword(a + 20);
    check(count > 0 && count <= 128);
    auto refs = get(dword(a + 16), 4 * count);
    for (int prog = 0; prog < count; ++prog) {
        auto program = get(dword(refs + 4 * prog), 24);
        for (int l = 0; l < 4; ++l) {
            auto pos = dword(program + 4 * l);
            if (!pos)
                continue;
            auto layer = get(pos, 16);
            uint32_t n = dword(layer);
            check(n <= 256);
            auto s = get(dword(layer + 4), 48 * n);
            for (uint32_t i = 0; i < n; ++i, s += 48) {
                int length = word(s + 6);
                if (!length && !s[44])
                    continue; // empty pad in RHYTHMFXset
                check(length && s[36] <= s[37] && s[37] < 128 && s[43] <= s[44] && s[44] < 128);
                const size_t offset = ((s[0] & 127) << 16) | word(s + 2);
                int format = (s[1] & 1) ? FMT_ADPCM : (s[0] & 128) ? FMT_PCM8 : FMT_PCM16;
                auto &pcm = decoded[{offset, length, format}];
                if (!pcm) {
                    auto src = get(offset, format == FMT_ADPCM  ? (length + 1) / 2
                                           : format == FMT_PCM8 ? length
                                                                : length * 2);
                    auto &samples = waves.emplace_back(length);
                    int32_t prev = 0, quant = 127;
                    for (int t = 0; t < length; ++t) {
                        if (format == FMT_ADPCM)
                            prev = DecodeADPCM((src[t / 2] >> (4 * (t & 1))) & 15, prev, quant);
                        else if (format == FMT_PCM8)
                            prev = int8_t(src[t]) * 256;
                        else
                            prev = int16_t(word(src + 2 * t));
                        samples[t] = int16_t(prev);
                    }
                    pcm = samples.data();
                }
                VoiceParams v;
                v.samples = pcm;
                v.length = length;
                v.loopStart = word(s + 4);
                v.loop = (s[1] & 2) != 0;
                check(!v.loop || v.loopStart < length);
                v.root = s[38];
                // Some effect splits encode negative base keys modulo 256.
                if (v.root - s[37] > 127)
                    v.root -= 256;
                v.tune = int8_t(s[39]) / 256.0;
                v.delay = word(layer + 8) * SAMPLE_RATE / 1000;
                v.attack = word(s + 8) & 31;
                v.decay = (word(s + 8) >> 6) & 31;
                v.sustain = (word(s + 8) >> 11) & 31;
                v.release = s[10] & 31;
                v.breakpoint = ((word(s + 10) >> 5) & 31) * 32;
                v.pan = ((s[18] & 16) ? -1 : 1) * (s[18] & 15) * 3;
                v.level = s[21];
                v.cutoff = word(s + 22) & 8191;
                v.resonance = s[20] & 31;
                v.filter = !(s[20] & 32) && v.cutoff < 8191;
                v.group = s[46];
                bank.push_back({prog, l, s[36], s[37], s[43], s[44], v});
            }
        }
    }
    check(!bank.empty());
}

bool MpbBankManager::LoadBankPack(const void *data, size_t size) {
    auto a = static_cast<const uint8_t *>(data);
    if (!a || size < 17664 || memcmp(a, "SKMB", 4) || dword(a + 4) != 1 || dword(a + 8) != 401 ||
        dword(a + 12) != 17664)
        return false;
    try {
        MpbBankManager result;
        result.banks.resize(401);
        size_t last = 17664;
        for (int i = 0; i < 401; ++i) {
            auto p = a + 16 + 44 * i;
            size_t o = dword(p), n = dword(p + 4);
            check(o >= last && o <= size && n <= size - o);
            result.Parse(a + o, n, result.banks[i]);
            last = o + n;
        }
        *this = std::move(result);
        return true;
    } catch (const InvalidBank &) {
        return false;
    }
}

size_t MpbBankManager::GetSplitCount() const {
    size_t n = 0;
    for (auto &b : banks)
        n += b.size();
    return n;
}

int MpbBankManager::MapBank(int channel, int msb, int program) {
    // Local direct access to every MPB, without repurposing common GM/GS banks.
    if (msb >= 112 && msb <= 115) {
        int id = (msb - 112) * 128 + program;
        if (id < 401)
            return id;
    }
    if (msb >= 116 && msb <= 118)
        return 398 + msb - 116;
    if (channel != DRUM_CHANNEL)
        return 232 + program;
    switch (program) {
    case 8:
        return 361;
    case 16:
        return 362;
    case 24:
        return 363;
    case 25:
        return 364;
    case 32:
        return 365;
    case 40:
        return 366;
    case 48:
        return 367;
    case 56:
        return 395;
    default:
        return 360;
    }
}

int MpbBankManager::Select(int bank, int program, int note, int velocity, VoiceParams *out) const {
    if (bank < 0 || size_t(bank) >= banks.size())
        return 0;
    const Split *selected[4] = {};
    int distance = 128;
    for (const auto &s : banks[bank]) {
        if (s.program != program || velocity < s.soft || velocity > s.loud)
            continue;
        int gap = std::max({s.low - note, note - s.high, 0});
        if (gap && (bank < 232 || bank >= 360))
            continue;
        if (gap < distance) {
            distance = gap;
            for (auto &ptr : selected)
                ptr = nullptr;
        }
        if (gap == distance && !selected[s.layer])
            selected[s.layer] = &s;
    }
    int n = 0;
    for (auto p : selected)
        if (p)
            out[n++] = p->voice;
    return n;
}
} // namespace Aica
