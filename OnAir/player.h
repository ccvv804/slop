#pragma once
#include "source.h"
#include "fm.h"
#include "media.h"
struct Sound {
    struct Slot {
        WAVEHDR h{};
        vector<int16_t> data;
    };
    array<Slot, 32> slots;
    HWAVEOUT out = nullptr;
    unsigned pos = 0, rate = 0;
    atomic<int> &volume;
    bool paused = false;
    Sound(atomic<int> &v) : volume(v) {}
    void close() {
        if (!out)
            return;
        waveOutReset(out);
        for (auto &p : slots) {
            if (p.h.dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(out, &p.h, sizeof p.h);
            p.h = {};
        }
        waveOutClose(out);
        out = nullptr;
    }
    ~Sound() { close(); }
    int queued() {
        int n = 0;
        for (auto &p : slots)
            if (p.h.dwFlags & WHDR_INQUEUE)
                n += p.h.dwBufferLength / 4;
        return n;
    }
    void write(const int16_t *pcm, int n, int sampleRate, bool liveFM) {
        if (!out || rate != sampleRate) {
            close();
            rate = sampleRate;
            WAVEFORMATEX fmt{WAVE_FORMAT_PCM, 2, rate, rate * 4, 4, 16, 0};
            if (waveOutOpen(&out, WAVE_MAPPER, &fmt, 0, 0, 0) != MMSYSERR_NOERROR) {
                out = nullptr;
                throw L"Windows 소리 출력 장치를 확인해 주세요";
            }
            waveOutPause(out);
            paused = true;
        }
        auto &p = slots[pos++ % slots.size()];
        auto &h = p.h;
        if (h.dwFlags & WHDR_INQUEUE) {
            close();
            write(pcm, n, sampleRate, liveFM);
            return;
        }
        if (h.dwFlags & WHDR_PREPARED)
            waveOutUnprepareHeader(out, &h, sizeof h);
        h = {};
        p.data.resize(n * 2);
        int v = volume.load();
        for (int i = 0; i < n * 2; i++)
            p.data[i] = int(pcm[i]) * v / 100;
        h.lpData = (char *)p.data.data();
        h.dwBufferLength = n * 4;
        if (waveOutPrepareHeader(out, &h, sizeof h) || waveOutWrite(out, &h, sizeof h))
            throw L"오디오 출력에 실패했습니다";
        if (paused && queued() >= int(rate) * (liveFM ? 65 : 245) / 1000) {
            waveOutRestart(out);
            paused = false;
        }
    }
};
struct Recording {
    FILE *f = nullptr;
    bool fm = false;
    uint32_t size = 0;
    ~Recording() { close(); }
    void close() {
        if (f) {
            if (fm) {
                uint32_t len = size + 36;
                fseek(f, 4, 0);
                fwrite(&len, 4, 1, f);
                fseek(f, 40, 0);
                fwrite(&size, 4, 1, f);
            }
            fclose(f);
            f = nullptr;
        }
    }
    void add(const void *p, size_t n, bool radio, const wstring &folder) {
        if (!f) {
            SYSTEMTIME t;
            GetLocalTime(&t);
            fm = radio;
            size = 0;
            auto file = folder +
                        fmt(L"OnAir_%04d%02d%02d_%02d%02d%02d_%03d", t.wYear, t.wMonth, t.wDay, t.wHour,
                            t.wMinute, t.wSecond, t.wMilliseconds) +
                        (fm ? L".wav" : L".ts");
            f = _wfopen(file.c_str(), L"wbx");
            if (!f)
                throw L"저장 실패 · 앱 폴더 쓰기 권한을 확인하세요";
            if (fm) {
                uint32_t hdr[] = {0x46464952, 0,      0x45564157, 0x20746d66, 16, 0x00020001,
                                  48000,      192000, 0x00100004, 0x61746164, 0};
                fwrite(hdr, 1, 44, f);
            }
        }
        if (fwrite(p, 1, n, f) != n)
            throw L"저장 공간이 부족합니다";
        size += n;
        if (size > 0xf0000000u)
            close();
    }
};
struct Job {
    Settings cfg;
    bool fm = false, scan = false;
    int dial = 951;
    Station station;
    wstring path;
};
struct Snapshot {
    wstring message = L"대기 중";
    vector<Station> tv;
    vector<int> radio;
    Picture image;
    array<float, 96> trace{};
    int quality = 0, progress = 0, frames = 0, audio = 0, rate = 0, errors = 0, packets = 0;
    bool running = false, scanning = false, stereo = false;
};
struct Engine {
    mutex lock;
    condition_variable signal;
    atomic<bool> cancel{false}, record{false}, stereo{true};
    atomic<int> volume{35}, delay{0};
    bool quit = false, pending = false;
    Job next;
    Snapshot state;
    wstring folder;
    thread worker;
    Engine(wstring root) : folder(root), worker([this] { loop(); }) {}
    ~Engine() {
        {
            lock_guard g(lock);
            quit = true;
            cancel = true;
            signal.notify_all();
        }
        worker.join();
    }
    void start(Job j) {
        lock_guard g(lock);
        cancel = true;
        record = false;
        pending = true;
        next = j;
        state = {};
        state.running = true;
        state.scanning = j.scan;
        state.message = L"수신기 연결 중";
        signal.notify_one();
    }
    void stop() {
        lock_guard g(lock);
        pending = false;
        cancel = true;
        record = false;
        state.running = false;
        state.scanning = false;
        state.image.reset();
        state.quality = 0;
        state.message = L"대기 중";
    }
    Snapshot snapshot() {
        lock_guard g(lock);
        return state;
    }
    void status(wstring m, int progress = 0) {
        lock_guard g(lock);
        if (cancel)
            return;
        state.message = m;
        state.progress = progress;
    }
    void loop() {
        for (;;) {
            unique_lock g(lock);
            signal.wait(g, [this] { return pending || quit; });
            if (quit)
                return;
            auto j = next;
            pending = false;
            cancel = false;
            state = {};
            state.running = true;
            state.scanning = j.scan;
            state.message = L"수신기 연결 중";
            g.unlock();
            wstring result = L"검색 완료";
            try {
                Source src(j.cfg, cancel);
                if (!j.path.empty()) {
                    replay(j);
                    result = L"파일 재생 완료";
                } else if (j.scan)
                    scan(src, j.fm);
                else if (j.fm)
                    radio(src, j.dial);
                else
                    tv(src, j.station);
            } catch (const wchar_t *m) {
                result = m;
            } catch (TuningError &) {
                result = L"주파수 설정 실패 · USB를 다시 연결하세요";
            } catch (Stopped &) {
            } catch (...) {
                result = L"수신 오류 · 다시 시도해 주세요";
            }
            g.lock();
            if (cancel)
                continue;
            if (j.scan && result == L"검색 완료") {
                int n = j.fm ? state.radio.size() : state.tv.size();
                result =
                    n ? fmt(L"검색 완료 · %d개 채널", n) : L"채널 없음 · 안테나와 수신 이득을 확인하세요";
                state.progress = 100;
            }
            state.running = state.scanning = false;
            state.message = result;
            state.image.reset();
            record = false;
        }
    }
    void scan(Source &src, bool fm) {
        Bytes data;
        int failures = 0;
        auto tune = [&](int hz) {
            try {
                src.tune(hz, 2048000);
                failures = 0;
                return true;
            } catch (TuningError &) {
                if (++failures >= 3)
                    throw;
                return false;
            }
        };
        if (fm) {
            FmSearch fs;
            for (int i = 0; i < 14; i++) {
                int k = 882 + 15 * i;
                status(fmt(L"FM %.1f MHz 검색 중", k / 10.), i * 100 / 14);
                if (!tune(k * 100000))
                    continue;
                src.read(data);
                fs.measure(data, k);
                lock_guard g(lock);
                if (cancel)
                    return;
                state.radio = fs.stations();
            }
        } else {
            for (int i = 0; i < 21; i++) {
                status(fmt(L"%ls  ·  %.3f MHz 검색 중", blockName(i).c_str(), freq(i) / 1e6), i * 100 / 21);
                if (!tune(freq(i)))
                    continue;
                Demod dem;
                int frames = 0, good = 0;
                for (int k = 0; k < 165; k++) {
                    src.read(data);
                    dem.push(data);
                    int n = dem.step(false);
                    if (n < 0)
                        continue;
                    good += n;
                    if (++frames >= 24 ||
                        (frames >= 10 && !dem.fic.services.empty() &&
                         all_of(dem.fic.services.begin(), dem.fic.services.end(),
                                [&](auto &kv) { return !dem.fic.names[kv.first].empty(); })) ||
                        (!good && (dem.strength < 1.15f || frames >= 3)))
                        break;
                }
                if (good >= 18) {
                    lock_guard g(lock);
                    if (cancel)
                        return;
                    for (auto &s : dem.fic.list(i))
                        state.tv.push_back(s);
                }
            }
        }
    }
    void replay(const Job &j) {
        unique_ptr<FILE, decltype(&fclose)> input(_wfopen(j.path.c_str(), L"rb"), fclose);
        if (!input)
            throw L"선택한 파일을 열 수 없습니다";
        Sound sound(volume);
        int ac = 0, vc = 0, rate = 0;
        long long ptsEnd = 0;
        deque<pair<long long, Picture>> frames;
        auto tick = [&]() {
            if (cancel)
                throw Stopped{};
            if (!rate || sound.paused)
                return;
            long long now = ptsEnd - 90000LL * sound.queued() / rate + delay.load() * 90LL;
            Picture pic;
            while (!frames.empty()) {
                auto diff = ((frames.front().first - now + (1LL << 32)) & 0x1ffffffffLL) - (1LL << 32);
                if (diff > 800 && diff < 180000)
                    break;
                pic = frames.front().second;
                frames.pop_front();
            }
            lock_guard g(lock);
            if (cancel)
                return;
            state.message = L"파일 재생 중";
            state.audio = ac;
            state.frames = vc;
            state.rate = rate;
            if (pic)
                state.image = pic;
        };
        auto samples = [&](const int16_t *p, int n, int r, long long pts) {
            sound.write(p, n, r, false);
            ac++;
            rate = r;
            ptsEnd = pts + n * 90000LL / r;
            tick();
            while (!sound.paused && sound.queued() > r * 3 / 10) {
                Sleep(6);
                tick();
            }
        };
        status(L"녹화 파일 확인 중");
        if (j.fm) {
            uint32_t head[11]{};
            if (fread(head, 1, 44, input.get()) != 44 || head[0] != 0x46464952 || head[2] != 0x45564157 ||
                head[3] != 0x20746d66 || head[4] != 16 || head[5] != 0x00020001 || head[6] != 48000 ||
                head[8] != 0x00100004 || head[9] != 0x61746164)
                throw L"OnAir로 녹음한 WAV 파일을 선택하세요";
            int16_t pcm[2048];
            while (int n = fread(pcm, 4, 1024, input.get())) {
                samples(pcm, n, 48000, ptsEnd);
                lock_guard g(lock);
                state.stereo = true;
                for (int k = 0; k < 96; k++)
                    state.trace[k] = min(1.f, abs(float(pcm[2 * (k * n / 96)])) / 16000);
            }
        } else {
            Media media(samples, [&](Picture p, long long pts) {
                if (frames.size() >= 75)
                    frames.pop_front();
                frames.emplace_back(pts, p);
                vc++;
            });
            Demux demux(media);
            Bytes b(188);
            int count = 0;
            while (fread(b.data(), 1, b.size(), input.get()) == 188) {
                if (cancel)
                    throw Stopped{};
                if (b[0] != 0x47 || (!ac && ++count > 4000))
                    break;
                demux.packet(b);
            }
        }
        if (!ac)
            throw L"재생 가능한 음성이 없습니다. 더 길게 녹화해 주세요.";
        if (sound.paused) {
            waveOutRestart(sound.out);
            sound.paused = false;
        }
        while (sound.queued()) {
            tick();
            Sleep(10);
        }
    }
    void radio(Source &src, int dial) {
        src.tune(dial * 100000 + 300000, 1200000);
        Pipeline pipe(src);
        FM fm;
        Sound sound(volume);
        Recording file;
        while (!cancel) {
            auto data = pipe.next();
            fm.decode(data, stereo.load());
            int n = fm.pcm.size() / 2;
            sound.write(fm.pcm.data(), n, 48000, true);
            if (record)
                file.add(fm.pcm.data(), n * 4, true, folder);
            else
                file.close();
            lock_guard g(lock);
            if (cancel)
                return;
            state.message = L"FM 수신 중";
            state.audio++;
            state.rate = 48000;
            state.quality = int(fm.snr);
            state.stereo = fm.blend > 0.55f;
            for (int i = 0; i < 96; i++) {
                int peak = 0;
                for (int k = n * i / 96; k < n * (i + 1) / 96; k++)
                    peak = max(peak, abs(int(fm.pcm[2 * k])));
                state.trace[i] = min(1.f, peak / 21000.f);
            }
        }
    }
    void tv(Source &src, Station target) {
        src.tune(freq(target.block), 2048000);
        Pipeline pipe(src);
        Sound sound(volume);
        Recording file;
        Demod dem;
        unique_ptr<Msc> msc;
        deque<pair<long long, Picture>> queue;
        long long endPts = -1;
        int frames = 0, ac = 0, vc = 0, rate = 0, miss = 0, silent = 0;
        Media media(
            [&](const int16_t *p, int n, int r, long long pts) {
                sound.write(p, n, r, false);
                rate = r;
                endPts = pts + n * 90000LL / r;
                ac++;
            },
            [&](Picture p, long long pts) {
                if (queue.size() >= 60)
                    queue.pop_front();
                queue.emplace_back(pts, p);
                vc++;
            });
        auto demux = make_unique<Demux>(media);
        while (!cancel) {
            dem.push(pipe.next());
            if (!record)
                file.close();
            int n = dem.step(msc != nullptr);
            if (n >= 0) {
                frames++;
                int last = ac + vc;
                if (!dem.tracking) {
                    msc.reset();
                    demux = make_unique<Demux>(media);
                    media.waiting = true;
                    dem.fic = Fic{};
                    sound.close();
                    queue.clear();
                    endPts = -1;
                    miss++;
                } else if (!msc) {
                    for (auto &s : dem.fic.list(target.block))
                        if (s.id == target.id)
                            msc = make_unique<Msc>(s.sub);
                } else {
                    msc->frame(dem.soft.data() + 9216, [&](View pkt) {
                        if (record)
                            file.add(pkt.data(), pkt.size(), false, folder);
                        demux->packet(pkt);
                    });
                }
                silent = (last == ac + vc) ? silent + 1 : 0;
                lock_guard g(lock);
                if (cancel)
                    return;
                state.quality = n * 100 / 12;
                state.frames = vc;
                state.audio = ac;
                state.rate = rate;
                if (msc) {
                    state.errors = msc->failed;
                    state.packets = msc->packets;
                }
                if (!dem.tracking || silent > 20)
                    state.image.reset();
                if (!dem.tracking)
                    state.message =
                        miss > 10 ? L"신호 없음 · 안테나를 확인해 주세요" : L"방송 신호 찾는 중";
                else if (!msc)
                    state.message = frames > 35 ? L"채널 정보를 다시 검색해 주세요" : L"채널 정보 확인 중";
                else if (silent > 50)
                    state.message = L"재생 대기 · 수신 상태를 확인하세요";
                else if (ac + vc == 0 || silent > 3)
                    state.message = L"방송 동기화 중";
                else
                    state.message = L"방송 수신 중";
            }
            if (!queue.empty()) {
                Picture latest;
                if (endPts < 0) {
                    latest = queue.back().second;
                    queue.clear();
                } else if (!sound.paused) {
                    long long now = endPts - 90000LL * sound.queued() / rate + delay.load() * 90LL;
                    while (!queue.empty()) {
                        long long dt =
                            ((queue.front().first - now + (1LL << 32)) & 0x1ffffffffLL) - (1LL << 32);
                        if (dt > 800 && dt < 180000)
                            break;
                        latest = queue.front().second;
                        queue.pop_front();
                    }
                }
                if (latest) {
                    lock_guard g(lock);
                    if (!cancel)
                        state.image = latest;
                }
            }
        }
    }
};
