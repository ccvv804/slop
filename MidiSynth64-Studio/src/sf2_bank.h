#pragma once
#include "aica_voice.h"
#include "midisynth64.h"
#include <map>
#include <memory>
#include <vector>

namespace Aica {
class Sf2Bank {
    struct Region {
        VoiceParams params;
        char name[21]{};
        int low, high, soft, loud;
        int scale, fixedKey, holdScale, decayScale, modHoldScale, modDecayScale;
    };
    struct Preset {
        MS64_Preset info{};
        std::vector<Region> regions, backup;
    };
    std::unique_ptr<int16_t[]> words, extraWords;
    int split = -1;
    std::vector<Preset> presets;
    std::map<int, int> index;
    void Parse(size_t size);

  public:
    const char *KeyName(int preset, int key) const;
    bool HasSupplement() const { return extraWords != nullptr; }
    int PrimaryCount() const { return split < 0 ? Count() : split; }
    void Supplement(Sf2Bank &&other);
    void LoadFile(const wchar_t *path);
    void LoadMemory(const void *data, size_t size);
    int Count() const { return int(presets.size()); }
    bool Info(int i, MS64_Preset &out) const;
    int Find(int bank, int program) const;
    int Resolve(int msb, int lsb, int program, bool drum) const;
    int Select(int preset, int key, int velocity, VoiceParams *out, bool *usedBackup = nullptr) const;
};
} // namespace Aica
