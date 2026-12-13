#pragma once
#include "common.h"
// FIC, MSC. EN 300 401 mode I, long form EEP 3A/3B.
struct Fec {
    vector<int> pos;
    int bits;
    Fec(int rate = 0, bool b = false) : bits(rate ? rate * 24 : 768) {
        int n = 0;
        auto add = [&](int times, const char *pat) {
            while (times-- > 0)
                for (auto p = pat; *p; p++, n++)
                    if (*p == '1')
                        pos.push_back(n);
        };
        if (!rate) {
            add(21 * 4, "11101110111011101110111011101110");
            add(12, "11101110111011101110111011101100");
        } else if (b) {
            add(4 * (24 * (rate / 32) - 3), "11001000110010001100100011001000");
            add(12, "11001000110010001100100010001000");
        } else {
            add(4 * (6 * (rate / 8) - 3), "11001100110011001100110011001100");
            add(12, "11001100110011001100110011001000");
        }
        add(6, "1100");
    }
    Bytes decode(const float *data) const {
        Soft soft(bits * 4 + 24);
        Bytes raw(bits + 6), out(bits / 8);
        for (size_t i = 0; i < pos.size(); i++)
            soft[pos[i]] = data[i];
        double metric;
        if (dmb_viterbi(soft.data(), soft.size(), raw.data(), &metric))
            throw L"오류 정정에 실패했습니다";
        unsigned reg = 511;
        for (int i = 0; i < bits; i++) {
            int v = ((reg >> 8) ^ (reg >> 4)) & 1;
            reg = reg * 2 + v;
            out[i / 8] |= (v ^ raw[i]) << (7 - i % 8);
        }
        return out;
    }
};
struct Sub {
    int start = 0, size = 0, rate = 0;
    bool b = false;
};
struct Station {
    int block = 0;
    unsigned id = 0;
    wstring name;
    Sub sub;
};
struct Fic {
    map<unsigned, wstring> names;
    map<unsigned, int> services;
    map<int, Sub> subs;
    Fec fec;
    vector<Station> list(int block) {
        vector<Station> out;
        for (auto [id, k] : services)
            if (subs.count(k))
                out.push_back({block, id, names[id].empty() ? fmt(L"DMB %04X", id) : names[id], subs[k]});
        return out;
    }
    void fig(int kind, const uint8_t *p, int len) {
        int e = *p & (kind ? 7 : 31), i = 1;
        if (kind == 0 && !(*p & 192)) {
            if (e == 1)
                while (i + 3 <= len) {
                    int k = p[i] >> 2, start = be(p + i) & 1023, c = p[i + 2];
                    i += 3;
                    if (!(c & 128))
                        continue;
                    if (i >= len)
                        return;
                    int n = (c & 3) * 256 + p[i++];
                    bool b = c & 16;
                    if ((c & 0x6c) != 8 || !n || n + start > 864 || n % (b ? 18 : 6))
                        continue;
                    subs[k] = {start, n, b ? n / 18 * 32 : n / 6 * 8, b};
                }
            if (e == 2) {
                int w = (*p & 32) ? 4 : 2;
                while (i + w + 1 <= len) {
                    unsigned id = 0;
                    for (int j = 0; j < w; j++)
                        id = (id << 8) | p[i++];
                    int cnt = p[i++] & 15;
                    for (int j = 0; j < cnt; j++, i += 2) {
                        if (i + 2 > len)
                            return;
                        if (p[i] == 0x58 && (p[i + 1] & 3) == 2)
                            services[id] = p[i + 1] >> 2;
                    }
                }
            }
        } else if (kind == 1 && !(*p & 8) && (e == 1 || e == 5)) {
            int w = e == 1 ? 2 : 4;
            if (len != w + 19)
                return;
            unsigned id = 0;
            while (i <= w)
                id = (id << 8) | p[i++];
            names[id] = wide((const char *)p + i, 16, (*p >> 4) == 15 ? CP_UTF8 : 949);
        }
    }
    int read(const float *data) {
        int valid = 0;
        for (int wi = 0; wi < 4; wi++) {
            auto bytes = fec.decode(data + wi * 2304);
            for (int j = 0; j < 3; j++) {
                auto p = bytes.data() + 32 * j;
                uint16_t crc = 65535;
                for (int i = 0; i < 30; i++) {
                    crc ^= p[i] << 8;
                    for (int b = 0; b < 8; b++)
                        crc = uint16_t((crc << 1) ^ ((crc & 32768) ? 0x1021 : 0));
                }
                if ((crc ^ 65535) != be(p + 30))
                    continue;
                valid++;
                for (int i = 0; i < 30 && p[i] != 255;) {
                    int h = p[i++], n = h & 31;
                    if (!n || i + n > 30)
                        break;
                    fig(h >> 5, p + i, n);
                    i += n;
                }
            }
        }
        return valid;
    }
};
// Shortened Reed-Solomon RS(204,188). Berlekamp-Massey and GF(256) elimination.
struct RS {
    int ex[510]{}, lg[256]{};
    RS() {
        for (int i = 0, x = 1; i < 255; i++) {
            ex[i] = ex[i + 255] = x;
            lg[x] = i;
            x *= 2;
            if (x & 256)
                x ^= 0x11d;
        }
    }
    int mul(int a, int b) { return a && b ? ex[lg[a] + lg[b]] : 0; }
    int divg(int a, int b) { return a ? ex[255 + lg[a] - lg[b]] : 0; }
    bool fix(uint8_t *p) {
        int s[16]{};
        auto synd = [&]() {
            int any = 0;
            for (int j = 0; j < 16; j++) {
                int v = 0;
                for (int i = 0; i < 204; i++)
                    v = mul(v, ex[j]) ^ p[i];
                any |= s[j] = v;
            }
            return any;
        };
        if (!synd())
            return true;
        array<int, 17> c{1}, b{1};
        int d = 0, m = 1, prev = 1;
        for (int n = 0; n < 16; n++) {
            int delta = s[n];
            for (int i = 1; i <= d; i++)
                delta ^= mul(c[i], s[n - i]);
            if (!delta) {
                m++;
                continue;
            }
            auto old = c;
            for (int i = 0; i < 17 - m; i++)
                c[i + m] ^= mul(divg(delta, prev), b[i]);
            if (2 * d <= n) {
                d = n + 1 - d;
                b = old;
                prev = delta;
                m = 1;
            } else
                m++;
        }
        if (!d || d > 8)
            return false;
        vector<int> pos;
        for (int i = 0; i < 204; i++) {
            int v = 0;
            for (int j = d; j >= 0; j--)
                v = mul(v, ex[52 + i]) ^ c[j];
            if (!v)
                pos.push_back(i);
        }
        if (pos.size() != d)
            return false;
        int a[8][9]{};
        for (int i = 0; i < d; i++) {
            for (int j = 0; j < d; j++)
                a[i][j] = ex[(i * (203 - pos[j])) % 255];
            a[i][d] = s[i];
        }
        for (int j = 0; j < d; j++) {
            int k = j;
            while (k < d && !a[k][j])
                k++;
            if (k == d)
                return false;
            swap(a[k], a[j]);
            int pivot = a[j][j];
            for (int i = 0; i <= d; i++)
                a[j][i] = divg(a[j][i], pivot);
            for (int r = 0; r < d; r++)
                if (r != j) {
                    int f = a[r][j];
                    for (int i = 0; i <= d; i++)
                        a[r][i] ^= mul(f, a[j][i]);
                }
        }
        for (int j = 0; j < d; j++)
            p[pos[j]] ^= a[j][d];
        return !synd();
    }
};
struct Msc {
    Sub sub;
    Fec fec;
    RS rs;
    array<Soft, 16> ring;
    unsigned seq = 0;
    Bytes buffer;
    int bad = 0, packets = 0, failed = 0;
    bool sync = false;
    Msc(Sub s) : sub(s), fec(s.rate, s.b) {
        if (!s.rate || s.start < 0 || s.start + s.size > 864 || s.size * 64 != fec.pos.size())
            throw L"지원되지 않는 보호 형식";
    }
    void frame(const float *x, function<void(View)> deliver) {
        constexpr int delay[] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
        for (int i = 0; i < 4; i++) {
            auto p = x + 64 * (i * 864 + sub.start);
            int n = sub.size * 64;
            ring[seq % 16].assign(p, p + n);
            if (++seq < 16)
                continue;
            Soft v(n);
            for (int j = 0; j < n; j++)
                v[j] = ring[(seq + delay[j % 16]) % 16][j];
            auto bytes = fec.decode(v.data());
            buffer.insert(buffer.end(), bytes.begin(), bytes.end());
        }
        if (!sync) {
            if (buffer.size() < 204 * 24)
                return;
            int best = 0, start = 0;
            for (int j = 0; j < 204; j++) {
                int score = 0;
                for (int k = 0; k < 24; k++)
                    score += buffer[j + k * 204] == 0x47;
                if (score > best) {
                    best = score;
                    start = j;
                }
            }
            if (best < 16) {
                buffer.erase(buffer.begin(), buffer.end() - 204 * 11);
                return;
            }
            buffer.erase(buffer.begin(), buffer.begin() + start);
            sync = true;
        }
        size_t i = 0;
        while (i + 2448 <= buffer.size()) {
            uint8_t pkt[204];
            for (int j = 0; j < 204; j++)
                pkt[j] = buffer[i + j + 204 * (j % 12)];
            i += 204;
            if (rs.fix(pkt) && pkt[0] == 0x47) {
                bad = 0;
                packets++;
                deliver({pkt, 188});
            } else {
                failed++;
                if (++bad >= 20) {
                    sync = false;
                    bad = 0;
                    break;
                }
            }
        }
        buffer.erase(buffer.begin(), buffer.begin() + i);
    }
};
