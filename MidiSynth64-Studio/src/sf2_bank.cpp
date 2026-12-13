#include "sf2_bank.h"
#include <cstdio>
#include <cstring>

namespace Aica {
namespace {
struct InvalidFont {};
void check(bool valid) {
    if (!valid)
        throw InvalidFont{};
}
using Bytes = const uint8_t *;
int u16(Bytes p) {
    return p[0] | (p[1] << 8);
}
uint32_t u32(Bytes p) {
    return u16(p) | (uint32_t(u16(p + 2)) << 16);
}
bool tag(Bytes p, const char *s) {
    return std::memcmp(p, s, 4) == 0;
}

struct Chunk {
    Bytes data;
    size_t size;
    Chunk child(const char *id, const char *type = nullptr) const {
        for (size_t pos = 0; pos < size;) {
            check(size - pos >= 8);
            auto h = data + pos;
            size_t n = u32(h + 4);
            pos += 8;
            check(n <= size - pos);
            if (tag(h, id)) {
                if (!type)
                    return {data + pos, n};
                if (n >= 4 && tag(data + pos, type))
                    return {data + pos + 4, n - 4};
            }
            pos += n + (n & 1);
        }
        throw InvalidFont{};
    }
};
struct Table {
    Chunk chunk;
    size_t stride;
    Table(Chunk pdta, const char *id, size_t width) : chunk(pdta.child(id)), stride(width) {
        check(chunk.size % stride == 0 && count() <= 65537);
    }
    size_t count() const { return chunk.size / stride; }
    Bytes operator[](size_t i) const {
        check(i < count());
        return chunk.data + i * stride;
    }
};

// Within a level, local generators replace the corresponding global generators.
// Across levels, preset generators are relative to instrument defaults.
struct Zone {
    int values[61]{};
    uint64_t present = 0;
    int get(int id, int fallback = 0) const {
        return (present & (uint64_t(1) << id)) ? values[id] : fallback;
    }
    int lo(int id) const { return get(id, 0x7f00) & 255; }
    int hi(int id) const { return (get(id, 0x7f00) >> 8) & 255; }
    int64_t offset(int fine, int coarse) const { return int64_t(get(coarse)) * 32768 + get(fine); }
};
struct Zones {
    Table headers, bags, gens;
    int link;
    Zones(Chunk pdta, bool preset)
        : headers(pdta, preset ? "phdr" : "inst", preset ? 38 : 22), bags(pdta, preset ? "pbag" : "ibag", 4),
          gens(pdta, preset ? "pgen" : "igen", 4), link(preset ? 41 : 53) {
        check(headers.count() >= 2 && bags.count() >= 2);
        for (size_t i = 0; i < headers.count(); ++i)
            check(first(i) < bags.count() && (!i || first(i) >= first(i - 1)));
        for (size_t i = 0; i < bags.count(); ++i)
            check(size_t(u16(bags[i])) <= gens.count() && (!i || u16(bags[i]) >= u16(bags[i - 1])));
    }
    size_t first(size_t i) const { return u16(headers[i] + (link == 41 ? 24 : 20)); }
    template <class F> void each(size_t index, size_t &budget, F visit) const {
        Zone global;
        auto begin = first(index), end = first(index + 1);
        for (size_t i = begin; i < end; i++) {
            Zone z = global;
            int start = u16(bags[i]), stop = u16(bags[i + 1]);
            size_t cost = 1 + stop - start;
            check(cost <= budget);
            budget -= cost;
            for (int j = start; j < stop; ++j) {
                auto g = gens[j];
                int id = u16(g);
                if (id >= 61)
                    continue;
                z.present |= uint64_t(1) << id;
                z.values[id] = id == link ? u16(g + 2) : int16_t(u16(g + 2));
            }
            int target = z.get(link, -1);
            if (target >= 0)
                visit(z, target);
            else if (i == begin)
                global = z;
        }
    }
};
int timeFrames(int tc) {
    if (tc <= -32768)
        return 0;
    return int(std::lround(SAMPLE_RATE * std::exp2(std::clamp(tc, -12000, 8000) / 1200.0)));
}
} // namespace

void Sf2Bank::LoadFile(const wchar_t *path) {
    FILE *raw = nullptr;
    check(!_wfopen_s(&raw, path, L"rb") && raw);
    std::unique_ptr<FILE, decltype(&fclose)> file(raw, fclose);
    check(!_fseeki64(raw, 0, SEEK_END));
    auto size = _ftelli64(raw);
    check(size >= 12 && size <= 0xffffffffLL && !_fseeki64(raw, 0, SEEK_SET));
    words.reset(new int16_t[(size + 1) / 2]);
    check(fread(words.get(), 1, size, raw) == size_t(size));
    Parse(size);
}
void Sf2Bank::LoadMemory(const void *data, size_t size) {
    check(data && size >= 12 && size <= 0xffffffffULL);
    words.reset(new int16_t[(size + 1) / 2]);
    std::memcpy(words.get(), data, size);
    Parse(size);
}
void Sf2Bank::Parse(size_t size) {
    auto base = reinterpret_cast<Bytes>(words.get());
    check(tag(base, "RIFF") && tag(base + 8, "sfbk"));
    size_t bytes = u32(base + 4);
    check(bytes >= 4 && bytes <= size - 8);
    Chunk riff{base + 12, bytes - 4};
    auto ver = riff.child("LIST", "INFO").child("ifil");
    check(ver.size >= 4 && u16(ver.data) == 2);
    auto sample = riff.child("LIST", "sdta").child("smpl");
    check(sample.size >= 2 && !(sample.size & 1) && !((sample.data - base) & 1));
    auto pcm = words.get() + (sample.data - base) / 2;
    auto pdta = riff.child("LIST", "pdta");
    Zones ph(pdta, true), in(pdta, false);
    Table sh(pdta, "shdr", 46);
    check(sh.count() >= 2);
    size_t budget = 16000000, remaining = 1000000;
    for (size_t pi = 0; pi + 1 < ph.headers.count(); pi++) {
        auto head = ph.headers[pi];
        Preset p;
        p.info.program = u16(head + 20);
        p.info.bank = u16(head + 22);
        std::memcpy(p.info.name, head, 20);
        if (p.info.program > 127)
            continue;
        ph.each(pi, budget, [&](const Zone &pr, int instrument) {
            in.each(instrument, budget, [&](const Zone &z, int sampleID) {
                check(size_t(sampleID) + 1 < sh.count());
                auto h = sh[sampleID];
                if (u16(h + 44) & 0x8010)
                    return; // ROM or compressed data
                Region r{};
                std::memcpy(r.name, h, 20);
                r.low = std::max(pr.lo(43), z.lo(43));
                r.high = std::min(pr.hi(43), z.hi(43));
                r.soft = std::max(pr.lo(44), z.lo(44));
                r.loud = std::min(pr.hi(44), z.hi(44));
                if (r.low > r.high || r.soft > r.loud)
                    return;
                int64_t start = u32(h + 20) + z.offset(0, 4), end = u32(h + 24) + z.offset(1, 12);
                int64_t ls = u32(h + 28) + z.offset(2, 45), le = u32(h + 32) + z.offset(3, 50);
                auto rate = u32(h + 36);
                if (start < 0 || end <= start || end > int64_t(sample.size / 2) || !rate)
                    return;
                auto sum = [&](int id, int initial = 0) { return z.get(id, initial) + pr.get(id); };
                auto &v = r.params;
                v.samples = pcm + start;
                v.length = int(end - start);
                int mode = z.get(54) & 3;
                v.loop = (mode & 1) && ls >= start && ls < le && le <= end;
                if (v.loop) {
                    v.loopStart = int(ls - start);
                    v.loopEnd = int(le - start);
                    v.loopUntilRelease = mode == 3;
                }
                v.root = z.get(58, -1);
                if (v.root < 0 || v.root > 127)
                    v.root = h[40] < 128 ? h[40] : 60;
                v.tune = 12 * std::log2(double(rate) / SAMPLE_RATE) + std::clamp(sum(51), -120, 120) +
                         (std::clamp(sum(52), -1200, 1200) + int8_t(h[41])) / 100.0;
                r.scale = std::clamp(sum(56, 100), 0, 1200);
                r.fixedKey = z.get(46, -1);
                v.fixedVelocity = z.get(47, -1);
                v.sf2 = true;
                v.preset = int(presets.size());
                v.group = z.get(57);
                v.pan = int(std::lround(std::clamp(sum(17), -500, 500) * 0.128));
                v.sendOffset = std::clamp(sum(16), 0, 1000) / 1000.f;
                v.sfGain = std::pow(10.f, -std::clamp(sum(48), 0, 1440) / 200.f);
                v.delay = timeFrames(sum(33, -12000));
                v.attack = timeFrames(sum(34, -12000));
                v.hold = sum(35, -12000);
                v.decay = sum(36, -12000);
                v.sustain = std::clamp(sum(37), 0, 1440);
                v.release = timeFrames(sum(38, -12000));
                r.holdScale = sum(39);
                r.decayScale = sum(40);
                auto &m = v.mod;
                m.lfoPitch = std::clamp(sum(5), -12000, 12000);
                m.vibPitch = std::clamp(sum(6), -12000, 12000);
                m.envPitch = std::clamp(sum(7), -12000, 12000);
                m.lfoFilter = std::clamp(sum(10), -12000, 12000);
                m.envFilter = std::clamp(sum(11), -12000, 12000);
                m.lfoVolume = std::clamp(sum(13), -960, 960);
                m.active =
                    m.lfoPitch || m.vibPitch || m.envPitch || m.lfoFilter || m.envFilter || m.lfoVolume;
                if (m.active) {
                    m.lfoDelay = timeFrames(sum(21, -12000));
                    m.lfoHz = 8.176 * std::exp2(std::clamp(sum(22), -16000, 4500) / 1200.);
                    m.vibDelay = timeFrames(sum(23, -12000));
                    m.vibHz = 8.176 * std::exp2(std::clamp(sum(24), -16000, 4500) / 1200.);
                    m.delay = timeFrames(sum(25, -12000));
                    m.attack = timeFrames(sum(26, -12000));
                    m.hold = sum(27, -12000);
                    m.decay = sum(28, -12000);
                    m.sustain = 1. - std::clamp(sum(29), 0, 1000) / 1000.;
                    m.release = timeFrames(sum(30, -12000));
                    r.modHoldScale = sum(31);
                    r.modDecayScale = sum(32);
                }
                v.cutoff = std::clamp(sum(8, 13500), 1500, 13500);
                v.filter = v.cutoff < 13500 || m.lfoFilter || m.envFilter;
                v.resonance = std::clamp(sum(9), 0, 960);
                check(remaining > 0);
                --remaining;
                p.regions.push_back(r);
            });
        });
        if (!p.regions.empty()) {
            index.emplace(p.info.bank * 128 + p.info.program, int(presets.size()));
            presets.push_back(std::move(p));
        }
    }
    check(!presets.empty());
}
// Append only absent presets. Regions refer to the original PCM storage.
void Sf2Bank::Supplement(Sf2Bank &&other) {
    check(!extraWords && !other.extraWords && other.words && words);
    split = Count();
    extraWords = std::move(other.words);
    for (auto &p : other.presets) {
        int id = Find(p.info.bank, p.info.program);
        if (id >= 0) {
            if (id < split && presets[id].backup.empty()) {
                for (auto &r : p.regions)
                    r.params.preset = id;
                presets[id].backup = std::move(p.regions);
            }
            continue;
        }
        int i = Count();
        for (auto &r : p.regions)
            r.params.preset = i;
        index.emplace(p.info.bank * 128 + p.info.program, i);
        presets.push_back(std::move(p));
    }
}
bool Sf2Bank::Info(int i, MS64_Preset &out) const {
    if (i < 0 || i >= Count())
        return false;
    out = presets[i].info;
    return true;
}
const char *Sf2Bank::KeyName(int preset, int key) const {
    if (preset < 0 || preset >= Count())
        return nullptr;
    auto &p = presets[preset];
    for (auto rows : {&p.regions, &p.backup})
        for (auto &r : *rows)
            if (r.low <= key && key <= r.high)
                return r.name;
    return nullptr;
}
int Sf2Bank::Find(int bank, int program) const {
    if (bank < 0 || bank > 65535 || program < 0 || program > 127)
        return -1;
    auto it = index.find(bank * 128 + program);
    return it == index.end() ? -1 : it->second;
}
int Sf2Bank::Resolve(int msb, int lsb, int program, bool drum) const {
    if (drum) {
        int kit = Find(128, program);
        return kit >= 0 ? kit : Find(128, 0);
    }
    for (int bank : {msb * 128 + lsb, msb, lsb, 0}) {
        if (bank == 128)
            continue;
        int i = Find(bank, program);
        if (i >= 0)
            return i;
    }
    return -1;
}
int Sf2Bank::Select(int preset, int key, int velocity, VoiceParams *out, bool *usedBackup) const {
    if (preset < 0 || preset >= Count())
        return 0;
    int n = 0;
    // Do not double layers when the primary has a matching velocity region.
    for (int pass = 0; pass < 2; ++pass) {
        if (pass && (n || !usedBackup))
            break;
        for (auto &r : pass ? presets[preset].backup : presets[preset].regions) {
            if (key < r.low || key > r.high || velocity < r.soft || velocity > r.loud)
                continue;
            auto &v = out[n++];
            v = r.params;
            int k = r.fixedKey >= 0 && r.fixedKey < 128 ? r.fixedKey : key;
            v.tune += (k - v.root) * r.scale / 100.0 - (key - v.root);
            if (v.mod.active) {
                v.mod.hold = timeFrames(v.mod.hold + r.modHoldScale * (60 - k));
                v.mod.decay = timeFrames(v.mod.decay + r.modDecayScale * (60 - k));
            }
            v.hold = timeFrames(v.hold + r.holdScale * (60 - k));
            v.decay = timeFrames(v.decay + r.decayScale * (60 - k));
            if (n == MAX_LAYERS)
                break;
        }
        if (usedBackup && n)
            *usedBackup = pass == 1;
    }
    return n;
}
} // namespace Aica
