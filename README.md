<div align="center">

# 야문 파일 정리기

**중복 파일 정리와 파일명 일괄 변경을 한 창에서**

내용을 읽어 중복을 찾고, 여러 파일의 이름을 한꺼번에 바꾸는 Windows 앱. 모두 되돌릴 수 있습니다

<sub>A portable Windows app that finds duplicate files by content and renames files in bulk, with undo for both. · <a href="#english">English</a></sub>

[![Release](https://img.shields.io/github/v/release/Yamoon-jjang/Yamoon-File-Cleaner?label=%EB%B0%B0%ED%8F%AC%EB%B3%B8&color=2f5aa8)](https://github.com/Yamoon-jjang/Yamoon-File-Cleaner/releases/latest)
![Platform](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D6)
[![License](https://img.shields.io/badge/License-MIT-green)](LICENSE)

</div>

<img src="docs/screenshots/m_list.png" alt="여러 폴더에 흩어진 소설, 사진, 압축의 중복을 찾은 화면" width="100%">

## 받아서 쓰기

1. [최신 배포본](https://github.com/Yamoon-jjang/Yamoon-File-Cleaner/releases/latest)에서 zip을 받아 압축을 풉니다. 설치는 없습니다.
2. `YamoonFileCleaner.exe`를 실행하고 폴더를 끌어다 놓습니다. 여러 개를 놓아도 됩니다.
3. 할 일을 고릅니다.
   - **중복 정리** — [검사 시작] → 정리 대상 확인 → [보관 폴더로 이동]
   - **파일명 일괄 변경** — 바꿀 방법 고르기 → 바뀔 이름 확인 → [이름 바꾸기]

자세한 내용은 zip에 든 `사용 설명서.html`에 그림과 함께 있습니다.

## 중복 정리

| 종류 | 하는 일 |
|---|---|
| 소설 · 문서 | txt · cap · md · epub · docx · hwp · hwpx · odt · pdf의 본문 비교. 저장 방식 · 줄바꿈 · 확장자가 달라도 찾음 |
| 회차가 있는 소설 | `1-23`이 `1-44`에 그대로 들어 있으면 짧은 쪽을 고름. `1-23`과 `24-44`는 그대로 둠 |
| 사진 | 똑같은 사진은 물론 줄이거나 다시 저장한 사진도 찾음. 연속 촬영은 따로 표시 |
| 압축 | zip · cbz · rar · cbr · 7z를 풀지 않고 속 파일까지 비교 |
| 영상 · 소리 | 똑같은 파일과, 제목 같은 정보만 다른 mp3 · flac · m4a · mp4 · mov를 찾음 |
| 폴더 | 속 파일이 모두 똑같은 폴더를 한 번에 정리 |
| 그 외 | 모든 파일에서 완전히 똑같은 것을 찾음 |

<img src="docs/screenshots/m_photo.png" alt="남길 사진과 비슷한 사진을 나란히 비교하는 화면" width="100%">

### 정리 대상을 선택하고 확인하기

- **체크 = 보관 예정**, 체크 해제 = 원래 위치에 보존. 보호 파일은 자동 정리하지 않습니다.
- [일괄 선택]에서 안전한 완전 동일 파일 / 본문 비교 추천 문서 / 내용 포함 파일을 개별 선택하거나 기존 자동 추천으로 돌아갈 수 있습니다.
- 안전한 중복 모두 선택·현재 결과 선택 해제는 현재 조건에 직접 맞는 전체 파일에 적용합니다(스크롤과 무관). 다른 조건의 선택은 남습니다.
- 필터를 바꾸어도 기존 체크는 유지되며, 현재 결과 밖 선택이 있으면 처리 전에 범위를 확인합니다. [선택 파일 보기]에서 전체 대상을 확인할 수 있습니다.
- [보관 폴더로 이동]은 보관 폴더로 옮기는 기능입니다. [보관 파일 관리]에서 확인한 후 휴지통으로 보낼 수 있습니다.

### 고른 파일을 보내는 길

| 단추 | 쓸 때 | 원래 자리 | 되돌리기 |
|---|---|---|---|
| 보관 폴더로 옮기기 | 중복을 치울 때 | 없어짐 | 됨 |
| 다른 폴더로 이동 | 원하는 곳에 모을 때 | 없어짐 | 됨 |
| 다른 폴더로 복사 | 한 벌 더 만들 때 | 그대로 | 필요 없음 |

체크한 줄에서 오른쪽 단추를 누르면 체크한 파일 전체에 적용됩니다. 실행하기 전에 보내는 곳과 받는 곳을 보여 줍니다.

### 정리된 폴더를 기준으로

공들여 정리한 폴더가 있으면 **보호**로 두세요. 그 폴더는 기준으로만 쓰고 건드리지 않으며, 다른 폴더 · 드라이브 · 외장하드의 중복만 고릅니다. 중복을 치운 뒤에는 **보호 폴더에 없는 새 파일만** 골라 한 번에 옮겨 넣을 수 있습니다.

## 파일명 일괄 변경

맨 윗줄의 [파일명 일괄 변경]을 누르면 바뀝니다. **바뀔 이름을 먼저 보고, 확인한 뒤에** 바꿉니다.

### 1. 할 일을 고릅니다

<img src="docs/screenshots/m_jobs.png" alt="오른쪽에 열세 가지 작업이 보기와 함께 나온 화면" width="100%">

오른쪽에 자주 쓰는 작업 열세 가지가 보기와 함께 있습니다. 하나를 누르면 됩니다.

### 2. 바뀔 이름을 확인하고 바꿉니다

<img src="docs/screenshots/m_name.png" alt="소설 이름 정리로 바뀔 이름을 보여 주는 화면" width="100%">

왼쪽은 지금 이름, 가운데는 바뀔 이름이고 바뀐 글자에는 색이 칠해지고 없어지는 글자에는 줄이 그어집니다. 그림은 **소설 이름 정리**입니다. 회차를 `001-044` 모양으로 맞추고 `[번역]` · `@닉네임` · `(1)`은 지우며, `(미완)` · `[개정판]` · `[작가]` · `(상)`처럼 뜻이 있는 말은 남깁니다. 다른 일을 고르려면 [← 작업 목록]을 누릅니다.

### 3. 제각각인 소설 이름을 한 형식으로 맞춥니다

<img src="docs/screenshots/m_novel.png" alt="소설 이름 형식 맞추기로 바뀔 이름을 보여 주는 화면" width="100%">

`작가-작품-권수`, `(완결) 작품`, `[작가] 작품`처럼 순서가 다른 이름을 **고른 형식 하나로** 맞춥니다. 작가 · 작품 · 권수 · 완결 · 장르 · 번역의 순서를 직접 정할 수 있고, 고른 파일 모두에 `[번역]`이나 `[AI번역]`을 한꺼번에 붙일 수도 있습니다. 어느 쪽이 작가인지 알 수 없는 파일은 바꾸지 않고 따로 모아 보여 줍니다.

맞춘 뒤에는 [이동·복사]에서 **작가별 · 작품별 폴더로 나누어** 넣을 수 있습니다.

### 4. 여러 기능을 함께 씁니다

<img src="docs/screenshots/m_name2.png" alt="글자 바꾸기와 번호 붙이기를 함께 적용한 화면" width="100%">

[작업 추가]를 누르면 기능이 아래로 쌓이고 **위에서부터 차례로** 적용됩니다. 그림은 `IMG_`를 지운 뒤 번호를 붙인 것입니다. 자주 쓰는 조합은 저장해 둘 수 있습니다.

### 5. 본문을 읽어 회차를 채웁니다

<img src="docs/screenshots/m_tail.png" alt="회차·완결 표시 정리로 바뀔 이름을 보여 주는 화면" width="100%">

**회차·완결 표시 정리**는 마지막 회차가 `1-00`으로 비어 있는 소설의 본문을 읽어 실제 회차를 넣고, `_T_검`처럼 제각각인 끝 표시를 하나로 맞춥니다. 완결과 19금 표시는 남깁니다.

### 이런 이름이 이렇게 됩니다

| 작업 | 지금 이름 | 바뀔 이름 |
|---|---|---|
| 소설 이름 정리 | `[완결] 하늘_검객_1-44(1) @아무개.txt` | `하늘 검객 001-044 완.txt` |
| 소설 이름 형식 맞추기 | `홍길동-하늘검객-1-44-완결-무협.txt` | `홍길동 - 하늘검객 001-044 완 (무협).txt` |
| 회차·완결 표시 정리 | `하늘 검객_1-00_T_검.txt` | `하늘 검객_1-70_검.txt` |
| 글자 바꾸고 번호 붙이기 | `IMG_바다.jpg` | `바다 002.jpg` |
| 찍은 날짜로 | `IMG_3921.jpg` | `2026-12-24 001.jpg` |
| 자막을 영상에 맞추기 | `ep01.srt` | `[자막] 드라마 01.srt` |
| 깨진 이름 고치기 | `%EA%B0%80.txt` | `가.txt` |

정규식, 폴더 이름 바꾸기, 찍은 날 · 사진 크기 · 가수 · 곡명 같은 파일 정보 넣기도 됩니다.

## 안전하게

- **바로 지우지 않습니다.** 보관 폴더로 옮기고, [되돌리기]로 원래 자리에 돌립니다. 바꾼 이름도 되돌립니다.
- 같은 이름이 있어도 덮어쓰지 않습니다.
- 조금이라도 다를 수 있는 파일은 보여 주기만 하고 자동으로 고르지 않습니다. 문장부호나 숫자 하나만 달라도 마찬가지입니다.
- 묶음마다 적어도 한 파일은 반드시 남습니다.
- 옮기기 직전에 파일이 검사한 때 그대로인지 다시 확인합니다.
- 인터넷을 쓰지 않습니다.

## 직접 빌드하기

Ubuntu 24.04에서 `g++-mingw-w64-x86-64-win32`를 설치하고 `sh build.sh`를 실행하면 `out/YamoonFileCleaner.exe`가 만들어집니다. 쓰인 공개 라이브러리는 [THIRD_PARTY_NOTICES.txt](dist/THIRD_PARTY_NOTICES.txt)에 있습니다.

## 라이선스와 출처 표시

[MIT License](LICENSE) — 누구나 무료로 사용 · 수정 · 재배포할 수 있습니다. 재배포하거나 고쳐서 배포할 때는 `LICENSE`의 **원작자(야문 짱)와 출처 주소**를 그대로 남겨 주세요.

## English

Yamoon File Cleaner is a portable duplicate finder and bulk renamer for Windows 10/11 (64-bit). It compares file contents rather than names: text of novels and documents regardless of encoding or line breaks, resized or re-saved photos, the contents of zip/rar/7z archives, and whole folders. Nothing is deleted outright; selected duplicates are moved to a holding folder and can be restored with one click. The bulk renamer previews every new name, chains several steps (replace, numbering, dates, regular expressions and more), never overwrites, and can be undone. The interface is in Korean. Released under the [MIT License](LICENSE); keep the copyright notice and source link when redistributing.

---

제작 · 야문 짱 & Claude (협동작)

### v2.4 화면 개선

- 중복 보기: 파일 완전 동일은 이름 무관, 해당 항목과 직접 비교 대상만 표시. 본문 비교 일치는 개별 판정으로 구분. 선택을 모두 해제하면 전체 결과로 복귀.
- 이름 변경: 목적별 작업 분류와 선택 범위 명시, 실행 전 미리보기 재확인 및 숨은 선택 범위 확인. 기존 계산 단계·조합 보존.

- v2.4 보완 빌드: 큰 파일 우선 추가. 유사 파일·최소 크기 안내 명확화, 검사 기준 변경 후 새 검사로 정리 범위 재확인.
