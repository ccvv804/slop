// Included in App. Poll WinMM on the UI timer, never from a MIDI callback.
struct ReplyPort {
    HMIDIOUT handle = nullptr;
    MIDIHDR header{};
    Packet data;
    ULONGLONG due = 0;
    int selected = -1;
    void Close() {
        if (!handle)
            return;
        midiOutReset(handle);
        if (!data.empty())
            midiOutUnprepareHeader(handle, &header, sizeof header);
        midiOutClose(handle);
        handle = nullptr;
        data.clear();
        selected = -1;
    }
    ~ReplyPort() { Close(); }
    bool Open(int id) {
        Close();
        if (id < 0)
            return true;
        if (midiOutOpen(&handle, UINT(id), 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            handle = nullptr;
            return false;
        }
        selected = id;
        return true;
    }
    bool Pump(MidiEngine &engine) {
        if (!handle)
            return true;
        if (!data.empty()) {
            auto result = midiOutUnprepareHeader(handle, &header, sizeof header);
            if (result == MIDIERR_STILLPLAYING)
                return true;
            if (result)
                return false;
            data.clear();
        }
        auto now = GetTickCount64();
        if (now < due)
            return true;
        data = engine.NextReply();
        if (data.empty())
            return true;
        header = {};
        header.lpData = reinterpret_cast<char *>(data.data());
        header.dwBufferLength = DWORD(data.size());
        header.dwBytesRecorded = header.dwBufferLength;
        if (midiOutPrepareHeader(handle, &header, sizeof header)) {
            data.clear();
            return false;
        }
        due = now + 40;
        return midiOutLongMsg(handle, &header, sizeof header) == MMSYSERR_NOERROR;
    }
} response;
static constexpr int proBase = 800;
void Slots(int command) {
    BlankKeys();
    picker.items.clear();
    picker.caption.clear();
    if (command == 820 || command == 821) {
        picker.caption = command == 820 ? L"장치 ID" : L"패치 수신 채널";
        auto o = s.engine.Options();
        if (command == 821)
            picker.items.push_back(L"사용 안 함   ·   파트별 악기 변경");
        for (int n = 0; n < 32; n++)
            picker.items.push_back(command == 820 ? std::to_wstring(n + 1) + (n == 16 ? L"   ·   기본" : L"")
                                                  : partName(n));
        picker.Show(command, command == 820 ? o.device : o.patchChannel + 1);
    } else {
        int k = (command - proBase) % 10;
        const wchar_t *names[] = {L"사용자 악기", L"사용자 드럼", L"사용자 이펙트", L"사용자 패치",
                                  L"프리셋 패치"};
        int count[] = {256, 2, 64, 16, 128};
        bool save = command >= 810;
        picker.caption = Text(names[k]) + (save ? L" 저장" : L" 불러오기") +
                         (k < 3 ? L"    /    " + partName(s.channel) : L"    /    A01 + A02");
        for (int i = 0; i < count[k]; i++) {
            auto name = s.engine.Label(Store(k), i);
            Text display(name.begin(), name.end());
            if (display.find_first_not_of(L" ") == Text::npos)
                display = L"기본값";
            Text prefix = k == 0 ? L"Bank " + std::to_wstring(64 + i / 128) + L"    /    " : L"";
            picker.items.push_back(prefix +
                                   std::to_wstring(k == 0   ? i % 128 + 1
                                                   : k == 1 ? i + 65
                                                            : i + 1) +
                                   L"     " + display);
        }
        picker.Show(command, 0);
    }
    redraw();
}
void SelectPro(int command, int i) {
    if (command >= 820) {
        auto o = s.engine.Options();
        if (command == 820)
            o.device = i;
        else
            o.patchChannel = i - 1;
        s.engine.Configure(o);
        Tell(picker.caption + L"   ·   " + picker.items[i]);
        return;
    }
    bool save = command >= 810;
    auto kind = Store((command - proBase) % 10);
    if (save && MessageBoxW(w, (picker.items[i] + L"\n이 슬롯에 현재 설정을 저장할까요?").c_str(),
                            picker.caption.c_str(), MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
        return;
    if (s.engine.Slot(kind, i, s.channel, save)) {
        if (!save) {
            if (kind == Store::Kit || kind == Store::Instrument)
                s.Pin(-1);
            if (kind == Store::Factory || kind == Store::Patch)
                for (int a = 0; a < 2; a++) {
                    s.engine.Pin(a, -1, -1);
                    s.pins[a] = -1;
                }
            view.Tick();
        }
        Tell(save ? L"슬롯 저장 완료   ·   종료 전 .syx로 저장하세요"
                  : picker.caption + L"   ·   " + picker.items[i]);
    } else
        error(w, kind == Store::Kit          ? L"드럼 파트를 먼저 선택하세요."
                 : kind == Store::Instrument ? L"일반 악기 파트를 먼저 선택하세요."
                                             : L"저장된 설정이 없는 슬롯입니다.");
}
void SyxFile(int command) {
    bool save = command != 831;
    wchar_t path[32768] = L"SC88Pro.syx";
    if (!save)
        path[0] = 0;
    OPENFILENAMEW of{};
    of.lStructSize = sizeof of;
    of.hwndOwner = w;
    of.lpstrFile = path;
    of.nMaxFile = 32768;
    of.lpstrFilter = L"Roland SysEx (*.syx)\0*.syx\0";
    of.lpstrDefExt = L"syx";
    of.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (save) {
        auto bytes = s.engine.Dump(command == 832);
        if (bytes.empty()) {
            Tell(L"저장한 사용자 슬롯이 없습니다");
            return;
        }
        if (!GetSaveFileNameW(&of))
            return;
        std::ofstream f(Path(path), std::ios::binary);
        f.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        f.close();
        if (!f) {
            error(w, L"설정 파일을 저장하지 못했습니다.");
            return;
        }
        Tell(L"설정 저장 완료   ·   " + std::to_wstring(bytes.size()) + L" bytes");
    } else {
        if (!GetOpenFileNameW(&of))
            return;
        std::ifstream f(Path(path), std::ios::binary | std::ios::ate);
        auto n = f.tellg();
        if (n <= 0 || n > 4194304) {
            error(w, L"파일을 열 수 없거나 4MB를 넘습니다.");
            return;
        }
        Packet data(static_cast<size_t>(n));
        f.seekg(0);
        f.read(reinterpret_cast<char *>(data.data()), data.size());
        if (!f || !s.engine.Import(data)) {
            error(w, L"설정을 적용하지 않았습니다. 장치 ID, 주소, 길이와 체크섬을 확인하세요.");
            return;
        }
        view.Tick();
        Tell(L"SysEx 설정 적용 완료");
    }
}
void ProMenu() {
    BlankKeys();
    auto o = s.engine.Options();
    HMENU root = CreatePopupMenu();
    auto add = [](HMENU m, int id, Text name, bool on = false) {
        AppendMenuW(m, MF_STRING | (on ? MF_CHECKED : 0), id, name.c_str());
    };
    auto sub = [&](Text name) {
        HMENU m = CreatePopupMenu();
        AppendMenuW(root, MF_POPUP, UINT_PTR(m), name.c_str());
        return m;
    };
    auto sep = [&] { AppendMenuW(root, MF_SEPARATOR, 0, nullptr); };
    add(root, 804, L"프리셋 패치 128개…");
    auto recall = sub(L"사용자 슬롯 불러오기"), save = sub(L"사용자 슬롯에 저장");
    const wchar_t *names[] = {L"악기   ·   256", L"드럼 세트   ·   2", L"인서션 이펙트   ·   64",
                              L"패치   ·   16"};
    for (int k = 0; k < 4; k++) {
        add(recall, 800 + k, names[k]);
        add(save, 810 + k, names[k]);
    }
    sep();
    add(root, 831, L"SysEx 불러오기…");
    add(root, 830, L"현재 설정과 사용자 슬롯 저장…");
    add(root, 832, L"사용자 슬롯만 저장…");
    sep();
    add(root, 820, L"장치 ID   ·   " + std::to_wstring(o.device + 1) + L"…");
    add(root, 821,
        L"패치 수신 채널   ·   " + (o.patchChannel < 0 ? Text(L"끔") : partName(o.patchChannel)) + L"…");
    auto routing = sub(L"MIDI 입력 라우팅");
    const wchar_t *routes[] = {L"표준   ·   A / B", L"교차   ·   B / A", L"A로 병합", L"B로 병합",
                               L"A만 사용"};
    for (int i = 0; i < 5; i++)
        add(routing, 840 + i, routes[i], o.mode == i);
    auto switches = sub(L"수신 및 초기화");
    bool *flags[] = {&o.sysex, &o.gs, &o.gm, &o.system, &o.lockEq, &o.lockMute};
    const wchar_t *labels[] = {L"SysEx 수신",           L"GS Reset 수신",     L"GM On 수신",
                               L"System Mode Set 수신", L"초기화 시 EQ 유지", L"초기화 시 파트 음소거 유지"};
    for (int i = 0; i < 6; i++)
        add(switches, 850 + i, labels[i], *flags[i]);
    auto out = sub(L"WinMM MIDI 응답 출력");
    add(out, 900, L"끔", response.selected < 0);
    for (UINT i = 0; i < midiOutGetNumDevs(); i++) {
        MIDIOUTCAPSW cap{};
        if (!midiOutGetDevCapsW(i, &cap, sizeof cap))
            add(out, 901 + i, cap.szPname, response.selected == int(i));
    }
    POINT pos{};
    GetCursorPos(&pos);
    int id = TrackPopupMenu(root, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN, pos.x, pos.y, 0, w, nullptr);
    DestroyMenu(root);
    if (!id)
        return;
    if (id < 830) {
        Slots(id);
        return;
    }
    if (id <= 832) {
        SyxFile(id);
        return;
    }
    if (id >= 900) {
        s.engine.Output(false);
        if (!response.Open(id - 901))
            error(w, L"MIDI 응답 장치를 열지 못했습니다.");
        s.engine.Output(response.selected >= 0);
        return;
    }
    if (id >= 850 && id <= 855)
        *flags[id - 850] = !*flags[id - 850];
    if (id >= 840 && id <= 844) {
        s.player.Stop();
        o.mode = id - 840;
    }
    s.engine.Configure(o);
    Tell(L"SC-88Pro 설정 변경 완료");
}
