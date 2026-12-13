#pragma once
#include "ofdm.h"
template <int N> struct Filter {
    array<float, N> tap{};
    array<C, N * 2> delay{};
    int pos = 0;
    Filter(float f) {
        float sum = 0;
        for (int i = 0; i < N; i++) {
            double d = tau * (i - N / 2);
            double win = 0.42 - 0.5 * cos(tau * i / (N - 1)) + 0.08 * cos(2 * tau * i / (N - 1));
            sum += tap[i] = float(win * (d ? 2 * sin(f * d) / d : 2 * f));
        }
        for (auto &t : tap)
            t /= sum;
    }
    void put(C x) {
        delay[pos] = delay[pos + N] = x;
        if (++pos == N)
            pos = 0;
    }
    C get() {
        float a = 0, b = 0;
        for (int i = 0; i < N; i++) {
            a += tap[i] * delay[pos + i].real();
            b += tap[i] * delay[pos + i].imag();
        }
        return {a, b};
    }
};
struct FM {
    // RTL center is tuned 300 kHz high. Translate by Fs/4 before decimation.
    Filter<71> channel{100000.f / 1200000};
    Filter<97> audio{15500.f / 240000};
    int count = 0;
    C last{}, pilot{}, slow{}, base{}, deemph{};
    float dc = 0, blend = 0, snr = 0;
    double phase = 0;
    vector<int16_t> pcm;
    void decode(View b, bool stereo) {
        pcm.clear();
        static const C mix[4] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
        double level = 0, noise = 0;
        for (size_t i = 1; i < b.size(); i += 2) {
            channel.put(C(b[i - 1] - 127.5f, b[i] - 127.5f) * mix[count & 3]);
            if (++count % 5)
                continue;
            auto z = channel.get();
            float m = arg(z * conj(last)) * float(240000 / (tau * 75000));
            last = z;
            dc += 0.0001f * (m - dc);
            m -= dc;
            level += norm(z);
            noise += m * m;
            // Recover the 38 kHz stereo subcarrier from the complex 19 kHz pilot phasor.
            C osc = polar(1.f, float(phase));
            phase += tau * 19000 / 240000;
            if (phase >= tau)
                phase -= tau;
            pilot += 0.002f * (m * conj(osc) - pilot);
            slow += 0.001f * (pilot - slow);
            float amp = norm(slow);
            float target = stereo ? clamp((amp - 0.00025f) * 1200, 0.f, 1.f) : 0;
            blend += 0.00008f * (target - blend);
            C p = slow * osc;
            float sub = -4 * p.real() * p.imag() / max(amp, 0.00001f);
            audio.put(C(m, blend * m * sub));
            if (count % 25)
                continue;
            if (count >= 1200000)
                count = 0;
            C a = audio.get();
            base += 0.0025f * (a - base);
            a -= base;
            deemph += 0.242535f * (a - deemph);
            for (float v : {deemph.real() + deemph.imag(), deemph.real() - deemph.imag()})
                pcm.push_back(int16_t(clamp(v * 37000.f, -32767.f, 32767.f)));
        }
        snr = clamp(float(100 - 90 * noise / (1 + b.size() / 10)), 0.f, 100.f);
    }
};
// Classify FM candidates from averaged 2.048 MHz spectra, rejecting isolated DC peaks.
struct FmSearch {
    FFT fft;
    map<int, float> levels;
    void measure(View data, int center) {
        IQ x(2048);
        Soft power(2048, 0);
        for (int j = 0; j + 4096 <= data.size(); j += 4096) {
            for (int i = 0; i < 2048; i++) {
                auto p = data.data() + j + 2 * i;
                x[i] = C(p[0] - 127.5f, p[1] - 127.5f) * (0.5f - 0.5f * fft.rot[i].real());
            }
            fft.run(x.data());
            for (int k = 0; k < 2048; k++)
                power[k] += norm(x[k]);
        }
        auto range = [&](int offset, int a, int b) {
            double v = 0;
            int cnt = 0;
            for (int i = a; i <= b; i++)
                if (abs(i + offset) > 6) {
                    v += power[(offset + i + 2048) % 2048];
                    cnt++;
                }
            return float(v / max(1, cnt) + 1);
        };
        for (int i = -7; i <= 7; i++) {
            int k = i * 100;
            float c = range(k, -71, 71), l = range(k, -159, -92), r = range(k, 92, 159);
            float score = 10 * log10(c / sqrt(l * r));
            if (center + i >= 875 && center + i <= 1080)
                levels[center + i] = score;
        }
    }
    vector<int> stations() {
        vector<int> out;
        for (auto [k, v] : levels) {
            if (v < 6.0f)
                continue;
            if (levels.count(k - 1) && levels.at(k - 1) > v)
                continue;
            if (levels.count(k + 1) && levels.at(k + 1) > v)
                continue;
            out.push_back(k);
        }
        return out;
    }
};
