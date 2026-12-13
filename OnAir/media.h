#pragma once
#include "common.h"
struct Frame {
    int w, h;
    vector<uint32_t> pixels;
};
using Picture = shared_ptr<Frame>;
using Pcm = function<void(const int16_t *, int, int, long long)>;
using Video = function<void(Picture, long long)>;
struct Media {
    ISVCDecoder *dec = nullptr;
    Bytes asc, avcc, headers;
    int width = 4, rate = 0;
    bool waiting = true;
    Pcm audio;
    Video video;
    Media(Pcm a, Video v) : audio(a), video(v) {}
    ~Media() {
        bs_end();
        if (dec) {
            dec->Uninitialize();
            WelsDestroyDecoder(dec);
        }
    }
    static bool append(Bytes &out, View v) {
        if (v.empty())
            return false;
        out.insert(out.end(), {0, 0, 0, 1});
        out.insert(out.end(), v.begin(), v.end());
        return true;
    }
    bool setup(View h) {
        if (h.size() < 7 || h[0] != 1)
            return false;
        width = 1 + (h[4] & 3);
        int count = h[5] & 31;
        size_t i = 6;
        headers.clear();
        for (int pass = 0; pass < 2; pass++) {
            if (pass) {
                if (i >= h.size())
                    return false;
                count = h[i++];
            }
            if (!count)
                return false;
            for (int j = 0; j < count; j++) {
                if (i + 2 > h.size())
                    return false;
                int n = be(&h[i]);
                i += 2;
                if (i + n > h.size() || !append(headers, h.subspan(i, n)))
                    return false;
                i += n;
            }
        }
        if (!dec) {
            if (WelsCreateDecoder(&dec) != 0 || !dec)
                return false;
            SDecodingParam p{};
            p.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
            p.eEcActiveIdc = ERROR_CON_DISABLE;
            if (dec->Initialize(&p) != 0)
                throw L"영상 디코더를 초기화하지 못했습니다";
            int quiet = 0;
            dec->SetOption(DECODER_OPTION_TRACE_LEVEL, &quiet);
        }
        waiting = true;
        return true;
    }
    void picture(View h, View au, long long pts) {
        if (!ranges::equal(h, avcc)) {
            if (!setup(h))
                return;
            avcc.assign(h.begin(), h.end());
        }
        if (!dec)
            return;
        Bytes annex;
        bool key = false;
        while (au.size() >= width) {
            unsigned n = 0;
            for (int i = 0; i < width; i++)
                n = n * 256 + au[i];
            au = au.subspan(width);
            if (!n || n > au.size())
                return;
            key |= (au[0] & 31) == 5;
            append(annex, au.first(n));
            au = au.subspan(n);
        }
        if (!au.empty() || annex.empty() || (waiting && !key))
            return;
        if (key)
            annex.insert(annex.begin(), headers.begin(), headers.end());
        SBufferInfo b{};
        unsigned char *yuv[3] = {};
        int err = dec->DecodeFrameNoDelay(annex.data(), int(annex.size()), yuv, &b);
        if (err) {
            waiting = true;
            return;
        }
        waiting = false;
        if (!b.iBufferStatus || !yuv[0] || !yuv[1] || !yuv[2])
            return;
        auto &s = b.UsrData.sSystemBuffer;
        int w = s.iWidth, hgt = s.iHeight;
        if (w <= 0 || hgt <= 0 || w > 1920 || hgt > 1088)
            return;
        auto pic = make_shared<Frame>();
        pic->w = w;
        pic->h = hgt;
        pic->pixels.resize(w * hgt);
        for (int y = 0; y < hgt; y++)
            for (int x = 0; x < w; x++) {
                int k = (y / 2) * s.iStride[1] + (x / 2),
                    l = 298 * (yuv[0][y * s.iStride[0] + x] - 16) + 128;
                int u = yuv[1][k] - 128, v = yuv[2][k] - 128;
                auto clip = [](int a) { return clamp(a >> 8, 0, 255); };
                pic->pixels[y * w + x] = 0xff000000u | (clip(l + 409 * v) << 16) |
                                         (clip(l - 100 * u - 208 * v) << 8) | clip(l + 516 * u);
            }
        video(pic, pts);
    }
    void sound(View h, View au, long long pts) {
        if (h.size() != 5)
            return;
        if (!rate || !ranges::equal(h, asc)) {
            rate = bs_init(h.data());
            if (!rate)
                return;
            asc.assign(h.begin(), h.end());
        }
        int count = max(1, int(h[2] >> 3));
        for (int i = 0; i < count; i++) {
            if (au.size() < 2)
                return;
            unsigned n = be(au.data()) >> 5;
            if (n < 8 || n > au.size() || (i == count - 1 && n != au.size()))
                return;
            auto pcm = bs_run(au.data(), n);
            if (pcm)
                audio(pcm, 1024, rate, (pts + i * 1024LL * 90000 / rate) & 0x1ffffffffLL);
            au = au.subspan(n);
        }
    }
};
struct BadPacket {};
struct Bits {
    View data;
    size_t pos = 0;
    long long read(int n) {
        if (n > 48 || pos + n > data.size() * 8)
            throw BadPacket{};
        long long v = 0;
        while (n--) {
            v = v * 2 + ((data[pos / 8] >> (7 - pos % 8)) & 1);
            pos++;
        }
        return v;
    }
};
View sl(View raw, View cfg, long long &stamp) {
    if (cfg.size() != 16 || be(cfg.data()) != 0xc6 || cfg[10] != 33 || cfg[11] > 33 || cfg[2] ||
        cfg[3] != 1 || cfg[4] != 95 || cfg[5] != 144)
        throw BadPacket{};
    Bits r{raw};
    if (r.read(2) != 3)
        throw BadPacket{};
    bool ocr = cfg[11] && r.read(1);
    if (r.read(1))
        throw BadPacket{};
    if (ocr)
        r.read(cfg[11]);
    int d = r.read(1), c = r.read(1);
    stamp = -1;
    if (d)
        stamp = r.read(33);
    if (c)
        stamp = r.read(33);
    return raw.subspan((r.pos + 7) / 8);
}
View cut(View a, size_t n) {
    if (n > a.size())
        throw BadPacket{};
    return a.subspan(n);
}
vector<pair<int, View>> desc(View a, bool mp = true) {
    vector<pair<int, View>> out;
    while (!a.empty()) {
        if (a.size() < 2)
            throw BadPacket{};
        int tag = a[0];
        a = a.subspan(1);
        unsigned n = 0;
        for (int i = 0;; i++) {
            if (a.empty() || i >= 4)
                throw BadPacket{};
            int q = a[0];
            a = a.subspan(1);
            if (!mp) {
                n = q;
                break;
            }
            n = n * 128 + (q & 127);
            if (!(q & 128))
                break;
        }
        if (n > a.size())
            throw BadPacket{};
        out.emplace_back(tag, a.first(n));
        a = a.subspan(n);
    }
    return out;
}
View child(View a, int tag) {
    for (auto [t, v] : desc(a))
        if (t == tag)
            return v;
    return {};
}
struct Track {
    Bytes cfg, header, pes;
    int cc = -1;
    bool video = false;
};
struct Demux {
    Media &media;
    int pmt = -1;
    map<int, int> ids;
    map<int, Bytes> od;
    map<int, Track> tracks;
    Demux(Media &m) : media(m) {}
    static View esBody(View v) {
        if (v.size() < 3 || (v[2] & 64))
            throw BadPacket{};
        return cut(v, 3 + ((v[2] & 128) ? 2 : 0) + ((v[2] & 32) ? 2 : 0));
    }
    void readMap(View s) {
        if (s.size() < 12)
            return;
        size_t i = 12 + (be(&s[10]) & 4095);
        if (i > s.size())
            return;
        map<int, Bytes> configs;
        for (auto [tag, d] : desc(s.subspan(12, i - 12), false))
            if (tag == 29) {
                for (auto [t, es] : desc(cut(child(cut(d, 2), 2), 7)))
                    if (t == 3) {
                        View cfg = child(esBody(es), 6);
                        configs[be(es.data())] = Bytes(cfg.begin(), cfg.end());
                    }
            }
        map<int, int> mp;
        map<int, Bytes> object;
        while (i + 5 <= s.size()) {
            int type = s[i], pid = be(&s[i + 1]) & 8191, len = be(&s[i + 3]) & 4095;
            i += 5;
            if (i + len > s.size())
                return;
            for (auto [tag, d] : desc(s.subspan(i, len), false))
                if (tag == 30 && d.size() == 2) {
                    int id = be(d.data());
                    if (type == 19)
                        object[pid] = configs[id];
                    if (type == 18)
                        mp[id] = pid;
                }
            i += len;
        }
        if (ids != mp) {
            tracks.clear();
            media.waiting = true;
        }
        ids = mp;
        od = object;
    }
    void readOD(View s, int pid) {
        if (s.size() < 10)
            return;
        long long t;
        auto raw = s.subspan(8);
        if (!od[pid].empty())
            raw = sl(raw, od[pid], t);
        else if (raw[0] == 192)
            raw = raw.subspan(1);
        else
            return;
        for (auto [cmd, pay] : desc(raw))
            if (cmd == 1)
                for (auto [tag, obj] : desc(pay))
                    if (tag == 1)
                        for (auto [typ, es] : desc(cut(obj, 2)))
                            if (typ == 3) {
                                auto body = esBody(es), dc = child(body, 4), cfg = child(body, 6);
                                int id = be(es.data());
                                if (dc.size() < 13 || cfg.size() != 16 || !ids.count(id))
                                    continue;
                                bool video = dc[0] == 33 && (dc[1] >> 2) == 4;
                                if (!video && !(dc[0] == 64 && (dc[1] >> 2) == 5))
                                    continue;
                                auto header = child(dc.subspan(13), 5);
                                if (header.empty())
                                    continue;
                                Track &tr = tracks[ids[id]];
                                tr.video = video;
                                tr.cfg.assign(cfg.begin(), cfg.end());
                                tr.header.assign(header.begin(), header.end());
                            }
    }
    void psi(int pid, View v) {
        if (v.empty())
            return;
        auto s = cut(v, 1 + v[0]);
        if (s.size() < 12 || (s[1] & 240) != 176 || !(s[5] & 1))
            return;
        int len = (be(&s[1]) & 4095) + 3;
        if (len < 12 || len > s.size())
            return;
        s = s.first(len);
        unsigned crc = ~0u;
        for (unsigned b : s) {
            crc ^= b << 24;
            for (int j = 0; j < 8; j++)
                crc = (crc << 1) ^ ((crc >> 31) ? 0x04c11db7 : 0);
        }
        if (crc)
            return;
        s = s.first(len - 4);
        if (!pid && !s[0]) {
            for (size_t i = 8; i + 4 <= s.size(); i += 4)
                if (be(&s[i])) {
                    pmt = be(&s[i + 2]) & 8191;
                    break;
                }
        } else if (pid == pmt && s[0] == 2)
            readMap(s);
        else if (od.count(pid) && s[0] == 5)
            readOD(s, pid);
    }
    void packet(View p) try {
        if (p.size() != 188 || p[0] != 71 || p[1] & 128 || p[3] & 192 || !(p[3] & 16))
            return;
        int pid = be(&p[1]) & 8191, cc = p[3] & 15;
        bool first = p[1] & 64;
        View raw = cut(p, (p[3] & 32) ? 5 + p[4] : 4);
        if (!tracks.count(pid)) {
            if (first && (!pid || pid == pmt || od.count(pid)))
                psi(pid, raw);
            return;
        }
        Track &tr = tracks[pid];
        auto &pes = tr.pes;
        if (tr.cc >= 0 && cc != ((tr.cc + 1) & 15)) {
            pes.clear();
            if (tr.video)
                media.waiting = true;
        }
        tr.cc = cc;
        if (first)
            pes.clear();
        else if (pes.empty())
            return;
        pes.insert(pes.end(), raw.begin(), raw.end());
        if (pes.size() < 9)
            return;
        int n = be(&pes[4]) + 6;
        if (n < 9 || pes[0] || pes[1] || pes[2] != 1) {
            pes.clear();
            return;
        }
        if (pes.size() < n)
            return;
        Bytes data;
        data.swap(pes);
        long long pts;
        auto au = sl(cut(View(data).first(n), 9 + data[8]), tr.cfg, pts);
        if (pts < 0 || au.empty())
            return;
        if (tr.video)
            media.picture(tr.header, au, pts);
        else
            media.sound(tr.header, au, pts);
    } catch (BadPacket &) {
    }
};
