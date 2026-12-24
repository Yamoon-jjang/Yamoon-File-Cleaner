<div align="center">

# 야문 파일 정리기

**이름이 아니라 내용으로 찾는 중복 파일 정리기**

소설 · 사진 · 압축 · 문서 등 모든 파일의 중복을 찾아, 지우지 않고 안전하게 옮겨 주는 Windows 앱

<sub>A portable Windows app that finds duplicate files by content — novels, photos, archives and documents — and moves them safely with one-click undo. · <a href="#english">English</a></sub>

[![Release](https://img.shields.io/github/v/release/Yamoon-jjang/Yamoon-File-Cleaner?label=%EB%B0%B0%ED%8F%AC%EB%B3%B8&color=2f5aa8)](https://github.com/Yamoon-jjang/Yamoon-File-Cleaner/releases/latest)
![Platform](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D6)
[![License](https://img.shields.io/badge/License-MIT-green)](LICENSE)

</div>

<img src="docs/screenshots/m_list.png" alt="여러 폴더에 흩어진 소설, 사진, 압축의 중복을 찾은 화면" width="100%">

## 받아서 쓰기

1. [최신 배포본](https://github.com/Yamoon-jjang/Yamoon-File-Cleaner/releases/latest)에서 zip을 받아 압축을 풉니다. 설치는 없습니다.
2. `YamoonFileCleaner.exe`를 실행하고 폴더를 끌어다 놓습니다. 여러 개를 놓아도 됩니다.
3. [검사 시작]을 누르고, 골라진 파일을 확인한 뒤 [보관 폴더로 옮기기]를 누릅니다.

자세한 내용은 zip에 든 `사용 설명서.html`에 있습니다.

## 무엇을 찾나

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

## 안전하게

- **바로 지우지 않습니다.** 보관 폴더로 옮기고, [되돌리기]로 원래 자리에 돌립니다.
- 조금이라도 다를 수 있는 파일은 보여 주기만 하고 자동으로 고르지 않습니다. 문장부호나 숫자 하나만 달라도 마찬가지입니다.
- 묶음마다 적어도 한 파일은 반드시 남습니다.
- 옮기기 직전에 파일이 검사한 때 그대로인지 다시 확인합니다.
- 인터넷을 쓰지 않습니다.

## 직접 빌드하기

Ubuntu 24.04에서 `g++-mingw-w64-x86-64-win32`를 설치하고 `sh build.sh`를 실행하면 `out/YamoonFileCleaner.exe`가 만들어집니다. 쓰인 공개 라이브러리는 [THIRD_PARTY_NOTICES.txt](dist/THIRD_PARTY_NOTICES.txt)에 있습니다.

## 라이선스와 출처 표시

[MIT License](LICENSE) — 누구나 무료로 사용 · 수정 · 재배포할 수 있습니다. 재배포하거나 고쳐서 배포할 때는 `LICENSE`의 **원작자(야문 짱)와 출처 주소**를 그대로 남겨 주세요.

## English

Yamoon File Cleaner is a portable duplicate finder for Windows 10/11 (64-bit). It compares file contents rather than names: text of novels and documents regardless of encoding or line breaks, resized or re-saved photos, the contents of zip/rar/7z archives, and whole folders. Nothing is deleted outright; selected duplicates are moved to a holding folder and can be restored with one click. The interface is in Korean. Released under the [MIT License](LICENSE); keep the copyright notice and source link when redistributing.

---

제작 · 야문 짱 & Claude (협동작)
