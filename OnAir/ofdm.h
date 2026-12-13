#pragma once
#include "fec.h"
struct FFT {
    static constexpr int N = 2048;
    array<int, N> rev{};
    array<C, N> rot;
    FFT() {
        for (int i = 0; i < N; i++) {
            rot[i] = polar(1.f, float(-tau * i / N));
            for (int j = 0; j < 11; j++)
                rev[i] = rev[i] * 2 + ((i >> j) & 1);
        }
    }
    void run(C *x) {
        for (int i = 0; i < N; i++)
            if (rev[i] > i)
                swap(x[i], x[rev[i]]);
        for (int h = 1; h < N; h *= 2)
            for (int i = 0; i < N; i += 2 * h)
                for (int j = 0; j < h; j++) {
                    C a = x[i + j], b = x[i + j + h] * rot[j * (1024 / h)];
                    x[i + j] = a + b;
                    x[i + j + h] = a - b;
                }
    }
};
struct Demod {
    static constexpr int F = 196608, T = 2552, N = 2048;
    FFT fft;
    IQ ref = IQ(N), buf;
    vector<int> order;
    Fic fic;
    Soft soft = Soft(75 * 3072);
    int prevBin = 99, lost = 0;
    float strength = 0, offset = 0;
    bool tracking = false;
    Demod() {
        auto r = FindResourceW(nullptr, MAKEINTRESOURCEW(101), RT_RCDATA);
        if (!r || SizeofResource(nullptr, r) != T * sizeof(C))
            throw L"기준 신호를 읽지 못했습니다";
        memcpy(ref.data(), (const char *)LockResource(LoadResource(nullptr, r)) + 504 * sizeof(C),
               N * sizeof(C));
        fft.run(ref.data());
        for (int i = 0, k = 0; i < N; i++, k = (13 * k + 511) % 2048)
            if (k >= 256 && k <= 1792 && k != 1024)
                order.push_back((k + 1024) % 2048);
        buf.reserve(F * 3);
    }
    void push(View data) {
        for (size_t i = 1; i < data.size(); i += 2)
            buf.emplace_back(data[i - 1] - 127.5f, data[i] - 127.5f);
    }
    int nullStart() {
        // Two consecutive nulls reduce false locks on impulses.
        double sum = 0, best = 1e30, total = 0;
        int start = 0;
        for (int i = 0; i < F + 2656; i++) {
            sum += norm(buf[i]) + norm(buf[i + F]);
            if (i < F)
                total += norm(buf[i]) + norm(buf[i + F]);
            if (i >= 2656)
                sum -= norm(buf[i - 2656]) + norm(buf[i - 2656 + F]);
            if (i >= 2655 && sum < best) {
                best = sum;
                start = i - 2655;
            }
        }
        strength = 10 * log10((total + 1) * 2656 / (F * (best + 1)));
        return start + 2656;
    }
    // Fractional offset from CP. Resolve integer kHz and delay via PRS matched filter.
    int timing(int hint) {
        C cp{};
        for (int i = 0; i < 20; i++)
            for (int j = 80; j < 420; j++) {
                int k = hint + i * T + j;
                cp += conj(buf[k]) * buf[k + N];
            }
        float frac = arg(cp);
        IQ z(N), x(N);
        for (int i = 0; i < N; i++)
            z[i] = buf[hint + 320 + i] * polar(1.f, -frac * i / N);
        fft.run(z.data());
        float best = 0;
        int bin = 0, dt = 0;
        for (int b = -24; b <= 24; b++) {
            if (tracking && abs(b - prevBin) > 1)
                continue;
            for (int i = 0; i < N; i++)
                x[i] = conj(z[(i + b + N) % N]) * ref[i];
            fft.run(x.data());
            for (int i = 0; i < N; i++) {
                float v = norm(x[i]);
                if (v > best) {
                    best = v;
                    bin = b;
                    dt = i > N / 2 ? i - N : i;
                }
            }
        }
        offset = 1000 * (bin + frac / tau);
        prevBin = bin;
        return hint + dt - 184;
    }
    // Return -1 for more input, 0 on loss, 1..12 for valid FIB count.
    int step(bool media) {
        if (buf.size() < size_t(tracking ? F + 2500 : 2 * F + 5000))
            return -1;
        int hint = tracking ? 1024 : nullStart();
        if (!tracking && strength < 1.15f) {
            buf.erase(buf.begin(), buf.begin() + F);
            return 0;
        }
        int start = timing(hint);
        if (start < 0 || start + 76 * T > int(buf.size())) {
            tracking = false;
            buf.erase(buf.begin(), buf.begin() + F);
            return 0;
        }
        IQ prev(N), cur(N), lo(N);
        double omega = -tau * offset / 2048000;
        for (int i = 0; i < N; i++)
            lo[i] = polar(1.f, float(omega * i));
        for (int s = 0; s < (media ? 76 : 4); s++) {
            C w = polar(1.f, float(omega * T * s));
            auto p = &buf[start + s * T + 404];
            for (int j = 0; j < N; j++)
                cur[j] = p[j] * lo[j] * w;
            fft.run(cur.data());
            if (s) {
                auto f = &soft[(s - 1) * 3072];
                double energy = 1;
                for (int j = 0; j < 1536; j++) {
                    int k = order[j];
                    C d = cur[k] * conj(prev[k]);
                    f[j] = d.real();
                    f[j + 1536] = d.imag();
                    energy += norm(d);
                }
                float scale = sqrt(1536 / energy);
                for (int j = 0; j < 3072; j++)
                    f[j] *= scale;
            }
            prev.swap(cur);
        }
        int valid = fic.read(soft.data());
        lost = valid ? 0 : lost + 1;
        tracking = valid || (tracking && lost < 3);
        buf.erase(buf.begin(), buf.begin() + (tracking ? start + F - 1024 : F));
        return valid;
    }
};
