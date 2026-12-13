#pragma once
#include <stdint.h>
#include <vector>

namespace Aica {
class DspReverb {
  public:
    DspReverb();
    void Reset();
    void Configure(float feedback,float damp) {
        for(auto &c:m_combs_l){c.feedback=feedback;c.damp=damp;}
        for(auto &c:m_combs_r){c.feedback=feedback;c.damp=damp;}
    }
    void Process(int32_t in_l, int32_t in_r, int32_t &out_l, int32_t &out_r);
    void SetEnabled(bool en) { m_enabled = en; }
    bool IsEnabled() const { return m_enabled; }

  private:
    bool m_enabled = true;

    struct CombFilter {
        std::vector<float> buffer;
        size_t buf_idx = 0;
        float filter_store = 0.0f;
        float feedback = 0.8f;
        float damp = 0.2f;
    };

    struct AllPassFilter {
        std::vector<float> buffer;
        size_t buf_idx = 0;
        float feedback = 0.5f;
    };

    static constexpr int NUM_COMBS = 8;
    static constexpr int NUM_ALLPASS = 4;

    CombFilter m_combs_l[NUM_COMBS];
    CombFilter m_combs_r[NUM_COMBS];
    AllPassFilter m_allpass_l[NUM_ALLPASS];
    AllPassFilter m_allpass_r[NUM_ALLPASS];
};
} // namespace Aica
