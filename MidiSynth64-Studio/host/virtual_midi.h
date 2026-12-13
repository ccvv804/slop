#pragma once
#include "midi_engine.h"
#include <array>
#include <atomic>
#include <memory>
#include <thread>
#include <windows.h>
#include <mmsystem.h>

namespace Aica {
class VirtualMidiServer {
  public:
    VirtualMidiServer(MidiEngine *engine);
    ~VirtualMidiServer();

    bool Start(bool open_devices = false);
    bool Select(int id, int group = 0);
    bool VirtualPortOpen(int group = 0) const { return m_teVmPort[group] != nullptr; }
    bool PipeReady(int group = 0) const { return ready[group]; }
    void Stop();

  private:
    MidiEngine *m_engine = nullptr;
    std::atomic<bool> m_running{false};
    std::thread m_pipe_thread[2];
    HANDLE m_stop_event = NULL;

    HMODULE m_hTeVmDll = NULL;
    void *m_teVmPort[2]{};
    struct InputPort {
        HMIDIIN handle = nullptr;
        MidiEngine *engine = nullptr;
        std::atomic<bool> closing{false};
        std::array<MIDIHDR, 4> headers{};
        char bytes[4][4096]{};
        int source = WinInput;
        int prepared = 0;
    };
    std::unique_ptr<InputPort> m_midi_ins[2];
    static void CALLBACK WinMidiInProc(HMIDIIN, UINT, DWORD_PTR, DWORD_PTR, DWORD_PTR);

    void PipeServerLoop(int group);
    void InitTeVirtualMidi();
    std::atomic<bool> ready[2]{};
    void CloseWindowsMidiIn(int group = -1);
};
} // namespace Aica
