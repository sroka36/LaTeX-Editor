# TeX 조판기 (네이티브 C++ 버전)

인터넷 없이 동작하는 Windows용 LaTeX 편집기입니다. C++ / Win32 API로 작성했고,
로컬 TeX Live(또는 MiKTeX)로 컴파일하며, PDF 미리보기는 TeX Live에 들어 있는 Ghostscript로 그립니다.

## 실행

`TeXJopan.exe`를 실행합니다. 작업 폴더는 다음 순서로 정해집니다.

1. 명령줄 인수: `TeXJopan.exe D:\논문` 또는 `TeXJopan.exe D:\논문\main.tex`
2. 마지막으로 연 폴더 (`%APPDATA%\TeXJopan\settings.ini`)
3. exe 옆의 `workspace` 폴더 (저장소에는 빈 폴더로 올라가 있습니다 — 사이드바의 + 버튼이나 Ctrl+N으로 새 문서를 만드세요)

파일 → 작업 폴더 열기(Ctrl+O)로 바꿀 수 있고, 폴더를 창에 끌어다 놓아도 됩니다.
파일(.tex, .bib, 그림 등)을 끌어다 놓으면 작업 폴더로 복사됩니다(아래 '파일 끌어다 놓기').

## 빌드

MinGW-w64 GCC가 필요합니다 (`winget install BrechtSanders.WinLibs.POSIX.UCRT`).

```
build.cmd
```

결과물은 정적 링크된 단일 실행 파일 `TeXJopan.exe`입니다 (런타임 DLL 불필요).

