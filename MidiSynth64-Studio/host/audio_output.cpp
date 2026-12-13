#include "audio_output.h"
#include <cstring>

namespace Aica {
AudioOutput::AudioOutput(MidiPlayer *engine) : m_player(engine) {
    std::memset(m_headers, 0, sizeof(m_headers));
    std::memset(m_buffers, 0, sizeof(m_buffers));
}

AudioOutput::~AudioOutput() { Stop(); }

bool AudioOutput::Start(int sample_rate) {
    if (m_running)
        return true;
    Stop();
    if (sample_rate != 44100) {
        m_last_error = MMSYSERR_INVALPARAM;
        return false;
    }
    m_last_error = MMSYSERR_NOERROR;
    m_underruns = 0;

    WAVEFORMATEX wfx = {0};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 2;
    wfx.nSamplesPerSec = sample_rate;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = wfx.nChannels * (wfx.wBitsPerSample / 8);
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

    m_hWaveEvent = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!m_hWaveEvent) {
        m_last_error = MMSYSERR_NOMEM;
        return false;
    }

    MMRESULT res = waveOutOpen(&m_hWaveOut, WAVE_MAPPER, &wfx, (DWORD_PTR)m_hWaveEvent, 0, CALLBACK_EVENT);
    if (res != MMSYSERR_NOERROR) {
        m_last_error = res;
        CloseHandle(m_hWaveEvent);
        m_hWaveEvent = NULL;
        return false;
    }

    for (int i = 0; i < NUM_BUFFERS; ++i) {
        m_headers[i].lpData = (LPSTR)m_buffers[i];
        m_headers[i].dwBufferLength = BUFFER_SAMPLES * 2 * sizeof(int16_t);
        m_headers[i].dwFlags = 0;
        res = waveOutPrepareHeader(m_hWaveOut, &m_headers[i], sizeof(WAVEHDR));
        if (res != MMSYSERR_NOERROR) {
            m_last_error = res;
            Stop();
            return false;
        }
        ++m_prepared;
    }

    m_running = true;
    m_thread = std::thread(&AudioOutput::AudioThreadFunc, this);
    return true;
}

void AudioOutput::Stop() {
    m_running = false;

    if (m_hWaveEvent)
        SetEvent(m_hWaveEvent);

    if (m_thread.joinable())
        m_thread.join();

    if (m_hWaveOut) {
        waveOutReset(m_hWaveOut);
        for (int i = 0; i < m_prepared; ++i) {
            waveOutUnprepareHeader(m_hWaveOut, &m_headers[i], sizeof(WAVEHDR));
        }
        waveOutClose(m_hWaveOut);
        m_hWaveOut = NULL;
        m_prepared = 0;
    }

    if (m_hWaveEvent) {
        CloseHandle(m_hWaveEvent);
        m_hWaveEvent = NULL;
    }
}

void AudioOutput::AudioThreadFunc() {
    int cur_buf = 0;

    MMRESULT pause = waveOutPause(m_hWaveOut);
    if (pause != MMSYSERR_NOERROR) {
        m_last_error = pause;
        m_running = false;
        return;
    }
    // Prefill all buffers before starting the device clock
    for (int i = 0; i < NUM_BUFFERS; ++i) {
        if (m_player)
            m_player->Render(m_buffers[i], BUFFER_SAMPLES);
        MMRESULT result = waveOutWrite(m_hWaveOut, &m_headers[i], sizeof(WAVEHDR));
        if (result != MMSYSERR_NOERROR) {
            m_last_error = result;
            m_running = false;
            return;
        }
    }

    MMRESULT restart = waveOutRestart(m_hWaveOut);
    if (restart != MMSYSERR_NOERROR) {
        m_last_error = restart;
        m_running = false;
        return;
    }
    while (m_running) {
        bool processed = false;
        bool starved = true;
        for (auto &h : m_headers)
            if (!(h.dwFlags & WHDR_DONE))
                starved = false;
        if (starved)
            ++m_underruns;
        while (m_running && (m_headers[cur_buf].dwFlags & WHDR_DONE)) {
            if (m_player)
                m_player->Render(m_buffers[cur_buf], BUFFER_SAMPLES);
            MMRESULT result = waveOutWrite(m_hWaveOut, &m_headers[cur_buf], sizeof(WAVEHDR));
            if (result != MMSYSERR_NOERROR) {
                m_last_error = result;
                m_running = false;
                return;
            }
            cur_buf = (cur_buf + 1) % NUM_BUFFERS;
            processed = true;
        }

        if (!processed && m_running) {
            WaitForSingleObject(m_hWaveEvent, 5);
        }
    }
}
} // namespace Aica
