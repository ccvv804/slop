#pragma once
#include <fstream>
#include "picker.h"
#include <commdlg.h>
#include <shellapi.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <future>
namespace UI {
inline void error(HWND window, Text msg) {
    MessageBoxW(window, msg.c_str(), L"MidiSynth64 Studio", MB_OK | MB_ICONWARNING);
}
inline Path choose(HWND w, int type, Text name = {}) {
    std::vector<wchar_t> buf(32768);
    if (type == Save)
        wcsncpy_s(buf.data(), buf.size(), name.c_str(), _TRUNCATE);
    OPENFILENAMEW dlg{};
    dlg.lStructSize = sizeof(dlg);
    dlg.hwndOwner = w;
    dlg.lpstrFile = buf.data();
    dlg.nMaxFile = DWORD(buf.size());
    dlg.lpstrFilter = type == Save   ? L"WAV (*.wav)\0*.wav\0"
                      : type == Song ? L"MIDI (*.mid;*.midi;*.kar)\0*.mid;*.midi;*.kar\0"
                                     : L"SoundFont 2 (*.sf2)\0*.sf2\0";
    dlg.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (type == Save) {
        dlg.lpstrDefExt = L"wav";
        if (GetSaveFileNameW(&dlg))
            return buf.data();
    } else {
        dlg.Flags |= OFN_FILEMUSTEXIST;
        if (GetOpenFileNameW(&dlg))
            return buf.data();
    }
    return {};
}
inline Sf2Bank readFont(const Path &file, const Path &supplement = {}) {
    Sf2Bank bank;
    bank.LoadFile(file.c_str());
    if (!supplement.empty()) {
        Sf2Bank extra;
        extra.LoadFile(supplement.c_str());
        bank.Supplement(std::move(extra));
    }
    return bank;
}
struct App {
    HWND w{};
    Session s;
    View view{s};
    Picker picker;
    int drag = 0, mouseKey = -1, mouseChannel = -1;
    int held[13]{};
    Path pendingFont, pendingSong, pendingSupplement;
    std::future<Sf2Bank> task;
    std::unique_ptr<Exporter> output;
    ULONGLONG clearAt = 0;
    int width = Width, height = Height;
    std::unique_ptr<Bitmap> frame;
    void Tell(Text str) {
        view.notice = std::move(str);
        clearAt = GetTickCount64() + 3200;
        redraw();
    }
    void redraw() {
        if (w)
            InvalidateRect(w, nullptr, FALSE);
    }
    void BlankKeys() {
        MouseOff();
        for (int i = 0; i < 13; ++i)
            if (held[i]) {
                s.engine.Preview(held[i] - 1, i + 60, 0);
                held[i] = 0;
            }
    }
    void MouseOff() {
        if (mouseKey >= 0)
            s.engine.Preview(mouseChannel, mouseKey, 0);
        mouseKey = -1;
    }
    void PlayKey(int k) {
        if (k == mouseKey)
            return;
        MouseOff();
        if (k < 0)
            return;
        if (s.player.IsPaused()) {
            Tell(L"건반을 연주하려면 정지하거나 재생을 계속하세요");
            return;
        }
        mouseKey = k;
        mouseChannel = s.channel;
        s.engine.Preview(s.channel, k, 101);
    }
    void LoadSong(const Path &path, bool play) {
        if (path.empty())
            return;
        if (!s.player.LoadFile(path)) {
            error(w, L"MIDI 파일을 열 수 없습니다.\n" + path.wstring());
            return;
        }
        if (!s.player.Notes(s.channel >> 4))
            for (int group = 0; group < 4; group++)
                if (s.player.Notes(group)) {
                    s.channel = (s.channel & 15) + 16 * group;
                    break;
                }
        if (!s.HasFont())
            Tell(L"MIDI를 열었습니다. 이제 악기 소리가 담긴 SF2 파일을 선택하세요.");
        else if (play && view.online)
            s.player.Play();
        else if (!view.online)
            Tell(L"오디오 출력이 없습니다. 아래에서 재연결하세요.");
        else
            Tell(L"MIDI 파일을 열었습니다");
        redraw();
    }
    void TogglePair() {
        if (task.valid())
            return;
        if (!s.HasFont()) {
            Tell(L"먼저 기본 사운드폰트를 선택하세요.");
            return;
        }
        if (s.engine.HasSupplement()) {
            LoadBank(s.fontPath);
            return;
        }
        auto file = choose(w, FontFile);
        if (file.empty())
            return;
        std::error_code ec;
        if (fs::equivalent(file, s.fontPath, ec)) {
            Tell(L"기본 음원과 다른 SF2 파일을 선택하세요.");
            return;
        }
        LoadBank(s.fontPath, {}, file);
    }
    void LoadBank(Path file, Path song = {}, Path supplement = {}) {
        if (task.valid()) {
            Tell(L"사운드폰트를 불러오는 중입니다.");
            return;
        }
        if (file.empty())
            return;
        if (file == s.fontPath && supplement == s.supplementPath) {
            LoadSong(song, true);
            return;
        }
        pendingFont = file;
        pendingSong = song;
        pendingSupplement = supplement;
        task = std::async(std::launch::async, readFont, file, supplement);
        view.busy = true;
        redraw();
    }
    void OpenFiles(const std::vector<Path> &paths) {
        Path font, song;
        for (const auto &path : paths) {
            auto ext = lower(path.extension().wstring());
            if (ext == L".sf2" && font.empty())
                font = path;
            if ((ext == L".mid" || ext == L".midi" || ext == L".kar") && song.empty())
                song = path;
        }
        if (!font.empty())
            LoadBank(font, song);
        else if (!song.empty()) {
            if (task.valid())
                pendingSong = song;
            else
                LoadSong(song, true);
        } else if (!paths.empty())
            error(w, L"MID, MIDI, KAR 또는 SF2 파일을 선택하세요.");
    }
    void SaveFile() {
        if (output) {
            output->player.cancel = true;
            return;
        }
        if (!s.HasFont() || !s.HasSong()) {
            Tell(L"WAV로 저장하려면 SF2와 MIDI 파일을 모두 열어 주세요.");
            return;
        }
        auto path = choose(w, Save, Path(s.player.GetCurrentTitle()).stem().wstring() + L".wav");
        if (path.empty())
            return;
        std::error_code ec;
        if (fs::exists(path, ec)) {
            error(w, L"기존 파일은 덮어쓰지 않습니다. 다른 이름을 선택하세요.");
            return;
        }
        auto job = std::make_unique<Exporter>();
        job->Start(s, path);
        output = std::move(job);
        view.exporting = true;
    }
    void Tick() {
        if (!response.Pump(s.engine)) {
            response.Close();
            s.engine.Output(false);
            Tell(L"MIDI 응답 전송 오류   ·   포트를 닫았습니다");
        }
        auto lastMessage = view.notice;
        bool redrawMeters = s.meter.count || view.lr[0] > 0 || view.lr[1] > 0 ||
                            std::any_of(view.bars.begin(), view.bars.end(), [](float x) { return x > 0; });
        if (task.valid() && task.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                auto bank = task.get();
                BlankKeys();
                bool resume = !s.HasFont() && s.HasSong();
                s.SetBank(std::move(bank), pendingFont, pendingSupplement);
                view.Refresh();
                view.busy = false;
                picker.kind = 0;
                view.focus = view.hover = 0;
                if (!pendingSong.empty())
                    LoadSong(pendingSong, true);
                else if (resume && view.online) {
                    s.player.Play();
                    view.notice.clear();
                } else if (!view.online)
                    Tell(L"오디오 출력을 다시 연결하거나 WAV로 저장할 수 있습니다.");
                else
                    Tell(s.HasSong() ? L"음원 변경 완료   ·   Space로 처음부터 재생하세요."
                                     : L"건반으로 소리를 확인하거나 MIDI 파일을 열어 보세요.");
            } catch (const std::exception &) {
                view.busy = false;
                view.notice.clear();
                auto msg =
                    Text(L"SF2 파일을 열 수 없습니다. 압축되지 않은 SoundFont 2 파일인지 확인하세요.\n") +
                    pendingFont.wstring();
                if (!pendingSupplement.empty())
                    msg += L"\n" + pendingSupplement.wstring();
                if (s.HasFont())
                    msg += L"\n기존 음원은 그대로 유지됩니다.";
                error(w, msg);
            }
            pendingFont.clear();
            pendingSong.clear();
            pendingSupplement.clear();
            redraw();
        }
        if (output && output->state.load()) {
            bool ok = output->state > 0, canceled = output->player.cancel;
            output.reset();
            view.exporting = false;
            if (!ok && !canceled)
                error(w, L"WAV를 저장할 수 없습니다. 파일 이름과 여유 공간을 확인하세요.");
            Tell(ok ? L"WAV 저장 완료" : canceled ? L"WAV 저장 취소" : L"WAV 저장 실패");
        }
        if (view.busy)
            view.notice = L"불러오는 중   ·   " + pendingFont.filename().wstring();
        else if (output)
            view.notice = L"WAV 저장 중   " +
                          std::to_wstring(output->player.Position() * 100 / output->player.Duration()) + L"%";
        else if (GetTickCount64() > clearAt)
            view.notice.clear();
        if (s.audio.GetLastError())
            view.online = false;
        auto old = s.meter;
        view.Tick();
        if ((s.player.IsPlaying() && !s.player.IsPaused()) || s.meter.count || redrawMeters ||
            lastMessage != view.notice || old.stats.accepted != s.meter.stats.accepted ||
            old.stats.bad != s.meter.stats.bad || old.gm != s.meter.gm ||
            !std::equal(old.preset, old.preset + Parts, s.meter.preset))
            redraw();
    }
    void ListPatches() {
        BlankKeys();
        view.notice.clear();
        auto &items = picker.items;
        items.clear();
        items.push_back(L"자동   ·   MIDI 프로그램 변경 따르기");
        for (size_t i = 0; i < view.labels.size(); i++) {
            auto &p = view.presets[i];
            items.push_back(std::to_wstring(p.bank) + L"   /   " + two(p.program) + L"       " +
                            view.labels[i] + (int(i) >= s.engine.PrimaryCount() ? L"   ·   보완 음원" : L""));
        }
        picker.Show(Patch, s.pins[s.channel] + 1);
        redraw();
    }
    void Pick() {
        if (picker.found.empty())
            return;
        int index = picker.found[picker.index], kind = picker.kind;
        picker.kind = 0;
        if (kind >= proBase) {
            SelectPro(kind, index);
            redraw();
            return;
        }
        if (kind == Patch) {
            s.Pin(index - 1);
            view.Tick();
        }
        redraw();
    }
    void ShowGs() {
        s.Tick();
        const auto &m = s.meter;
        auto &g = m.stats;
        if (m.xg) {
            auto &x = m.xs;
            auto i = s.channel;
            auto num = [](unsigned n) { return std::to_wstring(n); };
            Text t = L"XG System On  " + num(x.reset) + L"    적용  " + num(x.accepted) + L"    벌크  " +
                     num(x.bulk) + L"\n파트  " + num(x.part) + L"    드럼  " + num(x.drums) + L"    효과  " +
                     num(x.fx) + L"    XG NRPN  " + num(x.nrpn) + L"\n화면 제외  " + num(x.ignored) +
                     L"    기타 모델  " + num(x.native) + L"    미지원  " + num(x.other) +
                     L"    형식 오류  " + num(x.invalid) + L"\n\n" + partName(i) +
                     L"    MSB / LSB / PC     " + num(m.bank[i]) + L" / " + num(m.lsb[i]) + L" / " +
                     num(m.program[i]) + L"\n실제 음색   " + view.Name(m.preset[i]) + L"\n음색 대체  " +
                     num(x.fallback) + L"    키 대체  " + num(x.keyFallback) + L"    샘플 없음  " +
                     num(x.empty) + L"\n\n파일 Note On";
            for (int a = 0; a < 4; a++)
                t += Text(L"    ") + wchar_t(L'A' + a) + L" " + num(s.player.Notes(a));
            wchar_t buf[96];
            swprintf_s(buf, L"\n\nVariation   %04X    %s     REV %d    CHO %d", m.variation,
                       m.system ? L"System" : L"Insertion", m.rev, m.chorus);
            t += buf;
            for (int a = 0; a < 4; a++) {
                swprintf_s(buf, L"\nInsert %d     %04X     ", a + 1, m.ins[a]);
                t += buf;
                t += m.dest[a] < 64 ? partName(m.dest[a]) : L"OFF";
            }
            MessageBoxW(w, t.c_str(), L"Yamaha XG  ·  MIDI 수신 정보", MB_OK);
            return;
        }
        Text text =
            L"패치   " + Text(m.patch.data(), m.patch.data() + std::strlen(m.patch.data())) +
            L"    레가토  " + std::to_wstring(g.legato) + L"    CC84 연결  " + std::to_wstring(g.ties) +
            L"\n응답 대기열 등록  " + std::to_wstring(g.replies) + L"    요청 거부  " +
            std::to_wstring(g.rejected) + L"    FE 만료  " + std::to_wstring(g.timeouts) + L"\n" +
            Text(L"GS 수신   ") + (s.gsEnabled ? L"켜짐" : L"꺼짐") + L"     파일 체크섬 오류 허용   " +
            (s.loose ? L"켜짐" : L"꺼짐") + L"\n\n적용한 DT1     " + std::to_wstring(g.accepted) +
            L"\n체크섬 오류     " + std::to_wstring(g.bad) + L"   (허용 " + std::to_wstring(g.recovered) +
            L")" + L"\n미지원 주소 또는 잘못된 값     " + std::to_wstring(g.skipped) + L"\n\n마스터 음량  " +
            std::to_wstring(m.master) + L"     리버브  " + std::to_wstring(m.rev) + L"     코러스  " +
            std::to_wstring(m.chorus) + L"\n\n드럼 파트";
        for (int i = 0; i < Parts; i++)
            if (m.drums[i])
                text += L"    " + partName(i) + L" (MAP " + std::to_wstring(m.drums[i]) + L")";
        auto i = s.channel;
        text += L"\n선택 파트  " + partName(i) + L"      수신 채널  " +
                (m.rx[i] == 16 ? L"OFF" : partName(m.ports[i] * 16 + m.rx[i])) + L"\n파트 음량  " +
                std::to_wstring(m.levels[i]) + L"      팬  " + std::to_wstring(m.pan[i]) + L"\n음 중첩  " +
                Text(m.assign[i] == 0   ? L"Single"
                     : m.assign[i] == 1 ? L"Limited Multi"
                                        : L"Full Multi") +
                L"     컷오프  " + std::to_wstring(m.cutoff[i]) + L"     비브라토 속도  " +
                std::to_wstring(m.rate[i]) + L"\n요청 뱅크 / 프로그램  " + std::to_wstring(m.bank[i]) +
                L" / " + std::to_wstring(m.program[i]) + L"     실제 음색  " + view.Name(m.preset[i]);
        text += L"\n\n드럼 일괄 전송  " + std::to_wstring(g.bulk) + L"     NRPN  " + std::to_wstring(g.nrpn) +
                L"     포르타멘토  " + std::to_wstring(g.glides) + L"\n대체 음색 선택  " +
                std::to_wstring(g.fallback);
        for (int k = 0; k < 4; k++) {
            const auto &name = m.names[k];
            if (name[0])
                text += Text(k < 2 ? L"\nA MAP " : L"\nB MAP ") + std::to_wstring(k % 2 + 1) + L"     " +
                        Text(name.begin(), name.begin() + 12);
        }
        text += Text(m.dual ? L"\n\nMODE 2" : L"\n\nMODE 1") + L"     파일 Note On    A " +
                std::to_wstring(s.player.Notes(0)) + L"    B " + std::to_wstring(s.player.Notes(1)) +
                L"\n딜레이 " + std::to_wstring(m.delay) + L"     EQ 저역 " + std::to_wstring(m.eqLow) +
                L" dB     고역 " + std::to_wstring(m.eqHigh) + L" dB";
        text += Text(L"\n\nEFX   ") + (s.efx ? L"" : L"우회   ") + GsInsert::Name(m.effect) + L"     레벨 " +
                std::to_wstring(m.effectLevel) + L"     전송 REV / CHO / DLY   " +
                std::to_wstring(m.effectSend[0]) + L" / " + std::to_wstring(m.effectSend[1]) + L" / " +
                std::to_wstring(m.effectSend[2]);
        text += L"\n효과 설정 " + std::to_wstring(g.effectWrites) + L"     유형 선택 " +
                std::to_wstring(g.changes) + L"     제어 CC " + std::to_wstring(g.controls);
        text += L"\n지정 파트";
        if (!m.assigned)
            text += L"   없음";
        for (int n = 0; n < Parts; ++n)
            if (m.assigned & (1ull << n))
                text += L"  " + partName(n);
        if (m.partType[i]) {
            wchar_t hint[64];
            swprintf_s(hint, L"\n선택 파트의 EFX 유형 정보   %04X", m.partType[i]);
            text += hint;
        }
        int id = m.preset[i];
        text += Text(L"\n\n음색 맵   ") + mapLabel(m.toneMap[i]) + L"     MAP 0   " + mapLabel(m.mapZero[i]);
        if (id >= 0 && id < int(view.presets.size())) {
            const auto &preset = view.presets[id];
            text += L"\n" +
                    (id >= s.engine.PrimaryCount() ? s.supplementPath : s.fontPath).filename().wstring() +
                    L"   " + std::to_wstring(preset.bank) + L" / " + std::to_wstring(preset.program);
        }
        if (s.engine.HasSupplement())
            text += L"\n보완 프리셋 선택  " + std::to_wstring(g.supplement) + L"     건반 보완  " +
                    std::to_wstring(g.filled);
        text += L"\n음색 보정  " + std::to_wstring(g.shaped) + L"     샘플 없는 노트  " +
                std::to_wstring(g.emptyNotes);
        if (g.lastSkipped) {
            wchar_t hex[64];
            swprintf_s(hex, L"\n마지막 미처리 주소     %02X %02X %02X", g.lastSkipped >> 16,
                       (g.lastSkipped >> 8) & 127, g.lastSkipped & 127);
            text += hex;
        }
        text += L"\n\n재생을 시작하거나 정지하면 집계가 초기화됩니다.";
        MessageBoxW(w, text.c_str(), L"Roland GS  ·  MIDI 수신 정보", MB_OK);
    }
    void SetVoices(int cap) {
        if (!s.engine.SetPolyphony(cap))
            return;
        view.Tick();
        Tell(L"최대 동시발음   " + std::to_wstring(cap) + L" 보이스    ·    모든 파트가 공유");
        redraw();
    }
#include "pro_panel.inc"
    void Menu(int action) {
        HMENU menu = CreatePopupMenu();
        auto add = [&](int id, Text label, bool tick = false) {
            AppendMenuW(menu, MF_STRING | (tick ? MF_CHECKED : 0), id, label.c_str());
        };
        auto sep = [&] { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); };
        if (action == Polyphony) {
            for (int index = 0; index < int(std::size(VOICE_LIMITS)); index++) {
                int n = VOICE_LIMITS[index];
                add(60 + index,
                    std::to_wstring(n) + L" 보이스" + (n == DEFAULT_VOICES ? L"   ·   기본" : L""),
                    s.meter.voiceLimit == n);
            }
            sep();
            add(65, L"동시발음 통계…");

        } else if (action == Input) {
            add(40, L"오디오 출력 다시 연결");
            sep();
            for (int g = 0; g < 2; g++) {
                Text prefix = g ? L"B    " : L"A    ";
                add(50 + 2 * g, prefix + L"WinMM 입력 끄기", s.device[g] < 0);
                for (UINT i = 0; i < midiInGetNumDevs(); ++i) {
                    MIDIINCAPSW cap{};
                    if (midiInGetDevCapsW(i, &cap, sizeof cap) == 0)
                        add(100 + 2 * i + g, prefix + cap.szPname, s.device[g] == int(i));
                }
                sep();
            }
            add(51, L"MIDI 연결 정보");
        } else {
            for (int i = 0; i <= 4; i++) {
                int db = -6 + i * 6;
                add(10 + i, L"출력 게인   " + Text(db > 0 ? L"+" : L"") + std::to_wstring(db) + L" dB",
                    s.gain == db);
            }
            add(32, L"최대 동시발음   ·   " + std::to_wstring(s.meter.voiceLimit) + L" 보이스…");
            add(20, L"리미터", s.limiter);
            add(21, L"선형 벨로시티", s.linear);
            sep();

            add(34, L"XG   ·   자동 감지", s.xgMode == XgMode::Auto);
            add(35, L"XG   ·   항상 사용", s.xgMode == XgMode::Force);
            add(36, L"XG   ·   끄기", s.xgMode == XgMode::Off);
            sep();
            add(26, L"GS 자동 처리", s.gsEnabled);
            add(27, L"MIDI 파일의 GS 체크섬 오류 허용", s.loose);
            add(33, L"SC-88Pro   ·   패치 / 사용자 메모리 / MIDI…");
            add(28, s.meter.xg ? L"XG 수신 정보…" : L"GS 수신 정보…");
            sep();
            if (s.HasFont())
                add(30, s.engine.HasSupplement()
                            ? L"보완 음원 해제   ·   F4   ·   " + s.supplementPath.filename().wstring()
                            : L"보완용 SF2 추가…   ·   F4");
            add(23, L"모든 채널 악기 자동 선택");
            add(24, L"MIDI 입력 및 오디오…");
            sep();
            add(25, L"사용법과 단축키");
            if ((s.HasSong() || s.HasFont()) && !task.valid() && !output)
                add(22, L"파일 닫고 처음 화면으로");
        }
        auto b = view.hit[action];
        POINT pos{b.x * width / Width, (b.y + (action == Input ? 0 : b.h)) * height / Height};
        ClientToScreen(w, &pos);
        int id = TrackPopupMenu(
            menu, TPM_RETURNCMD | TPM_NONOTIFY | (action == Input ? TPM_BOTTOMALIGN : TPM_RIGHTALIGN),
            pos.x + (action == Input ? 0 : b.w * width / Width), pos.y, 0, w, nullptr);
        DestroyMenu(menu);
        if (id >= 34 && id <= 36) {
            BlankKeys();
            s.player.Stop();
            s.xgMode = XgMode(id - 34);
            s.engine.SetXg(s.xgMode);
            view.Tick();
            Tell(id == 34 ? L"XG 자동 감지" : id == 35 ? L"XG 항상 사용" : L"XG 꺼짐");
            return;
        }
        if (id == 33) {
            if (s.meter.xg) {
                Tell(L"GS 패치 편집은 XG를 종료한 후 사용할 수 있습니다.");
                return;
            }
            ProMenu();
            return;
        }
        if (id == 32) {
            Menu(Polyphony);
            return;
        }
        if (id >= 60 && id < 60 + int(std::size(VOICE_LIMITS))) {
            SetVoices(VOICE_LIMITS[id - 60]);
            return;
        }
        if (id == 65) {
            s.Tick();
            const auto &m = s.meter;
            const auto &g = m.stats;
            Text info = L"현재   " + std::to_wstring(m.count) + L" / " + std::to_wstring(m.voiceLimit) +
                        L"     최고   " + std::to_wstring(g.peakVoices) + L"\n포트 A   " +
                        std::to_wstring(m.active[0]) + L"     포트 B   " + std::to_wstring(m.active[1]) +
                        L"\n\n한도 도달로 교체한 보이스   " + std::to_wstring(g.steals) +
                        L"\n그중 릴리스 중 교체   " + std::to_wstring(g.releaseSteals) +
                        L"\n한도를 낮춰 정리한 보이스   " + std::to_wstring(g.trimmed) +
                        L"\n오디오 버퍼 언더런   " + std::to_wstring(s.audio.GetUnderruns()) +
                        L"\n\n한 음이 여러 보이스를 쓸 수 있습니다.\n한도를 바꿔도 발음 통계는 "
                        L"유지됩니다.\n곡을 다시 시작하거나 위치를 이동하면 발음 통계를 초기화합니다.";
            MessageBoxW(w, info.c_str(), L"동시발음 통계", MB_OK);
        }
        if (id >= 10 && id <= 14)
            s.gain = (id - 11) * 6;
        if (id == 20)
            s.limiter = !s.limiter;
        if (id == 21)
            s.linear = !s.linear;
        if (id == 26 || id == 27) {
            BlankKeys();
            s.SetGs(id == 26 ? !s.gsEnabled : s.gsEnabled, id == 27 ? !s.loose : s.loose);
            Tell(L"GS 설정을 변경했습니다. 재생하면 처음부터 적용됩니다.");
        }
        if (id == 30)
            TogglePair();
        if (id == 28)
            ShowGs();
        if (id == 22)
            CloseFiles();
        if (id == 23) {
            for (int i = 0; i < Parts; i++)
                s.engine.Pin(i, -1, -1);
            s.pins.fill(-1);
        }
        if (id == 24)
            Menu(Input);
        if (id == 25)
            ShowHelp();
        if (id == 40) {
            s.player.Stop();
            s.audio.Stop();
            view.online = s.audio.Start();
            Tell(view.online ? L"오디오 출력 연결 완료" : L"오디오 출력 연결 실패");
        }
        if (id == 50 || id == 52 || id >= 100) {
            int g = id == 52 || (id >= 100 && (id & 1));
            s.device[g] = id < 100 ? -1 : (id - 100) / 2;
            if (!s.midi.Select(s.device[g], g)) {
                s.device[g] = -1;
                error(w, L"MIDI 입력 장치를 열 수 없습니다.");
            }
        }
        if (id == 51) {
            Text msg;
            for (int g = 0; g < 2; g++) {
                msg += Text(g ? L"PORT B" : L"PORT A") + L"     WinMM  " +
                       (s.device[g] < 0 ? L"꺼짐" : L"켜짐") + L"     teVirtualMIDI  " +
                       (s.midi.VirtualPortOpen(g) ? L"켜짐" : L"꺼짐") +
                       L"\n\\\\.\\pipe\\MIDISYNTH64_STUDIO_MIDI" + (g ? L"_B" : L"") +
                       (s.midi.PipeReady(g) ? L"   준비됨\n\n" : L"   사용 불가\n\n");
            }
            msg += L"출력 버퍼 언더런   " + std::to_wstring(s.audio.GetUnderruns()) +
                   L"\n오디오 오류 코드   " + std::to_wstring(s.audio.GetLastError());
            MessageBoxW(w, msg.c_str(), L"MIDI 및 오디오", MB_OK);
        }
        s.Apply();
    }
    void CloseFiles() {
        if (task.valid() || output)
            return;
        BlankKeys();
        s.player.Unload();
        s.SetBank(Sf2Bank{}, {});
        s.channel = 0;
        s.muted = s.groupMute = 0;
        s.solo = -1;
        s.Apply();
        picker.kind = 0;
        view.hover = view.focus = 0;
        view.notice.clear();
        view.Refresh();
        redraw();
    }
    void ShowHelp() {
        MessageBoxW(w,
                    L"1. SF2 열기   ·   악기 소리가 담긴 사운드폰트를 고릅니다.\n"
                    L"2. MIDI 열기   ·   연주할 곡을 선택하면 재생이 시작됩니다.\n"
                    L"여러 악기가 나오는 곡에는 GM 악기와 드럼이 든 SF2가 좋습니다.\n"
                    L"두 파일을 함께 끌어 놓아도 됩니다. SF2만 열면 건반을 연주할 수 있습니다.\n\n"
                    L"Ctrl+F   SF2 열기       Ctrl+O   MIDI 열기       Ctrl+S   WAV 저장\n"
                    L"Space   재생 / 일시 정지       Esc   정지 및 리셋       R   반복\n"
                    L"← →   5초 이동       ↑ ↓   음량       F1 / F2 / F6 / F7   그룹 전환\n"
                    L"F3   인서트 효과       F4   보완 음원 추가 / 해제\n"
                    L"F5 / Shift+F5   동시발음 늘리기 / 줄이기\n\n"
                    L"파트를 선택하면 악기를 고정할 수 있습니다. M은 음소거, S는 단독 재생입니다.\n"
                    L"음원을 바꾸면 재생이 멈추고 악기 고정이 풀립니다.",
                    L"MidiSynth64 Studio   ·   사용법과 단축키", MB_OK);
    }
    void ActionFor(int a) {
        if (a == Help) {
            ShowHelp();
            return;
        }
        if (a == Bank)
            a = FontFile;
        if (a == Play && !s.HasFont())
            a = FontFile;
        if (a == Play && !s.HasSong())
            a = Song;

        if (a == None)
            return;
        if (task.valid() &&
            (a == Save || a == Song || a == Bank || a == FontFile || a == Play || a == Patch)) {
            Tell(L"사운드폰트를 불러오는 중입니다");
            return;
        }
        if (a == Play) {
            if (!view.online)
                view.online = s.audio.Start();
            if (view.online) {
                BlankKeys();
                s.Toggle();
            } else
                error(w, L"오디오 출력 장치를 확인하세요. WAV 저장은 계속 사용할 수 있습니다.");
        } else if (a == Stop || a == Reset) {
            BlankKeys();
            s.player.Stop();
            if (a == Reset) {
                s.audio.Stop();
                view.online = s.audio.Start();
                Tell(L"모든 발음을 정지했습니다");
            }
        } else if (a == Loop)
            s.player.repeat = !s.player.repeat;
        else if (a == Rev)
            s.reverb = !s.reverb;
        else if (a == Unmute) {
            s.muted = s.groupMute = 0;
            s.solo = -1;
        } else if (a >= MuteA && a <= MuteD) {
            s.groupMute ^= 0xffffull << (16 * (a - MuteA));
            if (s.solo >= 0 && ((1ull << s.solo) & s.groupMute))
                s.solo = -1;
        } else if (a >= GroupA && a <= GroupD) {
            BlankKeys();
            s.channel = (s.channel & 15) + 16 * (a - GroupA);
            view.Tick();
            view.notice.clear();
        } else if (a == ToggleEfx) {
            s.efx = !s.efx;
            Tell(s.efx ? L"인서트 효과 켜짐   ·   F3" : L"인서트 효과 우회   ·   F3");
        } else if (a == Patch && s.HasFont())
            ListPatches();
        else if (a == GsInfo)
            ShowGs();
        else if (a == Input || a == Options || a == Polyphony)
            Menu(a);
        else if (a == Save)
            SaveFile();
        else if (a == Song || a == FontFile) {
            Path path = choose(w, a);
            if (!path.empty())
                OpenFiles({path});
        } else if (a >= Channels && a < Channels + 16) {
            s.channel = (s.channel & 48) + a - Channels;
            Tell(L"PART " + partName(s.channel) + L"    " + view.Name(s.meter.preset[s.channel]));
        } else if (a >= Mutes && a < Mutes + 16) {
            s.muted ^= 1ull << ((s.channel & 48) + a - Mutes);
            if (s.solo == (s.channel & 48) + a - Mutes)
                s.solo = -1;
        } else if (a >= Solos && a < Solos + 16)
            s.solo = s.solo == (s.channel & 48) + a - Solos ? -1 : (s.channel & 48) + a - Solos;
        s.Apply();
        redraw();
    }
    void Mouse(int x, int y, bool down) {
        if (picker.kind) {
            if (!down)
                return;
            redraw();
            if (Box{232, 158, 555, 385}.has(x, y)) {
                int row = picker.top + (y - 158) / 35;
                if (row < int(picker.found.size())) {
                    picker.index = row;
                    Pick();
                }
            } else if (!Box{209, 53, 606, 536}.has(x, y) || Box{740, 62, 60, 40}.has(x, y))
                picker.kind = 0;
            return;
        }
        int a = view.Hit(x, y);
        view.hover = a;
        view.focus = 0;
        if (down) {
            if (a == Volume || a == Seek || a >= Keys) {
                drag = a;
                SetCapture(w);
            } else {
                ActionFor(a);
                return;
            }
        }
        if (drag == Volume)
            s.engine.SetMasterVolume(std::clamp(x - vol.x, 0, vol.w) * 100 / vol.w);
        if (drag == Seek)
            view.seeking = std::clamp(x - seek.x, 0, seek.w) * s.player.Duration() / seek.w;
        if (drag >= Keys)
            PlayKey(keyAt(x, y));
        redraw();
    }
    void EndDrag(bool commit) {
        if (drag == Seek && view.seeking >= 0 && commit)
            s.player.Seek(view.seeking);
        redraw();
        drag = 0;
        view.seeking = -1;
        MouseOff();
        if (GetCapture() == w)
            ReleaseCapture();
    }
    void Key(int k, bool up, bool autorepeat) {
        auto keys = Text(L"AWSEDFTGYHUJK");
        auto n = keys.find(wchar_t(k));
        redraw();
        if (up) {
            if (n != Text::npos && held[n]) {
                s.engine.Preview(held[n] - 1, 60 + int(n), 0);
                held[n] = 0;
            }
            return;
        }
        if (picker.kind) {
            if (k == VK_ESCAPE)
                picker.kind = 0;
            if (k == VK_UP || k == VK_DOWN)
                picker.Select(picker.index + (k == VK_UP ? -1 : 1));
            if (k == VK_PRIOR || k == VK_NEXT)
                picker.Select(picker.index + (k == VK_PRIOR ? -11 : 11));
            if (k == VK_RETURN)
                Pick();
            if (k == VK_BACK && !picker.query.empty()) {
                picker.query.pop_back();
                picker.Filter();
            }
            redraw();
            return;
        }
        if (!s.HasFont() && k != VK_TAB && k != VK_RETURN && k != VK_SPACE && GetKeyState(VK_CONTROL) >= 0)
            return;
        if (k == VK_UP || k == VK_DOWN) {
            s.engine.SetMasterVolume(s.engine.GetMasterVolume() + (k == VK_UP ? 5 : -5));
            return;
        }
        if (s.HasFont() && (k == VK_LEFT || k == VK_RIGHT)) {
            auto dest = int64_t(s.player.Position()) + (k == VK_LEFT ? -5 : 5) * SAMPLE_RATE;
            s.player.Seek(std::max<int64_t>(0, dest));
            return;
        }
        if (autorepeat)
            return;
        if (k == VK_F5) {
            int current = s.meter.voiceLimit;
            SetVoices(GetKeyState(VK_SHIFT) < 0 ? std::max(current / 2, VOICE_LIMITS[0])
                                                : std::min(current * 2, MAX_VOICES));
            return;
        }
        if (k == VK_F4) {
            TogglePair();
            return;
        }
        if (k == VK_F3) {
            ActionFor(ToggleEfx);
            return;
        }
        if (k == VK_F6 || k == VK_F7) {
            ActionFor((GetKeyState(VK_CONTROL) < 0 ? MuteC : GroupC) + (k == VK_F7));
            return;
        }
        if (k == VK_F1 || k == VK_F2) {
            if (GetKeyState(VK_CONTROL) < 0)
                ActionFor(k == VK_F1 ? MuteA : MuteB);
            else
                ActionFor(k == VK_F1 ? GroupA : GroupB);
            return;
        }
        if (GetKeyState(VK_CONTROL) < 0) {
            if (k == 'O')
                ActionFor(Song);
            if (k == 'F')
                ActionFor(FontFile);
            if (k == 'S')
                ActionFor(Save);
        } else if (k == VK_TAB) {
            static const int order[] = {FontFile, Song,      Save,   Help,     Options, Play,  Stop,
                                        Loop,     Bank,      Patch,  Rev,      Reset,   Input, Unmute,
                                        GsInfo,   Polyphony, GroupA, MuteA,    GroupB,  MuteB, GroupC,
                                        MuteC,    GroupD,    MuteD,  ToggleEfx};
            auto end = std::end(order);
            auto pos = std::find(std::begin(order), end, view.focus);
            for (size_t attempt = 0; attempt < std::size(order); attempt++) {
                if (GetKeyState(VK_SHIFT) < 0)
                    pos = pos == std::begin(order) ? end - 1 : pos - 1;
                else
                    pos = (pos == end || pos == end - 1) ? std::begin(order) : pos + 1;
                if (view.hit.count(*pos))
                    break;
            }
            view.focus = *pos;
            redraw();
        } else if (k == VK_RETURN)
            ActionFor(view.focus);
        else if (k == VK_SPACE)
            ActionFor(Play);
        else if (k == VK_ESCAPE)
            ActionFor(Reset);
        else if (k == 'R')
            ActionFor(Loop);
        else if (s.HasFont() && n != Text::npos && !held[n] && !s.player.IsPaused()) {
            held[n] = s.channel + 1;
            s.engine.Preview(s.channel, 60 + int(n), 101);
        }
    }
    void Paint(HDC dc) {
        if (width < 1 || height < 1)
            return;
        if (!frame || int(frame->GetWidth()) != width || int(frame->GetHeight()) != height)
            frame = std::make_unique<Bitmap>(width, height, PixelFormat32bppRGB);
        {
            Graphics g(frame.get());
            render(g, view, width, height);
            if (picker.kind) {
                g.ScaleTransform(float(width) / Width, float(height) / Height);
                picker.Draw(g, view);
            }
        }
        Graphics screen(dc);
        screen.DrawImage(frame.get(), 0, 0, width, height);
    }
};
} // namespace UI
