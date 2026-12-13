#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmsystem.h>
#include <objidl.h>
#include <gdiplus.h>
#include <commdlg.h>
#include <rtl-sdr.h>
#include <codec_api.h>
#include <cstdio>
#include <memory>
#include <deque>
#include <algorithm>
#include <complex>
#include <array>
#include <map>
#include <cstdint>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <vector>
#include <string>
#include <functional>
#include <span>
#include <numeric>
#include <stdexcept>
#include <exception>
using namespace std;
using C = complex<float>;
using Bytes = vector<uint8_t>;
using View = span<const uint8_t>;
using Soft = vector<float>;
using IQ = vector<C>;
extern "C" {
int dmb_viterbi(const float *, size_t, uint8_t *, double *) noexcept;
int bs_init(const uint8_t *);
const int16_t *bs_run(const uint8_t *, int);
void bs_end();
}
constexpr double tau = 6.283185307179586476;
int freq(int block) {
    return 175280000 + 6000000 * (block / 3) + 1728000 * (block % 3);
}
wstring blockName(int i) {
    return to_wstring(7 + i / 3) + wchar_t('A' + i % 3);
}
template <class... T> wstring fmt(const wchar_t *s, T... a) {
    wchar_t buf[512] = {};
    swprintf(buf, 512, s, a...);
    return buf;
}
wstring wide(const char *s, int n, int cp = CP_UTF8) {
    wchar_t b[256] = {};
    int r = MultiByteToWideChar(cp, 0, s, n, b, 255);
    while (r && (b[r - 1] <= 32 || b[r - 1] == 0xffff))
        --r;
    return wstring(b, r);
}
int be(const uint8_t *p) {
    return p[0] * 256 + p[1];
}
