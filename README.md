# WinQuickTools

Windows 10 / 11 및 Windows Server(RDP 환경 포함)에서 자주 쓰는 두 가지 관리 작업을 클릭 한 번으로 수행하는 초경량 네이티브 Win32 GUI 유틸리티입니다.

- **Windows 업데이트 끄기 / 복원** (`wuauserv`, `UsoSvc`, `WaaSMedicSvc`, 그룹 정책 레지스트리, 예약 작업 일괄 제어)
- **RDP 클립보드 (`rdpclip.exe`) 안전 재시작** (다중 사용자 서버에서도 **현재 세션의 `rdpclip.exe`만** 종료 후 재시작 + 클립보드 비우기)
- **런타임 의존성 제로**: .NET, Python, WebView2, GPU/OpenGL 없이 순수 Win32 C++ 단일 `.exe`로 즉시 실행 (GPU 없는 RDP 서버에서도 100% 동작)
- **시스템 트레이 빠른 실행**: 트레이로 숨긴 뒤 우클릭으로 `rdpclip 재시작` 및 `Windows 업데이트 제어` 즉시 실행
- **한국어 / English 실시간 전환** 및 고해상도(Per-Monitor V2 DPI) 지원

---

## 스크린샷 (Screenshots)

| 한국어 UI | English UI |
| :---: | :---: |
| ![Korean UI](assets/screenshot-ko.png) | ![English UI](assets/screenshot-en.png) |

---

## 주요 기능 상세

### 1. Windows 업데이트 제어 (끄기 / 복원)
**업데이트 끄기**는 자동 업데이트와 설정 앱의 수동 검색을 차단하고, 기능·품질·드라이버·기타 업데이트의 검색 원본을 제한합니다. 관리자 권한이 필요합니다.

| 대상 | 차단 및 복원 동작 |
| --- | --- |
| 업데이트 정책 | 자동 업데이트와 수동 검색을 끄고, 공개 서버로 연결할 수 없도록 WSUS 정책과 네 가지 검색 원본 정책을 함께 적용합니다. 복원하면 기존 정책값과 사내 WSUS 주소가 돌아옵니다. |
| 서비스 | 설치된 `wuauserv`, `UsoSvc`, `WaaSMedicSvc`의 시작 유형을 변경하고 중지를 확인합니다. 복원 시 저장한 시작 유형과 자동 시작 지연 설정을 적용합니다. |
| 예약 작업 | 작업 스케줄러의 `WindowsUpdate`, `UpdateOrchestrator`, `WaaSMedic` 폴더에서 숨겨진 작업을 포함해 설치된 항목을 조회하고 비활성화합니다. 복원하면 원래 활성 상태로 돌아갑니다. |

정책을 다시 읽고 서비스 중지 및 시작 유형, 예약 작업 상태까지 확인해야 **꺼짐 (차단됨)**이 표시됩니다. 보호된 항목이 변경을 거부하면 **일부 차단됨**으로 표시되고 작업 로그에 항목명과 오류 코드가 남습니다. 재부팅하거나 조직 정책이 갱신된 뒤에는 **새로고침(F5)**으로 다시 확인할 수 있습니다.

이미 설치를 마치고 재부팅을 기다리는 업데이트는 재부팅 때 적용될 수 있습니다. 이전 버전에서 이미 차단했고 원래 값의 기록이 없는 항목은 이전 버전의 복원 기본값을 사용합니다.

Microsoft의 [Windows Update 연결 정책](https://learn.microsoft.com/en-us/windows/privacy/manage-connections-from-windows-operating-system-components-to-microsoft-services#29-windows-update)과 [업데이트 유형별 검색 원본](https://learn.microsoft.com/en-us/windows/deployment/update/wufb-wsus)을 참고했습니다.

### 2. RDP 클립보드 (`rdpclip.exe`) 재시작
원격 데스크톱(RDP) 사용 중 복사/붙여넣기가 갑자기 먹통이 되었을 때 즉시 복구합니다.

- `CreateToolhelp32Snapshot` + `ProcessIdToSessionId`로 **현재 내 세션의 `rdpclip.exe`만** 판별하여 종료 (멀티 세션 Windows Server에서 다른 사용자의 클립보드를 건드리지 않음)
- 시스템 디렉터리(`%SystemRoot%\System32\rdpclip.exe`)의 정품 바이너리를 직접 실행 후 프로세스 유지 여부를 검증
- 클립보드 데이터가 꼬인 경우를 위한 **클립보드 비우기** 버튼 제공

### 3. 편의 기능
- **시스템 트레이 지원**: `트레이로 숨기기` 클릭 시 트레이 상주, 우클릭 메뉴에서 원클릭 `rdpclip 재시작` / `업데이트 끄기·켜기`
- **단일 인스턴스 보장**: 트레이에 숨겨진 상태에서 다시 실행하면 기존 창을 전면으로 복원
- **단축키**: `F5` (상태 새로고침), `Tab` / `Enter` / `Space` (키보드 조작)

---

## 빌드 방법 (Build from Source)

### Windows (Visual Studio / CMake)
```powershell
cmake -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
결과물: `build\Release\WinQuickTools.exe`

### Linux (MinGW-w64 크로스 컴파일)
```bash
make test
make all
make check-imports
```
결과물: `build/WinQuickTools.exe` (표준 Windows 시스템 DLL만 참조하는 완전 단독 실행 파일)

---

## 프로젝트 구조

```text
win-quick-tools/
├── src/
│   ├── main.cpp             # 엔트리 포인트, DPI 설정, 단일 인스턴스 가드
│   ├── main_window.{h,cpp}  # Fluent Dark 네이티브 Win32 GUI & 시스템 트레이
│   ├── windows_update.{h,cpp}# SCM / 레지스트리 정책 / 예약 작업 제어
│   ├── rdpclip.{h,cpp}      # 세션 안전 rdpclip.exe 조회 및 재시작
│   ├── system_info.{h,cpp}  # 관리자 권한, 세션, 클립보드, 숨김 프로세스 유틸
│   ├── core_logic.{h,cpp}   # 상태 판별 및 포매팅 순수 로직 (단위 테스트 대상)
│   └── i18n.h               # 한국어 / 영어 UI 문자열 테이블
├── res/
│   ├── app.manifest         # UAC requireAdministrator & PerMonitorV2 DPI
│   ├── app.rc               # 아이콘, 매니페스트, 버전 정보 리소스
│   └── resource.h
├── assets/                  # 멀티 해상도 .ico 아이콘 및 스크린샷
├── scripts/generate_icon.py # 아이콘 생성 스크립트
├── tests/core_logic_test.cpp# 핵심 상태 로직 단위 테스트
├── Makefile                 # MinGW-w64 크로스 컴파일 & 테스트
├── CMakeLists.txt           # MSVC / MinGW CMake 빌드
└── .github/workflows/build.yml # Windows CI 빌드 및 릴리스 자동화
```

## 라이선스

[MIT License](LICENSE)
