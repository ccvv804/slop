#include "virtual_midi.h"
#include <stdio.h>

typedef void *(WINAPI *LPVM_CREATE_PORT)(LPCWSTR portName, void *callback, DWORD_PTR dwCallbackInstance,
                                         DWORD maxSysexLength, DWORD flags);
typedef void(WINAPI *LPVM_CLOSE_PORT)(void *port);

namespace Aica {

static void CALLBACK TeVmCallback(void *, LPBYTE midiDataBytes, DWORD length, DWORD_PTR dwCallbackInstance) {
    if (dwCallbackInstance) {
        MidiEngine *eng = (MidiEngine *)dwCallbackInstance;
        eng->ProcessMidiPacket(midiDataBytes, length);
    }
}

static void CALLBACK TeVmCallbackB(void *, LPBYTE data, DWORD len, DWORD_PTR context) {
    if (context)
        reinterpret_cast<MidiEngine *>(context)->ProcessMidiPacket(data, len, VirtualB);
}
VirtualMidiServer::VirtualMidiServer(MidiEngine *engine) : m_engine(engine) {}

VirtualMidiServer::~VirtualMidiServer() { Stop(); }

bool VirtualMidiServer::Start(bool open_devices) {
    if (m_running)
        return true;
    m_stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!m_stop_event)
        return false;
    m_running = true;

    if (open_devices) {
        InitTeVirtualMidi();
    }

    for (int i = 0; i < 2; i++)
        m_pipe_thread[i] = std::thread(&VirtualMidiServer::PipeServerLoop, this, i);
    return true;
}

void VirtualMidiServer::Stop() {
    if (!m_running) {
        CloseWindowsMidiIn();
        return;
    }
    m_running = false;
    for (auto &r : ready)
        r = false;

    CloseWindowsMidiIn();

    if (m_stop_event)
        SetEvent(m_stop_event);
    for (auto &thread : m_pipe_thread)
        if (thread.joinable())
            thread.join();
    if (m_stop_event) {
        CloseHandle(m_stop_event);
        m_stop_event = NULL;
    }

    for (auto &port : m_teVmPort)
        if (port && m_hTeVmDll) {
            auto closeFn = (LPVM_CLOSE_PORT)GetProcAddress(m_hTeVmDll, "virtualMIDIClosePort");
            if (closeFn)
                closeFn(port);
            port = nullptr;
        }

    if (m_hTeVmDll) {
        FreeLibrary(m_hTeVmDll);
        m_hTeVmDll = NULL;
    }
}

