# MidiSynth64 Studio

A portable SoundFont 2 MIDI player and stereo WAV renderer for Windows x64. The interface is in Korean. Bring your own **.sf2** and **.mid** files, then drop both into the window to play.

Windows x64용 사운드폰트 플레이어입니다. 설치 없이 MIDI 파일을 재생하고, 건반을 직접 연주하고, 믹서 설정을 적용한 WAV 파일을 만들 수 있습니다.

![시작 화면에서 SF2와 MIDI를 각각 선택할 수 있습니다](docs/welcome.png)

## 처음 사용하기

1. **Releases**에서 이름이 `-win-x64.zip`으로 끝나는 파일을 받아 압축을 풉니다.
2. `MidiSynth64Studio.exe`를 실행하고 **SF2 열기**에서 사운드폰트를 선택합니다. 여러 악기를 쓰는 곡에는 GM 호환 SF2를 권장합니다.
3. **MIDI 열기**에서 곡을 고르면 재생됩니다. SF2와 MIDI를 함께 창에 끌어 놓아도 됩니다.

실행 패키지에는 음원과 곡이 포함되지 않습니다. SF2만 열면 화면 건반을 연주할 수 있습니다. MIDI를 먼저 열면 SF2를 선택할 때까지 곡을 준비해 둡니다.

| 기능 | 단축키 |
|---|---|
| 사운드폰트 / MIDI 열기 | Ctrl+F / Ctrl+O |
| 재생 및 일시 정지 / 정지 | Space / Esc |
| 선택한 파트의 악기 변경 | 파트 클릭 후 악기 목록 열기 |
| 보완 음원 추가 또는 해제 | F4 |
| 최대 동시발음 조절 | F5 / Shift+F5 |
| WAV 저장 | Ctrl+S |

[사용 설명서와 문제 해결](docs/Guide.md) · [GS 지원 범위](docs/GS.md) · [XG 지원 범위](docs/XG.md) · [변경 기록](CHANGELOG.md)

## 지원 기능

- MIDI, KAR 파일 재생과 WinMM MIDI 입력. 파일은 최대 4포트 64파트, 실시간 입력은 2포트입니다.
- GM 및 GS·XG 메시지 처리, 파트별 음소거와 단독 재생, 프리셋 고정, 선택적인 두 번째 SF2로 누락된 음색 보완
- 256보이스 기본값, 최대 1,024보이스. 44.1 kHz 스테레오 PCM16 WAV 출력

합성 결과는 사용자가 선택한 SF2에 따라 달라집니다. 장치별 파형과 세부 효과는 소프트웨어로 근사합니다. 압축 SF3, 기기 ROM, 보컬 하모니, LCD 메시지 및 개별 출력 라우팅은 지원하지 않습니다.

## 소스 빌드

Windows x64, Visual Studio 2022의 **C++를 사용한 데스크톱 개발** 워크로드, Windows SDK와 CMake 3.20 이상을 준비합니다. 루트에서 다음 명령을 실행하면 Release 빌드와 CTest를 진행합니다.

```powershell
.\build.bat
.\build-x64\Release\MidiSynth64Studio.exe
```

테스트를 제외한 프로그램만 빌드할 수도 있습니다.

```powershell
cmake -S . -B build-app -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=OFF
cmake --build build-app --config Release
```

## 배포 파일 만들기

PowerShell 7에서 저장소 루트의 `./tools/package.ps1`를 실행합니다. 빌드와 테스트가 성공하면 `dist/`에 버전별 Windows ZIP과 SHA-256 파일이 생깁니다. [Windows 워크플로](.github/workflows/windows.yml)는 푸시, 풀 리퀘스트, 수동 실행에서 같은 스크립트를 사용합니다. 결과는 Actions 아티팩트로만 보관하며 GitHub Release를 자동 발행하지 않습니다.

| 경로 | 내용 |
|---|---|
| host/ | Win32 GUI, 오디오와 MIDI 입출력 |
| src/ | SF2 합성, MIDI 파일 처리, GS·XG 해석과 효과 |
| include/ | 합성 엔진이 참조하는 기존 타입 및 선언. 독립 DLL은 빌드하지 않습니다. |
| res/ | 앱 아이콘과 버전 리소스 |
| tests/ | 엔진 회귀 검사, GUI 조작 및 WAV 검사. fixtures/의 소형 음원과 테스트 시퀀스는 테스트 전용입니다. |

## 출처 및 사용 조건

MidiSynth64 기반의 합성 엔진에 QS1000 Studio에서 이식한 호스트 코드를 사용합니다. 기존 저작권 및 고지문은 [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt)에 있습니다. 이 저장소 전체에 대한 별도 라이선스는 아직 지정되지 않았습니다.

