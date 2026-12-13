#pragma once
#include "aica_voice.h"
#include <array>
#include <vector>

namespace Aica {
struct Split {
    int program, layer, low, high, soft, loud;
    VoiceParams voice;
};
class MpbBankManager {
    std::vector<std::vector<Split>> banks;
    std::vector<std::vector<int16_t>> waves;
    void Parse(const uint8_t *data, size_t size, std::vector<Split> &bank);

  public:
    bool LoadBankPack(const void *data, size_t size);
    size_t GetTotalInstruments() const { return banks.size(); }
    size_t GetSplitCount() const;
    int Select(int bank, int program, int note, int velocity, VoiceParams *out) const;
    static int MapBank(int channel, int msb, int program);
};
} // namespace Aica
