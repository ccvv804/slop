// DAB K=7, rate 1/4, zero initial/final state. No platform-specific ISA.
#include <array>
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <algorithm>

#if defined(_WIN32)
#define DMB_EXPORT __declspec(dllexport)
#else
#define DMB_EXPORT
#endif

static unsigned parity(unsigned value) noexcept {
    value ^= value >> 16;
    value ^= value >> 8;
    value ^= value >> 4;
    return (0x6996u >> (value & 15u)) & 1u;
}

extern "C" DMB_EXPORT int dmb_viterbi(const float *input, size_t count, uint8_t *output,
                                      double *final_metric) noexcept {
    if (!input || !output || !final_metric || count == 0 || count % 4 || count > 4000000)
        return 1;
    for (size_t i = 0; i < count; ++i)
        if (!std::isfinite(input[i]))
            return 2;
    try {
        constexpr int polys[4] = {0133, 0171, 0145, 0133};
        int signs[64][2][4];
        for (int s = 0; s < 64; ++s)
            for (int j = 0; j < 2; ++j) {
                int reg = ((s >> 5) << 6) | ((s & 31) * 2 + j);
                for (int k = 0; k < 4; ++k)
                    signs[s][j][k] = 1 - 2 * int(parity(unsigned(reg & polys[k])));
            }
        std::array<double, 64> metrics, next;
        metrics.fill(-1e30);
        metrics[0] = 0;
        const size_t steps = count / 4;
        std::vector<uint8_t> choices(steps * 64, 0);
        for (size_t t = 0; t < steps; ++t) {
            for (int s = 0; s < 64; ++s) {
                double best = -1e30;
                for (int j = 0; j < 2; ++j) {
                    int pred = (s & 31) * 2 + j;
                    if (metrics[pred] < -1e20)
                        continue;
                    float branch = 0;
                    for (int k = 0; k < 4; ++k)
                        branch += input[4 * t + k] * signs[s][j][k];
                    double score = metrics[pred] + branch;
                    if (score > best) {
                        best = score;
                        choices[t * 64 + s] = uint8_t(j);
                    }
                }
                next[s] = best;
            }
            metrics = next;
        }
        int state = 0;
        for (size_t t = steps; t-- > 0;) {
            output[t] = uint8_t(state >> 5);
            state = (state & 31) * 2 + choices[t * 64 + state];
        }
        *final_metric = metrics[0];
        return 0;
    } catch (...) {
        return 3;
    }
}
