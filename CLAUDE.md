# 야문 파일 정리기 — 작업 안내 (Claude용)

- 구성과 뒤에 붙일 기능은 `개발 메모.txt`. 사용자는 자기 PC에서 빌드하지 않으며 빌드·릴리스는 `.github/workflows/build.yml`이 한다(main에 올리면 한 번 빌드 → 실제 윈도우 확인 → 릴리스).
- 가장 중요한 것: 같은 내용이 남지 않는 파일을 자동으로 고르면 안 된다. 애매하면 보여 주기만 한다.
- 고친 뒤: `tests/run_tests.py`(정해진 경우), `out/name_test.exe <빈 폴더>`(이름 변경·이동·복사), `tests/release/`(무작위·고장), `tests/check_windows.py`.
- 설명서 원본은 `docs/manual.html`(그림 자리는 {{이름}}), 배포본 `dist/사용 설명서.html`은 `python3 docs/make_manual.py`로 만든다. 설명서에 실은 이름 바꾸기 보기는 `tests/name_test.cpp`의 "설명서 …"가 확인한다.
- 버전: `src/main.cpp`의 kVersion, `src/app.rc` 네 곳, `dist/README.txt` 첫 줄, 설명서 제목, `.github/release-notes/v<버전>.md`.
- 커밋은 GitHub API로 만들어 Verified로 표시되게 한다. README.md에는 버전별 변경을 쓰지 않는다.
- 이름 변경 옵션을 고치면 `tests/option_walk.cpp`(모든 옵션 값의 결과를 표로)와 `tests/odd_names.cpp`(별난 이름)도 돌려 본다.
- 빌드 번호(BUILD_NO)는 GitHub Actions 실행 번호로 `build.sh`가 넣는다. 릴리스 설명 맨 아래에도 같은 번호가 저절로 붙는다. 같은 버전을 교체하면 이 번호로 구분한다.
