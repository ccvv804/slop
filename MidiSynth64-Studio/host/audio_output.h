#pragma once
#include "midi_player.h"
#include <atomic>
#include <thread>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>

namespace Aica {
class AudioOutput {
  public:
    AudioOutput(MidiPlayer *engine);
    ~AudioOutput();

    bool Start(int sample_rate = 44100);
    void Stop();
    uint64_t GetUnderruns() const { return m_underruns.load(); }
    MMRESULT GetLastError() const { return m_last_error.load(); }
    uint64_t GetPlayedFrames() const {
        MMTIME time{};
        time.wType = TIME_SAMPLES;
        return m_hWaveOut && waveOutGetPosition(m_hWaveOut, &time, sizeof(time)) == MMSYSERR_NOERROR &&
                       time.wType == TIME_SAMPLES
                   ? time.u.sample
                   : 0;
    }

  private:
    MidiPlayer *m_player = nullptr;
    HWAVEOUT m_hWaveOut = NULL;
    HANDLE m_hWaveEvent = NULL;
    std::atomic<bool> m_running{false};
    std::thread m_thread;

    static constexpr int NUM_BUFFERS = 4;
#ifndef MS_BUFFER_SAMPLES
#define MS_BUFFER_SAMPLES 512 // four buffers = 46.44 ms queued; driver adds latency
#endif
    static constexpr int BUFFER_SAMPLES = MS_BUFFER_SAMPLES;
    std::atomic<uint64_t> m_underruns{0};
    std::atomic<MMRESULT> m_last_error{MMSYSERR_NOERROR};
    int m_prepared = 0;

    WAVEHDR m_headers[NUM_BUFFERS];
    int16_t m_buffers[NUM_BUFFERS][BUFFER_SAMPLES * 2]; // Stereo

    void AudioThreadFunc();
};
} // namespace Aica
