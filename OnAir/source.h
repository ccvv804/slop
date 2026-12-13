#pragma once
#include "common.h"
struct Settings {
    int gain = 58, index = 0, port = 1234;
    bool tcp = false;
    wstring host = L"127.0.0.1";
};
struct Stopped {};
struct TuningError {};
struct Source {
    Settings s;
    atomic<bool> &stop;
    rtlsdr_dev_t *dev = nullptr;
    SOCKET sock = INVALID_SOCKET;
    static constexpr int block = 65536;
    Source(Settings conf, atomic<bool> &cancel) : s(conf), stop(cancel) {}
    ~Source() {
        if (dev)
            rtlsdr_close(dev);
        if (sock != INVALID_SOCKET)
            closesocket(sock);
    }
    void check() {
        if (stop)
            throw Stopped{};
    }
    void waitSocket(bool write, ULONGLONG deadline) {
        for (;;) {
            check();
            if (GetTickCount64() > deadline)
                throw L"RTL-TCP 응답이 없습니다";
            fd_set f;
            FD_ZERO(&f);
            FD_SET(sock, &f);
            timeval tv{0, 100000};
            int n = select(0, write ? nullptr : &f, write ? &f : nullptr, nullptr, &tv);
            if (n < 0)
                throw L"네트워크 연결 오류";
            if (n)
                return;
        }
    }
    void transfer(uint8_t *p, int n, bool write = false) {
        auto limit = GetTickCount64() + 3000;
        while (n) {
            waitSocket(write, limit);
            int k = write ? send(sock, (char *)p, n, 0) : recv(sock, (char *)p, n, 0);
            if (k < 0 && WSAGetLastError() == WSAEWOULDBLOCK)
                continue;
            if (k <= 0)
                throw L"RTL-TCP 연결이 끊겼습니다";
            p += k;
            n -= k;
        }
    }
    void command(int k, unsigned v) {
        uint8_t b[5] = {uint8_t(k)};
        v = htonl(v);
        memcpy(b + 1, &v, 4);
        transfer(b, 5, true);
    }
    void read(Bytes &data) {
        check();
        data.resize(block);
        if (s.tcp)
            transfer(data.data(), block);
        else {
            int got = 0;
            if (rtlsdr_read_sync(dev, data.data(), block, &got) || got != block)
                throw L"USB 수신이 중단됐습니다. 장치를 다시 연결해 주세요.";
        }
    }
    void tune(int hz, int rate) {
        check();
        if (s.tcp) {
            if (sock == INVALID_SOCKET) {
                sockaddr_in addr{};
                addr.sin_family = AF_INET;
                addr.sin_port = htons(s.port);
                if (InetPtonW(AF_INET, s.host.c_str(), &addr.sin_addr) != 1)
                    throw L"서버 IPv4 주소를 확인해 주세요";
                sock = socket(AF_INET, SOCK_STREAM, 0);
                u_long nonblock = 1;
                if (sock == INVALID_SOCKET || ioctlsocket(sock, FIONBIO, &nonblock))
                    throw L"소켓 생성 오류";
                if (connect(sock, (sockaddr *)&addr, sizeof addr) && WSAGetLastError() != WSAEWOULDBLOCK)
                    throw L"RTL-TCP 연결 실패";
                waitSocket(true, GetTickCount64() + 3000);
                uint8_t h[12];
                transfer(h, 12);
                if (memcmp(h, "RTL0", 4))
                    throw L"RTL-TCP 서버를 확인해 주세요";
            }
            command(2, rate);
            command(1, hz);
            command(3, s.gain >= 0);
            if (s.gain >= 0)
                command(4, s.gain);
            command(8, 0);
        } else {
            if (!dev) {
                if (rtlsdr_get_device_count() <= unsigned(s.index))
                    throw L"RTL-SDR 연결과 WinUSB 드라이버를 확인해 주세요";
                if (rtlsdr_open(&dev, s.index))
                    throw L"장치를 열 수 없습니다. 사용 중인 앱을 닫아 주세요.";
                if (rtlsdr_set_sample_rate(dev, rate))
                    throw L"샘플링 속도를 설정할 수 없습니다";
                rtlsdr_set_agc_mode(dev, 0);
                rtlsdr_set_tuner_gain_mode(dev, s.gain >= 0);
                if (s.gain >= 0) {
                    int n = rtlsdr_get_tuner_gains(dev, nullptr);
                    vector<int> gains(max(1, n));
                    int gain = s.gain;
                    if (n > 0 && rtlsdr_get_tuner_gains(dev, gains.data()) == n)
                        gain = *min_element(gains.begin(), gains.end(), [&](int a, int b) {
                            return abs(a - s.gain) < abs(b - s.gain);
                        });
                    rtlsdr_set_tuner_gain(dev, gain);
                }
            }
            if (rtlsdr_set_center_freq(dev, hz)) {
                Sleep(30);
                check();
                if (rtlsdr_set_center_freq(dev, hz))
                    throw TuningError{};
            }
            rtlsdr_reset_buffer(dev);
        }
        Bytes discard;
        for (int j = 0; j < (s.tcp ? rate / 32768 : 7); j++)
            read(discard);
    }
};
// A separate producer keeps USB transfers running during FEC, decoding and audio output.
struct Pipeline {
    Source &source;
    thread producer;
    mutex lock;
    condition_variable ready;
    deque<Bytes> q;
    exception_ptr error;
    atomic<bool> done{false};
    Pipeline(Source &src) : source(src) {
        producer = thread([this] {
            try {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
                while (!done) {
                    Bytes b;
                    source.read(b);
                    lock_guard g(lock);
                    if (q.size() >= 192)
                        throw L"수신 버퍼 초과로 정지했습니다. 다시 재생해 주세요.";
                    q.push_back(std::move(b));
                    ready.notify_one();
                }
            } catch (...) {
                lock_guard g(lock);
                error = current_exception();
                ready.notify_one();
            }
        });
    }
    ~Pipeline() {
        done = true;
        producer.join();
    }
    Bytes next() {
        unique_lock g(lock);
        ready.wait(g, [this] { return error || !q.empty(); });
        source.check();
        if (error)
            rethrow_exception(error);
        auto b = std::move(q.front());
        q.pop_front();
        return b;
    }
};