void VirtualMidiServer::InitTeVirtualMidi() {
    // Try to load teVirtualMIDI64.dll or teVirtualMIDI32.dll
    m_hTeVmDll = LoadLibraryExW(L"teVirtualMIDI64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m_hTeVmDll)
        m_hTeVmDll = LoadLibraryExW(L"teVirtualMIDI.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

    if (m_hTeVmDll) {
        auto createFn = (LPVM_CREATE_PORT)GetProcAddress(m_hTeVmDll, "virtualMIDICreatePortEx2");
        if (createFn) {
            m_teVmPort[1] =
                createFn(L"MidiSynth64 Studio B", (void *)TeVmCallbackB, (DWORD_PTR)m_engine, 65535, 1);
            m_teVmPort[0] =
                createFn(L"MidiSynth64 Studio", (void *)TeVmCallback, (DWORD_PTR)m_engine, 65535, 1);
        }
    }
}

void VirtualMidiServer::PipeServerLoop(int group) {
    int source = group ? PipeB : Pipe;
    HANDLE event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!event)
        return;
    while (m_running) {
        HANDLE pipe = CreateNamedPipeA(
            group ? "\\\\.\\pipe\\MIDISYNTH64_STUDIO_MIDI_B" : "\\\\.\\pipe\\MIDISYNTH64_STUDIO_MIDI",
            PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 4096, 4096, 0,
            NULL);
        if (pipe == INVALID_HANDLE_VALUE)
            break;
        ready[group] = true;
        auto complete = [&](OVERLAPPED &ov, BOOL ok, DWORD &bytes) {
            if (ok)
                return true;
            DWORD error = GetLastError();
            if (error == ERROR_PIPE_CONNECTED) {
                bytes = 0;
                return true;
            }
            if (error != ERROR_IO_PENDING)
                return false;
            HANDLE waits[] = {m_stop_event, event};
            if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) {
                CancelIoEx(pipe, &ov);
                GetOverlappedResult(pipe, &ov, &bytes, TRUE);
                return false;
            }
            return bool(GetOverlappedResult(pipe, &ov, &bytes, FALSE));
        };
        OVERLAPPED ov{};
        ov.hEvent = event;
        ResetEvent(event);
        DWORD count = 0;
        bool connected = complete(ov, ConnectNamedPipe(pipe, &ov), count);
        while (connected && m_running) {
            uint8_t bytes[4096];
            ov = {};
            ov.hEvent = event;
            ResetEvent(event);
            count = 0;
            if (!complete(ov, ReadFile(pipe, bytes, sizeof(bytes), &count, &ov), count) || !count)
                break;
            if (m_engine)
                m_engine->ProcessMidiPacket(bytes, count, source);
        }
        m_engine->ReleaseSource(source, true);
        m_engine->ResetStream(source);
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }
    ready[group] = false;
    CloseHandle(event);
}
void CALLBACK VirtualMidiServer::WinMidiInProc(HMIDIIN input, UINT msg, DWORD_PTR instance, DWORD_PTR p1,
                                               DWORD_PTR) {
    auto *port = reinterpret_cast<InputPort *>(instance);
    if (!port || port->closing)
        return;
    if (msg == MIM_DATA || msg == MIM_MOREDATA) {
        uint8_t b[] = {uint8_t(p1), uint8_t(p1 >> 8), uint8_t(p1 >> 16)};
        int length;
        if (b[0] < 0xf0)
            length = ((b[0] & 0xf0) == 0xc0 || (b[0] & 0xf0) == 0xd0) ? 2 : 3;
        else
            length = b[0] == 0xf2 ? 3 : (b[0] == 0xf1 || b[0] == 0xf3) ? 2 : 1;
        port->engine->ProcessMidiPacket(b, length, port->source);
    } else if (msg == MIM_LONGDATA || msg == MIM_LONGERROR) {
        auto *header = reinterpret_cast<MIDIHDR *>(p1);
        if (msg == MIM_LONGDATA && header->dwBytesRecorded)
            port->engine->ProcessMidiPacket(reinterpret_cast<uint8_t *>(header->lpData),
                                            header->dwBytesRecorded, port->source);
        if (!port->closing)
            midiInAddBuffer(input, header, sizeof(MIDIHDR));
    }
}
bool VirtualMidiServer::Select(int id, int group) {
    if (unsigned(group) > 1)
        return false;
    CloseWindowsMidiIn(group);
    int source = group ? WinB : WinInput;
    m_engine->ReleaseSource(source, true);
    m_engine->ResetStream(source);
    if (id < 0)
        return true;
    UINT i = UINT(id);
    {
        auto port = std::make_unique<InputPort>();
        port->engine = m_engine;
        port->source = source;
        MMRESULT result = midiInOpen(&port->handle, i, reinterpret_cast<DWORD_PTR>(&WinMidiInProc),
                                     reinterpret_cast<DWORD_PTR>(port.get()), CALLBACK_FUNCTION);
        if (result != MMSYSERR_NOERROR)
            return false;
        for (unsigned j = 0; j < port->headers.size(); ++j) {
            auto &h = port->headers[j];
            h.lpData = port->bytes[j];
            h.dwBufferLength = sizeof(port->bytes[j]);
            if (midiInPrepareHeader(port->handle, &h, sizeof(h)) != MMSYSERR_NOERROR)
                break;
            ++port->prepared;
            if (midiInAddBuffer(port->handle, &h, sizeof(h)) != MMSYSERR_NOERROR)
                break;
        }
        if (midiInStart(port->handle) != MMSYSERR_NOERROR)
            port->closing = true;
        m_midi_ins[group] = std::move(port);
        if (m_midi_ins[group]->closing) {
            CloseWindowsMidiIn(group);
            return false;
        }
        return true;
    }
}
void VirtualMidiServer::CloseWindowsMidiIn(int group) {
    for (int i = 0; i < 2; i++) {
        auto &port = m_midi_ins[i];
        if (!port || (group >= 0 && group != i))
            continue;
        port->closing = true;
        midiInStop(port->handle);
        midiInReset(port->handle);
        for (int j = 0; j < port->prepared; ++j)
            midiInUnprepareHeader(port->handle, &port->headers[j], sizeof(MIDIHDR));
        midiInClose(port->handle);
        port.reset();
    }
}
} // namespace Aica
