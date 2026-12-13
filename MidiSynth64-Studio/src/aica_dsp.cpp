#include "aica_dsp.h"
#include <algorithm>

namespace Aica {
static const int COMB_TUNINGS_L[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
static const int COMB_TUNINGS_R[8] = {1116 + 23, 1188 + 23, 1277 + 23, 1356 + 23,
                                      1422 + 23, 1491 + 23, 1557 + 23, 1617 + 23};
static const int ALLPASS_TUNINGS_L[4] = {556, 441, 341, 225};
static const int ALLPASS_TUNINGS_R[4] = {556 + 23, 441 + 23, 341 + 23, 225 + 23};

DspReverb::DspReverb() {
    for (int i = 0; i < NUM_COMBS; i++) {
        m_combs_l[i].buffer.resize(COMB_TUNINGS_L[i], 0.0f);
        m_combs_r[i].buffer.resize(COMB_TUNINGS_R[i], 0.0f);
        m_combs_l[i].feedback = 0.84f;
        m_combs_r[i].feedback = 0.84f;
        m_combs_l[i].damp = 0.2f;
        m_combs_r[i].damp = 0.2f;
    }
    for (int i = 0; i < NUM_ALLPASS; i++) {
        m_allpass_l[i].buffer.resize(ALLPASS_TUNINGS_L[i], 0.0f);
        m_allpass_r[i].buffer.resize(ALLPASS_TUNINGS_R[i], 0.0f);
        m_allpass_l[i].feedback = 0.5f;
        m_allpass_r[i].feedback = 0.5f;
    }
}

void DspReverb::Reset() {
    for (int i = 0; i < NUM_COMBS; i++) {
        std::fill(m_combs_l[i].buffer.begin(), m_combs_l[i].buffer.end(), 0.0f);
        std::fill(m_combs_r[i].buffer.begin(), m_combs_r[i].buffer.end(), 0.0f);
        m_combs_l[i].filter_store = 0.0f;
        m_combs_r[i].filter_store = 0.0f;
        m_combs_l[i].buf_idx = 0;
        m_combs_r[i].buf_idx = 0;
    }
    for (int i = 0; i < NUM_ALLPASS; i++) {
        std::fill(m_allpass_l[i].buffer.begin(), m_allpass_l[i].buffer.end(), 0.0f);
        std::fill(m_allpass_r[i].buffer.begin(), m_allpass_r[i].buffer.end(), 0.0f);
        m_allpass_l[i].buf_idx = 0;
        m_allpass_r[i].buf_idx = 0;
    }
}

void DspReverb::Process(int32_t in_l, int32_t in_r, int32_t &out_l, int32_t &out_r) {
    if (!m_enabled) {
        out_l = 0;
        out_r = 0;
        return;
    }

    float input = (in_l + in_r) * (0.015f / 32768.0f);
    float outL = 0.0f;
    float outR = 0.0f;

    // Parallel comb filters
    for (int i = 0; i < NUM_COMBS; i++) {
        // Left
        float output_l = m_combs_l[i].buffer[m_combs_l[i].buf_idx];
        m_combs_l[i].filter_store =
            (output_l * (1.0f - m_combs_l[i].damp)) + (m_combs_l[i].filter_store * m_combs_l[i].damp);
        m_combs_l[i].buffer[m_combs_l[i].buf_idx] =
            input + (m_combs_l[i].filter_store * m_combs_l[i].feedback);
        if (++m_combs_l[i].buf_idx >= m_combs_l[i].buffer.size())
            m_combs_l[i].buf_idx = 0;
        outL += output_l;

        // Right
        float output_r = m_combs_r[i].buffer[m_combs_r[i].buf_idx];
        m_combs_r[i].filter_store =
            (output_r * (1.0f - m_combs_r[i].damp)) + (m_combs_r[i].filter_store * m_combs_r[i].damp);
        m_combs_r[i].buffer[m_combs_r[i].buf_idx] =
            input + (m_combs_r[i].filter_store * m_combs_r[i].feedback);
        if (++m_combs_r[i].buf_idx >= m_combs_r[i].buffer.size())
            m_combs_r[i].buf_idx = 0;
        outR += output_r;
    }

    // Series allpass filters
    for (int i = 0; i < NUM_ALLPASS; i++) {
        float buf_out_l = m_allpass_l[i].buffer[m_allpass_l[i].buf_idx];
        float new_l = outL + (buf_out_l * m_allpass_l[i].feedback);
        m_allpass_l[i].buffer[m_allpass_l[i].buf_idx] = new_l;
        outL = -outL + buf_out_l;
        if (++m_allpass_l[i].buf_idx >= m_allpass_l[i].buffer.size())
            m_allpass_l[i].buf_idx = 0;

        float buf_out_r = m_allpass_r[i].buffer[m_allpass_r[i].buf_idx];
        float new_r = outR + (buf_out_r * m_allpass_r[i].feedback);
        m_allpass_r[i].buffer[m_allpass_r[i].buf_idx] = new_r;
        outR = -outR + buf_out_r;
        if (++m_allpass_r[i].buf_idx >= m_allpass_r[i].buffer.size())
            m_allpass_r[i].buf_idx = 0;
    }

    out_l = (int32_t)(outL * 32768.0f * 0.4f);
    out_r = (int32_t)(outR * 32768.0f * 0.4f);
}
} // namespace Aica
