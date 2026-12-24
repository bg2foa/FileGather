# 文件归集器 (FileGather)

[简体中文](README.md) | [English](README.en.md) | [Español](README.es.md) | [Português](README.pt.md) | [Français](README.fr.md) | [Deutsch](README.de.md) | [日本語](README.ja.md) | [한국어](README.ko.md)

[![Version](https://img.shields.io/badge/version-0.2.2-blue.svg)](https://github.com/bg2foa/FileGather/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%2F%20x86-lightgrey.svg)](#)
[![Language](https://img.shields.io/badge/language-C%2B%2B17-00599C.svg)](#)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

**FileGather (파일 수집기)**는 블랙·화이트·블루 플랫 디자인의 Windows용 미니멀 파일 수집 도구입니다. 네이티브 C++17과 Win32 API로 단일 정적 실행 파일로 컴파일되어 외부 런타임이 필요 없으며, 직관적인 좌우 2창 GUI, 자동화용 CLI, 그리고 10개 언어(중국어 간체, 중국어 번체, 영어, 프랑스어, 독일어, 일본어, 한국어, 포르투갈어, 러시아어, 스페인어) 현지화를 지원합니다.

---

## 주요 기능

- **USB 휴대폰 저장소 지원 (MTP / WPD)**: 휴대폰을 USB로 PC에 연결하면(안드로이드 MTP ‘파일 전송’ 모드, iPhone 이동식 저장 장치, USB 대용량 저장 장치) 왼쪽 **원본 폴더** 창과 오른쪽 **대상 폴더** 창 모두에서 휴대폰 저장소를 선택·탐색·폴더 생성 및 읽기/쓰기할 수 있습니다(`mtp://<휴대폰이름>/<저장소명>/...`). 장치 연결/해제를 자동 감지하며 CLI에서도 `mtp://` 경로를 직접 지정할 수 있습니다.
- **동일 유형 파일 수집**: 원본 폴더(모든 하위 폴더 포함 재귀 검색 또는 현재 폴더만 검색)에서 지정한 유형의 파일을 **이동(잘라내기)** 또는 **복사**하여 대상 폴더로 모읍니다(원본 폴더와 대상 폴더가 같아도 지원).
- **파일 형식 및 확장자 설정**: 이미지, 동영상, 오디오, 문서, 압축 파일, 설치 프로그램, 코드 및 설정, 모든 파일 기본 제공 항목과 함께 **기타** 체크박스로 사용자 지정 확장자를 입력할 수 있습니다(통합 안내 문구 `예: .jpg, .png (쉼표로 구분)` 표시, 영문자·숫자·`.`·영문 쉼표 `,`·공백 입력 지원).
- **안전한 중복 처리 및 저장 정책**:
  - **중복 처리**: 자동 번호 매기기(`이름 (1).ext`), 기존 파일 건너뛰기, 더 최신인 경우 덮어쓰기, 기존 파일 덮어쓰기 지원;
  - **저장 구조**: 대상 폴더에 평면 저장 또는 확장자별 하위 폴더 생성;
  - **안전 보호**: 대상 폴더가 원본 폴더 내부에 있으면 무한 루프 방지를 위해 자동 건너뛰기, 원본과 대상이 같을 때 자기 덮어쓰기 방지, 이동 후 빈 하위 폴더 정리, 이름과 크기가 같은 파일 건너뛰기, 작업 중 안전한 취소 지원.
- **미니멀 플랫 3:2 고정 창 및 10개 언어 현지화**: 블랙·화이트·블루 3색 중심(빨간색은 경고·오류·중지에만 사용), 크기 조절 불가·최대화 버튼 없는 3:2 고정 비율 창. 기본값은 중국어 간체이며, 우측 상단 **언어** 드롭다운 메뉴에서 **시스템 설정 따르기** 및 10개 언어(중국어 간체, 중국어 번체, English, Français, Deutsch, 日本語, 한국어, Português, Русский, Español)를 즉시 전환하고 사용자별 설정을 저장합니다(시스템 설정을 맨 위에 유지하고 간체·번체 다음은 영어 이름 알파벳순으로 정렬). 메인 창, 옵션, 정보 창, 휴대폰/로컬 선택기, 작업 로그, CLI(`--lang`), 설치 프로그램, 제거 프로그램까지 모두 현지화되었습니다.
- **이중 배포 형태 (x64 / x86 네이티브 정적 빌드)**:
  - **설치 버전 (`build/x64/FileGather-Setup-x64.exe` / `build/x86/FileGather-Setup-x86.exe`)**: 기본 설치 경로는 `C:\Program Files\bg2foa-tools\FileGather`입니다. **찾아보기...** 버튼으로 폴더를 선택하면 `<선택폴더>\bg2foa-tools\FileGather`로 자동 지정되며, 입력창에 직접 경로를 입력하면 수정 없이 그대로 설치됩니다. 설치 프로그램과 제거 프로그램 모두 10개 언어를 지원하며, 기본적으로 Windows 시스템 UI 언어를 자동으로 따르고 언어 전환 버튼이 없습니다. SemVer 버전 비교, 시작 메뉴·바탕 화면 바로 가기, 폴더 우클릭 메뉴, 표준 제거 프로그램(`bg2foa-tools` 폴더가 완전히 비어 있을 때만 안전하게 정리)을 제공합니다.
  - **단일 파일 포터블 버전 (`build/x64/FileGather-x64.exe` / `build/x86/FileGather-x86.exe`)**: 레지스트리를 건드리지 않고 모든 GUI 및 CLI 기능을 사용하는 독립 실행 파일입니다.
- **GUI 및 CLI 이중 모드**: 인수 없이 실행하면 GUI가 열리며, `gather` 및 `scan` 하위 명령(`--lang`, `--json` 지원)으로 자동화 스크립트를 작성할 수 있습니다.

---

## 프로젝트 구조

```text
FileGather/
├── build.ps1                     # 단위 테스트 및 x64/x86 빌드 스크립트
├── LICENSE                       # GNU General Public License v3.0
├── README.md                     # 중국어 간체 문서 (기본)
├── README.en.md                  # 영어 문서
├── README.es.md                  # 스페인어 문서
├── README.pt.md                  # 포르투갈어 문서
├── README.fr.md                  # 프랑스어 문서
├── README.de.md                  # 독일어 문서
├── README.ja.md                  # 일본어 문서
├── README.ko.md                  # 한국어 문서
├── .gitignore                    # Git 제외 규칙
├── src/
│   ├── main.cpp                  # 진입점 (GUI / CLI / 설치 버전 훅)
│   ├── core/                     # 파일 수집, 폴더 검색 및 휴대폰 저장소 엔진
│   ├── gui/                      # 미니멀 플랫 Win32 GUI (app / dialogs / icons / i18n*)
│   ├── cli/                      # CLI 하위 명령 (gather / scan / --lang / --json)
│   ├── shell/                    # 설치 버전 폴더 우클릭 메뉴 및 설치 감지
│   ├── setup/                    # 자체 압축 해제 LZMS 설치 및 제거 프로그램
│   ├── tools/                    # LZMS 패키지 빌더 (pack_payload)
│   └── res/                      # 원본 아이콘, 매니페스트 및 버전 리소스 (.rc)
├── tests/
│   └── test_core.cpp             # 코어, 설치 경로 및 10개 언어 단위 테스트 스위트
└── build/                        # 아키텍처별 빌드 결과물
    ├── x64/                      # 64비트 (FileGather-x64.exe / FileGather-Setup-x64.exe)
    └── x86/                      # 32비트 (FileGather-x86.exe / FileGather-Setup-x86.exe)
```

---

## 빌드 및 테스트

### 요구 사항

- Windows 10 / Windows 11
- **LLVM-MinGW (UCRT)** 툴체인 (`x86_64-w64-mingw32-clang++.exe`, `i686-w64-mingw32-clang++.exe`, `windres`, `llvm-readobj`; WinGet으로 `MartinStorsjo.LLVM-MinGW.UCRT` 설치 또는 환경 변수 `LLVM_MINGW_BIN` 설정)

### 빌드 명령어

소스 루트 디렉터리의 PowerShell에서 실행합니다:

```powershell
# 단위 테스트 실행 후 build\x64\ 및 build\x86\에 4개 바이너리 모두 빌드
.\build.ps1

# 테스트를 건너뛰고 빠르게 다시 빌드
.\build.ps1 -SkipTests
```

`build/x64/` 및 `build/x86/`에 다음 파일이 생성됩니다:
- `FileGather-Setup-x64.exe` / `FileGather-Setup-x86.exe`: 자체 압축 해제 설치 프로그램
- `FileGather-x64.exe` / `FileGather-x86.exe`: 단일 파일 포터블 실행 파일

---

## CLI 사용법

```powershell
# 버전 및 도움말 확인
FileGather-x64.exe --version
FileGather-x64.exe --help --lang ko-KR

# 일치하는 파일 검색 (JSON 출력)
FileGather-x64.exe scan -s "D:\Photos" -e ".jpg,.png" --json

# 일치하는 파일 재귀 이동 (자동 번호 매기기 및 빈 폴더 정리 포함)
FileGather-x64.exe gather -s "D:\Docs" -t "D:\Collected" -e ".pdf,.docx" --mode move --conflict rename --cleanup-empty

# 복사 모드로 확장자별 하위 폴더 생성 (원본과 대상 동일 가능)
FileGather-x64.exe gather -s "D:\Media" -t "D:\Media" --preset image --mode copy --organize by-ext --json
```

---

## 라이선스 및 면책 조항

이 프로젝트는 **GNU General Public License v3.0 (GPLv3)** 오픈 소스 라이선스로 배포됩니다. 자세한 내용은 [LICENSE](LICENSE)를 참조하세요.

- **허용**: 상업적 사용을 포함한 자유로운 사용, 복사, 수정 및 재배포.
- **요구 사항**: 원본 또는 수정된 버전을 배포할 때 저작권 고지와 GPLv3 라이선스 전문을 유지하고, 대응하는 전체 소스 코드를 제공하며, 2차 저작물도 **GPLv3**로 공개해야 합니다.

**면책 조항**: 본 소프트웨어는 "있는 그대로(AS-IS)" 제공되며 어떠한 명시적·묵시적 보증도 하지 않습니다. 중요한 파일을 대량 이동하기 전에 반드시 사본으로 먼저 테스트하세요.