편집기 컴포넌트로 [Scintilla](https://www.scintilla.org/) 5.6.9와 Lexilla 5.5.5(LaTeX 구문 분석기만)를
`third_party\`에 소스로 포함합니다. 처음 빌드할 때 `build\libscintilla.a`로 한 번 컴파일되고,
이후에는 앱 소스만 다시 컴파일합니다. Scintilla를 다시 빌드하려면 `build\libscintilla.a`를 지우세요.

## 기능

- 하늘색 테마: 툴바·사이드바·탭·편집기·PDF 창·상태 표시줄·제목 표시줄(Windows 11)까지 한 팔레트(`src/theme.h`)
- 파일 트리: 폴더별 트리, 파일 종류별 아이콘, 컴파일 대상은 굵은 파란 글씨, 수정 중이면 ●,
  우클릭 메뉴(탭으로 열기·컴파일 대상으로 설정·\includegraphics로 넣기·경로 복사·탐색기에서 보기), + 버튼으로 새 파일
- 새 .tex 파일을 만들 때 '새 문서'(\documentclass 템플릿, 바로 컴파일 대상)와 '장 파일'(% !TEX root) 중에서 고름
- Scintilla 기반 편집기: LaTeX 구문 강조, 줄 번호, 한글 인라인 입력(조합 중인 글자를 본문에 바로 표시)
- 옛한글(첫가끝 자모) 음절 단위 커서: 화살표·Shift 선택·Delete·마우스 클릭이 자모 사이가 아니라 음절 경계로 움직임
  (방점 포함). Backspace는 자모 하나씩 지움
- VS Code식 문서 탭: 파일 목록에서 한 번 클릭하면 미리보기 탭(기울임체, 다음 파일로 대체됨),
  두 번 클릭하거나 내용을 고치면 고정 탭. 수정 중이면 ● 표시(마우스를 올리면 ×), 끌어서 순서 변경,
  가운데 클릭으로 닫기, 우클릭 메뉴(다른 탭 닫기·컴파일 대상으로 설정·경로 복사·탐색기에서 보기).
  탭마다 실행 취소 기록과 커서·스크롤 위치가 따로 유지되고, 다시 실행하면 열려 있던 탭이 복원됩니다.
- 접기: `\section`류와 `\begin…\end` 단위 (Alt+0 모두 접기, Alt+Shift+0 모두 펼치기)
- 컴파일 오류를 원고 줄 아래에 상자로 표시, 줄 번호 옆 표시 점, 물결 밑줄
- 괄호 짝 강조, 들여쓰기 안내선, 다중 커서(Ctrl+클릭), 사각형 선택(Alt+드래그), Ctrl+휠 글자 크기
- 자동 완성
  - `\명령`: 내장 약 450개 + 프로젝트의 `\newcommand` 정의(인자 수만큼 `{}`) + 문서에서 쓰는 명령
  - `\begin{` / `\end{`: 환경 약 80개 + `\newtheorem`·`\newenvironment`, `\end{`는 지금 열린 환경을 맨 위에
  - 인자: `\ref{}` 레이블, `\cite{}` .bib 키, `\usepackage{}`·`\documentclass{}`·`\bibliographystyle{}`
    (TeX Live에 설치된 전체 목록), `\input{}`·`\includegraphics{}`·`\bibliography{}` 작업 폴더 파일,
    설치된 글꼴, `\textcolor{}` 색 이름, `\usetheme{}`, `\usetikzlibrary{}` 등
  - 글꼴 인자는 TeX Live의 글꼴 명령 전체에서 완성됩니다: fontspec(`\setmainfont`, `\newfontfamily\이름{}` …),
    unicode-math(`\setmathfont`), mathspec(`\setmathsfont(Digits,Latin){}`), babel(`\babelfont{rm}{}` — 첫 인자는
    rm/sf/tt 목록), kotex(`\setmainhangulfont`, `\setmainhanjafont`, `\hangulfontspec` …), xeCJK·ctex(`\setCJKmainfont` …),
    luatexja·zxjatype(`\setmainjfont`, `\setjamainfont` …). 글꼴을 설치하거나 지우면 목록이 바로 갱신됩니다
  - Ctrl+Space: 일반 단어도 문서에 나온 단어로 완성
- 자세히 보기: 자동 완성 목록 옆에 고른 항목의 사용법·설명·예시·필요한 패키지를 보여 줍니다
  (목록이 열린 상태에서 Ctrl+Space로 숨기기/보이기). 원고의 명령이나 인자 위에 마우스를 잠시 올려도 같은 설명이 뜹니다.
  - 수학 기호는 실제 모양(≤, α …)을 크게, 프로젝트에서 정의한 명령·환경은 정의한 줄과 파일 위치를 보여 줍니다
  - `\ref{}` 레이블은 위치와 앞뒤 줄, `\cite{}` 키는 .bib의 제목·저자·연도·출처
  - 패키지·문서 클래스·참고문헌 스타일 설명, 글꼴은 그 글꼴로 쓴 견본, 색은 색 견본(`\definecolor`·`red!30` 포함),
    `\input{}`·`\includegraphics{}`는 파일이 있는지와 .tex 첫머리
- 찾기/바꾸기: 대소문자 구분, 단어 단위, 정규식(`\1` 같은 역참조로 바꾸기 가능)
- 자동 들여쓰기, Tab/Shift+Tab 들여쓰기, Ctrl+/ 주석 토글
- latexmk 컴파일 (XeLaTeX / LuaLaTeX / pdfLaTeX), 백그라운드 실행, 입력 멈추면 자동 컴파일
- 컴파일 대상은 지금 보고 있는 탭을 따라갑니다:
  `\documentclass`가 있는 .tex면 그 파일, 첫머리에 `% !TEX root = ../main.tex` 주석이 있으면 그 문서,
  .bib처럼 혼자 컴파일할 수 없는 파일이면 직전 대상. PDF 창과 문제 목록도 그 문서의 결과로 바뀝니다.
  파일 → 새 파일로 만든 장(chapter) 파일에는 `% !TEX root` 줄이 자동으로 들어갑니다.
- 로그 분석: 오류·경고·조판 알림(Overfull/Underfull box) 목록, 원고 줄 강조, 클릭하면 해당 줄로 이동
- PDF 미리보기: 확대/축소(Ctrl+휠), 폭 맞춤, 끌어서 이동, 다시 컴파일해도 위치 유지
- SyncTeX: PDF 더블클릭 → 원고 위치, Ctrl+J → PDF 위치 강조
- 개요(절 목록), 여러 파일 문서, 그림 추가(images/ 폴더로 복사)
- 파일 끌어다 놓기: 파일 목록의 폴더(또는 그 안의 파일) 위에 놓으면 그 폴더로 복사합니다. 다른 곳에 놓으면
  작업 폴더에 같은 이름의 파일이 하나 있을 때 그 파일을 덮어쓰고, 없으면 그림은 images/, 원고는 맨 위 폴더로 복사합니다
- 다른 프로그램에서 바뀐 파일 다시 불러오기: 작업 폴더를 지켜보다가 탐색기·다른 편집기 등에서 바뀐 파일을
  자동으로 다시 불러옵니다(커서·스크롤 유지, Ctrl+Z로 이전 내용 복구). 저장하지 않은 수정이 있는 파일이면 먼저 묻고,
  새로 생기거나 지워진 파일은 파일 목록에 바로 반영됩니다. 컴파일 결과가 쓰이는 `.build` 폴더는 무시합니다

## 단축키

| 키 | 동작 |
|---|---|
| Ctrl+Enter, F5 | 저장 후 컴파일 |
| Ctrl+S | 모두 저장 |
| Ctrl+W | 탭 닫기 |
| Ctrl+Tab / Ctrl+Shift+Tab | 다음 / 이전 탭 |
| Ctrl+J | 커서 위치를 PDF에서 보기 |
| Ctrl+B / Ctrl+I / Ctrl+M | `\textbf{}` / `\emph{}` / `$ $` |
| Ctrl+/ | 주석 토글 |
| Ctrl+Space | 자동 완성 (목록이 열려 있으면 설명 숨기기/보이기) |
| Ctrl+F, F3, Ctrl+H | 찾기, 다음 찾기, 바꾸기 |
| Alt+0 / Alt+Shift+0 | 모두 접기 / 모두 펼치기 |
| Ctrl+D | 현재 줄 복제 |
| Ctrl+= / Ctrl+- / Ctrl+0 | PDF 확대 / 축소 / 폭 맞춤 |
| F8 | 문제 패널 보이기/숨기기 |

## 소스 구성

```
src/main.cpp      메인 창, 메뉴, 레이아웃, 컴파일·SyncTeX 연동, 설정
src/editor.cpp    편집기 (Scintilla + Lexilla LaTeX 구문 분석기, 접기, 오류 표시, 자동 완성)
src/latexdocs.cpp 명령·환경·패키지 한국어 설명 데이터 (자세히 보기)
src/detailpopup.cpp 자세히 보기 창
src/tabbar.cpp    VS Code식 문서 탭 바
src/app.rc        매니페스트, 찾기/바꾸기 대화상자, 버전 정보
third_party/      Scintilla 5.6.9, Lexilla 5.5.5 소스
src/pdfview.cpp   PDF 뷰어 (Ghostscript 렌더링 스레드, GDI+ 표시, 캐시)
src/logparse.cpp  TeX 로그 분석
src/process.cpp   자식 프로세스 실행 (출력 캡처, 시간 초과 시 프로세스 트리 종료)
src/util.cpp      문자열·경로·UTF-8 파일 입출력
```

## 라이선스

이 프로젝트의 코드는 [MIT 라이선스](LICENSE)를 따릅니다.

`third_party/`에 포함된 [Scintilla](https://www.scintilla.org/)와 Lexilla는 Neil Hodgson의 저작물로,
각 폴더의 `License.txt`(Historical Permission Notice and Disclaimer)를 따릅니다.
