# OnAir Windows 네이티브 소스

기존 인계본의 수신 알고리즘을 C++20으로 옮겼다. Win32 창, GDI+ 렌더링, waveOut 출력, USB와 RTL-TCP 입력이 한 프로세스에서 동작한다. C로 작성한 BSAC 연결부와 외부 C/C++ 코드는 정적으로 링크한다. 원본 인계 폴더는 변경하지 않았다.

## 오프라인 빌드

개발 PC에서 Windows x64 UCRT용 LLVM-MinGW 20261202, CMake 3.22 이상과 Ninja를 PATH에 둔다. LLVM-MinGW 배포본의 clang, clang++, windres를 사용한다. 배포된 프로그램에는 개발 도구가 필요 없다. 처음부터 빌드하거나 포함 압축 소스를 교체했을 때 새 빌드 폴더를 사용한다.

```
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_RC_COMPILER=windres -DCMAKE_BUILD_TYPE=Release
cmake --build build --target OnAir Verify --parallel 12
build\Verify.exe
```

빌드 결과는 build\OnAir.exe다. Verify.exe는 별도 테스트 프로그램이다. 인수 없이 실행하면 RS 1~8바이트 오류 정정과 독립적인 좌우 채널 FM 복조를 검사한다. 첫 인수에 원본 인계본의 outputs\rtl_access_units 경로를 주면 321개 AU를 디코딩해 PCM SHA-256을 검사한다. 그 뒤에 직접 저장한 짧은 TS, WAV 파일 경로를 추가하면 각각 최대 20초 동안 앱 자체 음량 0으로 재생을 검사한다. 수신한 방송과 IQ 표본은 소스 패키지에 넣지 않았다.

## 구현 경계

- app.rc의 한국어 문자열은 CMake에서 llvm-windres에 --codepage=65001을 명시해 컴파일한다. Verify는 빌드한 대화 상자의 UTF-16 문구와 영상 표시 영역 계산을 검사한다.
- 기본 표시 비율은 16:9다. 실시간 및 녹화 재생 모두 paint.h의 videoRect를 사용한다. OnAir.ini의 A 1은 16:9, A 0은 원본 비율이며, A 항목이 없는 기존 파일은 16:9로 연다. TS 저장 형식은 유지한다.
- source.h가 USB 및 RTL-TCP 읽기, 취소와 유한 큐를 담당한다. 연속 수신 중 오버런이 생기면 세션을 중지한다. USB에서는 가장 가까운 지원 이득을 선택한다.
- ofdm.h와 fec.h에서 2.048 MS/s의 Mode I 신호를 복조한다. 널 심볼 및 위상 기준 동기화, 반송파 주파수 오차 보정, FIC CRC, MSC 시간 역인터리빙, EEP-3A/3B, RS(204,188) 순으로 처리한다.
- media.h에서 원본의 단일 패킷 PSI / ODUpdate, 90 kHz SL, PES당 완전한 AU, AVC 및 44.1/48 kHz BSAC 스테레오 형식을 처리한다. 모든 MPEG-TS 규격을 지원하는 범용 플레이어는 아니다.
- fm.h는 1.2 MS/s에서 300 kHz 오프셋을 보정하고 240 kHz에서 위상차를 복조한다. 19 kHz 파일럿으로 좌우 채널을 분리하고 48 kHz로 출력한다.
- player.h에서 재생, 녹화 및 녹음, 파일 재생과 영상 표시 시점을 관리한다. app.h, paint.h, layout.h, main.cpp, app.rc가 UI를 구성한다.
- HD 검토 시 Msc::frame의 188바이트 전송 패킷 출력 뒤에 별도 디코더를 연결할 수 있다. 현 버전은 조건부 접근 표시가 있는 서비스를 선택하지 않는다. 인계본에 HD용 Android 공급사 런타임이 없으며 Windows용 HD 디코더와 권한 처리 경로는 검증되지 않았다. HD는 미구현이다. 데이터 DMB도 제외했다.

## 포함 소스

- rtl.tar.gz는 RTL-SDR Blog master 스냅샷이다. CMake에서 일괄 전송 제한 시간을 1200 ms로 설정하고 제어 쓰기의 일시적 PIPE 오류를 한 번 재시도한다.
- usb.tar.gz는 libusb 1.0.29다. h264.tar.gz에는 Cisco OpenH264 2.6.0의 API, 공통 코드와 디코더 소스가 있다.
- bsac.tar.gz에는 인계본의 yhlee/bsac f67b817f8a013d90840df5e5ddf4325c062d8e88에서 가져온 libavcodec, libavutil과 Windows 설정이 있다. 기존 bsac-decoder-state.patch가 적용된 상태다. 종료 시 BSAC 확장 메모리를 반환하도록 aacdec.c를 수정했다. CMake에서 AAC/BSAC에 필요한 부분만 빌드한다.
- viterbi.cpp와 기준 IQ는 인계본에서 가져왔다. IQ의 고지는 ODR-DAB-CIR.txt에 있다. 앱과 함께 제공한 Licenses도 참조한다.
- 외부 소스의 기존 빌드 스크립트는 사용하지 않는다. CMake와 네이티브 C/C++ 도구만으로 위 과정을 검증했다.
