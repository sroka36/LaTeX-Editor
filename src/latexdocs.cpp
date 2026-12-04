#include "latexdocs.h"
#include <cstring>
#include <cwchar>

namespace {

struct Cmd {
    const wchar_t* name;
    const wchar_t* usage;
    const wchar_t* desc;
    const wchar_t* example;
    const wchar_t* pkg;
};

struct Sym {
    const wchar_t* name;
    const wchar_t* glyph;
    const wchar_t* desc;
    const wchar_t* pkg;
};

struct Named {
    const wchar_t* name;
    const wchar_t* desc;
};

// shared descriptions
const wchar_t* const kSize =
    L"글자 크기를 바꿉니다. 작은 것부터 \\tiny, \\scriptsize, \\footnotesize, \\small, \\normalsize, \\large, "
    L"\\Large, \\LARGE, \\huge, \\Huge 순입니다. { } 로 범위를 감싸 쓰거나 환경 안에서 씁니다.";
const wchar_t* const kFunc =
    L"수식에서 함수 이름을 똑바른 글꼴로 씁니다(그냥 sin이라고 쓰면 기울어진 s·i·n 세 변수로 조판됩니다).";
const wchar_t* const kTheorem =
    L"정리형 환경입니다. 프리앰블에서 \\newtheorem으로 먼저 정의해야 쓸 수 있습니다.";

const Cmd kCommands[] = {
    // ---- document structure
    {L"documentclass", LR"~(\documentclass[옵션]{클래스})~",
     L"문서의 종류(article, report, book, beamer 등)와 전체 옵션(글자 크기, 용지)을 정합니다. 문서 맨 처음에 한 번 씁니다.",
     LR"~(\documentclass[11pt,a4paper]{article})~", nullptr},
    {L"usepackage", LR"~(\usepackage[옵션]{패키지})~",
     L"패키지를 불러와 기능을 추가합니다. 프리앰블(\\begin{document} 앞)에 씁니다. 여러 개는 쉼표로 나눕니다.",
     LR"~(\usepackage{amsmath,graphicx})~", nullptr},
    {L"begin", LR"~(\begin{환경} … \end{환경})~", L"환경을 시작합니다. 같은 이름의 \\end{…}로 닫아야 합니다.",
     LR"~(\begin{itemize} … \end{itemize})~", nullptr},
    {L"end", LR"~(\end{환경})~", L"\\begin{…}으로 연 환경을 닫습니다.", LR"~(\end{itemize})~", nullptr},
    {L"part", LR"~(\part{제목})~", L"부(가장 큰 단위) 제목을 만듭니다.", LR"~(\part{기초})~", nullptr},
    {L"chapter", LR"~(\chapter{제목})~", L"장 제목을 만들고 번호를 붙입니다. report, book 클래스에서만 쓸 수 있습니다(article에는 없음).",
     LR"~(\chapter{서론})~", nullptr},
    {L"section", LR"~(\section{제목})~", L"절(1단계) 제목을 만들고 번호를 붙입니다. 차례에도 들어갑니다.",
     LR"~(\section{연구 방법})~", nullptr},
    {L"subsection", LR"~(\subsection{제목})~", L"소절(2단계) 제목을 만듭니다.", LR"~(\subsection{자료 수집})~", nullptr},
    {L"subsubsection", LR"~(\subsubsection{제목})~", L"3단계 제목을 만듭니다.", nullptr, nullptr},
    {L"paragraph", LR"~(\paragraph{제목})~", L"문단 제목(번호 없음, 굵게, 본문과 같은 줄)을 만듭니다.", nullptr, nullptr},
    {L"subparagraph", LR"~(\subparagraph{제목})~", L"가장 작은 단계의 문단 제목입니다.", nullptr, nullptr},
    {L"section*", LR"~(\section*{제목})~", L"번호 없는 절 제목입니다. 차례에도 나오지 않습니다.", LR"~(\section*{감사의 글})~", nullptr},
    {L"subsection*", LR"~(\subsection*{제목})~", L"번호 없는 소절 제목입니다.", nullptr, nullptr},
    {L"chapter*", LR"~(\chapter*{제목})~", L"번호 없는 장 제목입니다.", nullptr, nullptr},
    {L"appendix", LR"~(\appendix)~", L"이후의 장·절을 부록으로 보고 A, B, … 로 번호를 매깁니다.", nullptr, nullptr},
    {L"frontmatter", LR"~(\frontmatter)~", L"book 클래스의 앞부분(머리말·차례). 쪽 번호가 로마 숫자가 되고 장 번호가 없습니다.", nullptr, nullptr},
    {L"mainmatter", LR"~(\mainmatter)~", L"book 클래스의 본문 시작. 쪽 번호를 1부터 아라비아 숫자로 다시 시작합니다.", nullptr, nullptr},
    {L"backmatter", LR"~(\backmatter)~", L"book 클래스의 뒷부분(참고문헌·색인). 장 번호가 붙지 않습니다.", nullptr, nullptr},
    {L"tableofcontents", LR"~(\tableofcontents)~",
     L"차례를 넣습니다. 바른 차례가 나오려면 두 번 컴파일해야 하는데, latexmk가 자동으로 처리합니다.", nullptr, nullptr},
    {L"listoffigures", LR"~(\listoffigures)~", L"그림 차례를 넣습니다(\\caption을 모아 만듭니다).", nullptr, nullptr},
    {L"listoftables", LR"~(\listoftables)~", L"표 차례를 넣습니다.", nullptr, nullptr},
    {L"maketitle", LR"~(\maketitle)~", L"\\title, \\author, \\date로 정한 제목 영역을 출력합니다. \\begin{document} 다음에 씁니다.",
     nullptr, nullptr},
    {L"title", LR"~(\title{제목})~", L"문서 제목을 정합니다. 실제 출력은 \\maketitle에서 합니다.", LR"~(\title{LaTeX 입문})~", nullptr},
    {L"author", LR"~(\author{이름})~", L"저자를 정합니다. 여러 명은 \\and로 나눕니다.", LR"~(\author{홍길동 \and 김철수})~", nullptr},
    {L"date", LR"~(\date{날짜})~", L"날짜를 정합니다. \\date{}처럼 비우면 날짜를 출력하지 않습니다. 기본값은 \\today입니다.",
     LR"~(\date{\today})~", nullptr},
    {L"thanks", LR"~(\thanks{내용})~", L"\\title이나 \\author 안에서 각주 형태의 감사·소속 표시를 답니다.", nullptr, nullptr},
    {L"today", LR"~(\today)~", L"오늘 날짜를 출력합니다. kotex의 hangul 옵션을 쓰면 '2026년 12월 3일' 형식이 됩니다.", nullptr, nullptr},
    {L"input", LR"~(\input{파일})~", L"다른 .tex 파일의 내용을 그 자리에 그대로 끼워 넣습니다. 확장자 .tex는 생략할 수 있습니다.",
     LR"~(\input{chapters/intro})~", nullptr},
    {L"include", LR"~(\include{파일})~",
     L"파일을 새 쪽에서 시작해 끼워 넣습니다. \\includeonly와 함께 일부 장만 컴파일할 때 씁니다. \\include 안에서 다시 \\include는 못 합니다.",
     LR"~(\include{chapters/ch1})~", nullptr},
    {L"includeonly", LR"~(\includeonly{파일, …})~", L"\\include 중 여기 적은 파일만 컴파일합니다. 프리앰블에 씁니다.", nullptr, nullptr},
    // ---- references
    {L"label", LR"~(\label{이름})~", L"직전에 붙은 번호(절, 수식, 그림, 표)에 이름을 붙입니다. \\ref{이름}으로 참조합니다.",
     LR"~(\section{서론}\label{sec:intro})~", nullptr},
    {L"ref", LR"~(\ref{이름})~", L"\\label로 이름 붙인 번호를 출력합니다.", LR"~(그림~\ref{fig:result}을 보면)~", nullptr},
    {L"eqref", LR"~(\eqref{이름})~", L"수식 번호를 괄호와 함께 (1)처럼 출력합니다.", LR"~(식~\eqref{eq:energy})~", L"amsmath"},
    {L"pageref", LR"~(\pageref{이름})~", L"\\label이 있는 쪽 번호를 출력합니다.", LR"~(\pageref{tab:data}쪽)~", nullptr},
    {L"autoref", LR"~(\autoref{이름})~", L"참조 종류 이름까지 붙여 출력합니다(예: Figure 1).", nullptr, L"hyperref"},
    {L"cref", LR"~(\cref{이름})~", L"참조 종류를 자동으로 붙여 출력합니다(예: fig. 1). 여러 개도 됩니다.", LR"~(\cref{fig:a,fig:b})~",
     L"cleveref"},
    {L"Cref", LR"~(\Cref{이름})~", L"\\cref와 같되 문장 첫머리용으로 대문자로 시작합니다.", nullptr, L"cleveref"},
    {L"nameref", LR"~(\nameref{이름})~", L"번호 대신 절 제목 자체를 출력합니다.", nullptr, L"hyperref"},
    {L"footnote", LR"~(\footnote{내용})~", L"각주를 답니다. 번호가 자동으로 붙습니다.", LR"~(본문입니다.\footnote{보충 설명})~", nullptr},
    {L"footnotemark", LR"~(\footnotemark)~", L"각주 번호만 찍습니다. 내용은 \\footnotetext로 따로 씁니다(표 안 등).", nullptr, nullptr},
    {L"footnotetext", LR"~(\footnotetext{내용})~", L"\\footnotemark로 찍은 번호의 각주 내용을 씁니다.", nullptr, nullptr},
    {L"marginpar", LR"~(\marginpar{내용})~", L"바깥 여백에 짧은 메모를 넣습니다.", nullptr, nullptr},
    {L"caption", LR"~(\caption[짧은 설명]{설명})~",
     L"그림·표의 설명과 번호를 답니다. figure/table 환경 안에서 쓰고, \\label은 \\caption 뒤에 둡니다. [짧은 설명]은 그림 차례에 쓰입니다.",
     LR"~(\caption{실험 결과}\label{fig:result})~", nullptr},
    // ---- citations / bibliography
    {L"cite", LR"~(\cite{키})~", L"참고문헌을 인용합니다. 여러 개는 쉼표로 나눕니다.", LR"~(\cite{knuth1984,lamport1994})~", nullptr},
    {L"citep", LR"~(\citep{키})~", L"괄호 안 인용: (Knuth, 1984).", nullptr, L"natbib"},
    {L"citet", LR"~(\citet{키})~", L"본문형 인용: Knuth (1984).", nullptr, L"natbib"},
    {L"citeauthor", LR"~(\citeauthor{키})~", L"저자 이름만 출력합니다.", nullptr, L"natbib / biblatex"},
    {L"citeyear", LR"~(\citeyear{키})~", L"출판 연도만 출력합니다.", nullptr, L"natbib / biblatex"},
    {L"parencite", LR"~(\parencite{키})~", L"괄호 안 인용입니다.", nullptr, L"biblatex"},
    {L"textcite", LR"~(\textcite{키})~", L"본문형 인용(저자 (연도))입니다.", nullptr, L"biblatex"},
    {L"autocite", LR"~(\autocite{키})~", L"설정한 인용 방식(괄호·각주 등)에 맞춰 자동으로 인용합니다.", nullptr, L"biblatex"},
    {L"footcite", LR"~(\footcite{키})~", L"각주로 인용합니다.", nullptr, L"biblatex"},
    {L"nocite", LR"~(\nocite{키})~", L"본문에 인용 표시 없이 참고문헌 목록에만 넣습니다. \\nocite{*}는 .bib의 전부를 넣습니다.",
     LR"~(\nocite{*})~", nullptr},
    {L"bibliography", LR"~(\bibliography{파일})~", L"BibTeX 참고문헌 목록을 출력합니다. .bib 확장자는 빼고 씁니다.",
     LR"~(\bibliography{refs})~", nullptr},
    {L"bibliographystyle", LR"~(\bibliographystyle{스타일})~", L"BibTeX 참고문헌 모양(plain, unsrt, alpha …)을 정합니다.",
     LR"~(\bibliographystyle{plain})~", nullptr},
    {L"addbibresource", LR"~(\addbibresource{파일.bib})~", L"biblatex에서 쓸 .bib 파일을 지정합니다. 확장자까지 씁니다.",
     LR"~(\addbibresource{refs.bib})~", L"biblatex"},
    {L"printbibliography", LR"~(\printbibliography)~", L"biblatex 참고문헌 목록을 출력합니다.", nullptr, L"biblatex"},
    {L"url", LR"~(\url{주소})~", L"URL을 고정폭 글꼴로 출력하고, hyperref가 있으면 링크도 겁니다. 특수 문자를 그대로 써도 됩니다.",
     LR"~(\url{https://ctan.org})~", L"url 또는 hyperref"},
    {L"href", LR"~(\href{주소}{글})~", L"글에 링크를 겁니다.", LR"~(\href{https://ctan.org}{CTAN})~", L"hyperref"},
    {L"hypersetup", LR"~(\hypersetup{옵션})~", L"hyperref 설정(링크 색, PDF 정보 등)을 바꿉니다.",
     LR"~(\hypersetup{colorlinks=true, linkcolor=blue})~", L"hyperref"},
    // ---- definitions
    {L"newcommand", LR"~(\newcommand{\이름}[인자 수]{정의})~", L"새 명령을 정의합니다. 정의 안에서 인자는 #1, #2 … 로 씁니다.",
     LR"~(\newcommand{\vect}[1]{\mathbf{#1}})~", nullptr},
    {L"renewcommand", LR"~(\renewcommand{\이름}[인자 수]{정의})~", L"이미 있는 명령을 다시 정의합니다.",
     LR"~(\renewcommand{\arraystretch}{1.3})~", nullptr},
    {L"providecommand", LR"~(\providecommand{\이름}{정의})~", L"그 명령이 아직 없을 때만 정의합니다.", nullptr, nullptr},
    {L"newenvironment", LR"~(\newenvironment{이름}{시작 코드}{끝 코드})~", L"새 환경을 정의합니다.",
     LR"~(\newenvironment{note}{\begin{quote}\small}{\end{quote}})~", nullptr},
    {L"renewenvironment", LR"~(\renewenvironment{이름}{시작}{끝})~", L"이미 있는 환경을 다시 정의합니다.", nullptr, nullptr},
    {L"newtheorem", LR"~(\newtheorem{환경}{표시 이름}[번호 기준])~",
     L"정리·보조정리 같은 정리형 환경을 만듭니다. [번호 기준]에 section을 주면 1.1, 1.2 … 로 번호가 붙습니다.",
     LR"~(\newtheorem{theorem}{정리}[section])~", nullptr},
    {L"DeclareMathOperator", LR"~(\DeclareMathOperator{\이름}{표시})~",
     L"sin, log처럼 똑바른 글꼴로 쓰는 수식 연산자를 정의합니다. 프리앰블에 씁니다.", LR"~(\DeclareMathOperator{\tr}{tr})~",
     L"amsmath"},
    {L"setlength", LR"~(\setlength{\길이}{값})~", L"길이 변수의 값을 정합니다.", LR"~(\setlength{\parindent}{1em})~", nullptr},
    {L"addtolength", LR"~(\addtolength{\길이}{값})~", L"길이 변수에 값을 더합니다.", LR"~(\addtolength{\textwidth}{2cm})~", nullptr},
    {L"setcounter", LR"~(\setcounter{카운터}{값})~", L"카운터(번호) 값을 정합니다.", LR"~(\setcounter{page}{1})~", nullptr},
    {L"addtocounter", LR"~(\addtocounter{카운터}{값})~", L"카운터에 값을 더합니다.", nullptr, nullptr},
    {L"stepcounter", LR"~(\stepcounter{카운터})~", L"카운터를 1 늘립니다.", nullptr, nullptr},
    {L"newcounter", LR"~(\newcounter{이름})~", L"새 카운터를 만듭니다.", nullptr, nullptr},
    {L"definecolor", LR"~(\definecolor{이름}{모델}{값})~", L"새 색을 정의합니다. 모델은 RGB, rgb, HTML, cmyk, gray 등입니다.",
     LR"~(\definecolor{sky}{HTML}{2B8AD8})~", L"xcolor"},
    {L"graphicspath", LR"~(\graphicspath{{폴더/}})~", L"그림 파일을 찾을 폴더를 지정합니다. 중괄호가 두 겹인 점에 주의하세요.",
     LR"~(\graphicspath{{images/}})~", L"graphicx"},
    {L"geometry", LR"~(\geometry{옵션})~", L"용지 크기와 여백을 정합니다(\\usepackage[옵션]{geometry}로도 가능).",
     LR"~(\geometry{a4paper, margin=25mm})~", L"geometry"},
    {L"pagestyle", LR"~(\pagestyle{스타일})~", L"머리말·꼬리말 모양을 정합니다: plain(가운데 쪽 번호), empty(없음), headings, fancy(fancyhdr).",
     LR"~(\pagestyle{empty})~", nullptr},
    {L"thispagestyle", LR"~(\thispagestyle{스타일})~", L"현재 쪽에만 머리말·꼬리말 모양을 적용합니다.", LR"~(\thispagestyle{empty})~",
     nullptr},
    {L"pagenumbering", LR"~(\pagenumbering{형식})~", L"쪽 번호 형식(arabic, roman, Roman, alph, Alph)을 정하고 1부터 다시 셉니다.",
     LR"~(\pagenumbering{roman})~", nullptr},
    {L"linespread", LR"~(\linespread{배율})~", L"줄 간격 배율을 정합니다. 한글 문서는 1.3~1.6 정도가 읽기 좋습니다.",
     LR"~(\linespread{1.4})~", nullptr},
    // ---- text formatting
    {L"textbf", LR"~(\textbf{글})~", L"굵은 글씨로 씁니다.", LR"~(\textbf{중요})~", nullptr},
    {L"textit", LR"~(\textit{글})~", L"기울임(이탤릭)으로 씁니다. 한글 글꼴은 기울임꼴이 없으면 똑바로 나올 수 있습니다.", nullptr, nullptr},
    {L"textsl", LR"~(\textsl{글})~", L"비스듬한(slanted) 글꼴로 씁니다.", nullptr, nullptr},
    {L"textsc", LR"~(\textsc{글})~", L"작은 대문자(Small Caps)로 씁니다.", nullptr, nullptr},
    {L"texttt", LR"~(\texttt{글})~", L"고정폭(타자기) 글꼴로 씁니다. 코드나 파일 이름에 씁니다.", LR"~(\texttt{main.tex})~", nullptr},
    {L"textsf", LR"~(\textsf{글})~", L"고딕(산세리프) 글꼴로 씁니다.", nullptr, nullptr},
    {L"textrm", LR"~(\textrm{글})~", L"명조(세리프) 글꼴로 씁니다.", nullptr, nullptr},
    {L"textmd", LR"~(\textmd{글})~", L"보통 굵기로 씁니다(굵게를 해제).", nullptr, nullptr},
    {L"textup", LR"~(\textup{글})~", L"똑바른 글꼴로 씁니다(기울임 해제).", nullptr, nullptr},
    {L"textnormal", LR"~(\textnormal{글})~", L"문서 기본 글꼴로 씁니다.", nullptr, nullptr},
    {L"emph", LR"~(\emph{글})~", L"강조합니다. 보통은 기울임이 되고, 이미 기울어진 글 안에서는 똑바로 됩니다.", LR"~(\emph{반드시})~",
     nullptr},
    {L"underline", LR"~(\underline{글})~", L"밑줄을 긋습니다. 줄바꿈이 되지 않으므로 긴 글에는 ulem의 \\uline을 쓰세요. 수식에서도 쓸 수 있습니다.",
     nullptr, nullptr},
    {L"uline", LR"~(\uline{글})~", L"줄바꿈이 되는 밑줄을 긋습니다.", nullptr, L"ulem"},
    {L"sout", LR"~(\sout{글})~", L"취소선을 긋습니다.", nullptr, L"ulem"},
    {L"textsuperscript", LR"~(\textsuperscript{글})~", L"본문에서 위첨자를 씁니다.", LR"~(1\textsuperscript{st})~", nullptr},
    {L"textsubscript", LR"~(\textsubscript{글})~", L"본문에서 아래첨자를 씁니다.", nullptr, nullptr},
    {L"textcolor", LR"~(\textcolor{색}{글})~", L"글에 색을 입힙니다.", LR"~(\textcolor{red}{경고})~", L"xcolor"},
    {L"color", LR"~(\color{색})~", L"이후 글의 색을 바꿉니다. { } 로 범위를 감싸 쓰세요.", LR"~({\color{blue} 파란 글})~", L"xcolor"},
    {L"colorbox", LR"~(\colorbox{색}{글})~", L"배경색이 있는 상자에 글을 넣습니다.", LR"~(\colorbox{yellow}{강조})~", L"xcolor"},
    {L"fcolorbox", LR"~(\fcolorbox{테두리색}{배경색}{글})~", L"테두리와 배경색이 있는 상자에 글을 넣습니다.", nullptr, L"xcolor"},
    {L"mbox", LR"~(\mbox{글})~", L"줄바꿈되지 않는 상자에 넣습니다(단어가 둘로 나뉘지 않게 할 때).", nullptr, nullptr},
    {L"makebox", LR"~(\makebox[너비][정렬]{글})~", L"지정한 너비의 상자에 글을 넣습니다. 정렬은 l, c, r, s.", nullptr, nullptr},
    {L"fbox", LR"~(\fbox{글})~", L"테두리 상자에 넣습니다.", LR"~(\fbox{상자})~", nullptr},
    {L"framebox", LR"~(\framebox[너비][정렬]{글})~", L"너비를 정한 테두리 상자에 넣습니다.", nullptr, nullptr},
    {L"parbox", LR"~(\parbox{너비}{글})~", L"지정한 너비의 문단 상자를 만듭니다(줄바꿈 가능).", LR"~(\parbox{5cm}{긴 설명 …})~", nullptr},
    {L"raisebox", LR"~(\raisebox{높이}{글})~", L"글을 위(양수)나 아래(음수)로 옮깁니다.", LR"~(\raisebox{2pt}{위로})~", nullptr},
    {L"rotatebox", LR"~(\rotatebox{각도}{내용})~", L"내용을 반시계 방향으로 회전합니다.", LR"~(\rotatebox{90}{세로 글})~", L"graphicx"},
    {L"scalebox", LR"~(\scalebox{배율}{내용})~", L"내용을 확대·축소합니다.", LR"~(\scalebox{1.5}{크게})~", L"graphicx"},
    {L"resizebox", LR"~(\resizebox{너비}{높이}{내용})~", L"내용을 지정한 크기로 맞춥니다. 한쪽에 !를 쓰면 비율을 유지합니다.",
     LR"~(\resizebox{\linewidth}{!}{\begin{tabular}…})~", L"graphicx"},
    {L"phantom", LR"~(\phantom{내용})~", L"보이지 않지만 내용만큼 자리를 차지합니다(정렬 맞출 때).", nullptr, nullptr},
    {L"hphantom", LR"~(\hphantom{내용})~", L"보이지 않게 가로 폭만큼 자리를 차지합니다.", nullptr, nullptr},
    {L"vphantom", LR"~(\vphantom{내용})~", L"보이지 않게 높이만큼 자리를 차지합니다.", nullptr, nullptr},
    {L"bfseries", LR"~({\bfseries 글})~", L"이후 글을 굵게 합니다(선언형). { } 나 환경 안에서 씁니다.", nullptr, nullptr},
    {L"itshape", LR"~({\itshape 글})~", L"이후 글을 기울임으로 합니다(선언형).", nullptr, nullptr},
    {L"slshape", LR"~({\slshape 글})~", L"이후 글을 비스듬하게 합니다(선언형).", nullptr, nullptr},
    {L"scshape", LR"~({\scshape 글})~", L"이후 글을 작은 대문자로 합니다(선언형).", nullptr, nullptr},
    {L"ttfamily", LR"~({\ttfamily 글})~", L"이후 글을 고정폭 글꼴로 합니다(선언형).", nullptr, nullptr},
    {L"sffamily", LR"~({\sffamily 글})~", L"이후 글을 고딕(산세리프) 글꼴로 합니다(선언형).", nullptr, nullptr},
    {L"rmfamily", LR"~({\rmfamily 글})~", L"이후 글을 명조(세리프) 글꼴로 합니다(선언형).", nullptr, nullptr},
    {L"mdseries", LR"~({\mdseries 글})~", L"이후 글을 보통 굵기로 합니다(선언형).", nullptr, nullptr},
    {L"upshape", LR"~({\upshape 글})~", L"이후 글을 똑바르게 합니다(선언형).", nullptr, nullptr},
    {L"normalfont", LR"~(\normalfont)~", L"글꼴을 문서 기본값으로 되돌립니다.", nullptr, nullptr},
    {L"tiny", LR"~({\tiny 글})~", kSize, nullptr, nullptr},
    {L"scriptsize", LR"~({\scriptsize 글})~", kSize, nullptr, nullptr},
    {L"footnotesize", LR"~({\footnotesize 글})~", kSize, nullptr, nullptr},
    {L"small", LR"~({\small 글})~", kSize, nullptr, nullptr},
    {L"normalsize", LR"~({\normalsize 글})~", kSize, nullptr, nullptr},
    {L"large", LR"~({\large 글})~", kSize, nullptr, nullptr},
    {L"Large", LR"~({\Large 글})~", kSize, nullptr, nullptr},
    {L"LARGE", LR"~({\LARGE 글})~", kSize, nullptr, nullptr},
    {L"huge", LR"~({\huge 글})~", kSize, nullptr, nullptr},
    {L"Huge", LR"~({\Huge 글})~", kSize, nullptr, nullptr},
    {L"fontsize", LR"~(\fontsize{크기}{줄간격}\selectfont)~", L"글자 크기와 줄 간격을 직접 정합니다. 뒤에 \\selectfont가 필요합니다.",
     LR"~({\fontsize{14pt}{20pt}\selectfont 제목})~", nullptr},
    {L"selectfont", LR"~(\selectfont)~", L"\\fontsize 등으로 바꾼 글꼴 설정을 실제로 적용합니다.", nullptr, nullptr},
    {L"LaTeX", LR"~(\LaTeX)~", L"LaTeX 로고를 출력합니다. 뒤에 공백을 넣으려면 \\LaTeX{}처럼 씁니다.", nullptr, nullptr},
    {L"TeX", LR"~(\TeX)~", L"TeX 로고를 출력합니다.", nullptr, nullptr},
    {L"LaTeXe", LR"~(\LaTeXe)~", L"LaTeX2ε 로고를 출력합니다.", nullptr, nullptr},
    {L"ldots", LR"~(\ldots)~", L"말줄임표(…)를 출력합니다. 본문과 수식 모두 됩니다.", nullptr, nullptr},
    {L"dots", LR"~(\dots)~", L"말줄임표. 수식에서는 앞뒤에 맞춰 높이를 고릅니다(amsmath).", nullptr, nullptr},
    {L"textbackslash", LR"~(\textbackslash)~", L"역슬래시(\\) 문자를 출력합니다.", nullptr, nullptr},
    {L"textasciitilde", LR"~(\textasciitilde)~", L"물결(~) 문자를 출력합니다. 그냥 ~는 줄바꿈 안 되는 공백입니다.", nullptr, nullptr},
    {L"textbullet", LR"~(\textbullet)~", L"가운데 점(•)을 출력합니다.", nullptr, nullptr},
    {L"textendash", LR"~(\textendash)~", L"짧은 줄표(–)입니다. 범위(1–10)에 씁니다. -- 로도 입력됩니다.", nullptr, nullptr},
    {L"textemdash", LR"~(\textemdash)~", L"긴 줄표(—)입니다. --- 로도 입력됩니다.", nullptr, nullptr},
    {L"textdegree", LR"~(\textdegree)~", L"도 기호(°)를 출력합니다.", nullptr, L"textcomp (최신 LaTeX는 기본)"},
    {L"copyright", LR"~(\copyright)~", L"저작권 기호(©)를 출력합니다.", nullptr, nullptr},
    {L"S", LR"~(\S)~", L"절 기호(§)를 출력합니다.", nullptr, nullptr},
    {L"P", LR"~(\P)~", L"문단 기호(¶)를 출력합니다.", nullptr, nullptr},
    {L"dag", LR"~(\dag)~", L"단검표(†)를 출력합니다.", nullptr, nullptr},
    {L"ddag", LR"~(\ddag)~", L"이중 단검표(‡)를 출력합니다.", nullptr, nullptr},
    // ---- layout
    {L"newpage", LR"~(\newpage)~", L"쪽을 나눕니다.", nullptr, nullptr},
    {L"clearpage", LR"~(\clearpage)~", L"쪽을 나누고, 아직 배치되지 않은 그림·표를 모두 먼저 출력합니다.", nullptr, nullptr},
    {L"cleardoublepage", LR"~(\cleardoublepage)~", L"다음 홀수(오른쪽) 쪽에서 시작합니다(양면 문서).", nullptr, nullptr},
    {L"pagebreak", LR"~(\pagebreak)~", L"쪽을 나누되 그 쪽의 위아래를 맞춰 늘립니다.", nullptr, nullptr},
    {L"nopagebreak", LR"~(\nopagebreak)~", L"이 자리에서 쪽이 나뉘지 않게 합니다.", nullptr, nullptr},
    {L"linebreak", LR"~(\linebreak)~", L"줄을 나누되 그 줄을 양쪽 정렬로 늘립니다.", nullptr, nullptr},
    {L"newline", LR"~(\newline)~", L"줄을 바꿉니다(\\\\와 같음). 문단은 나누지 않습니다.", nullptr, nullptr},
    {L"noindent", LR"~(\noindent)~", L"이 문단의 첫 줄 들여쓰기를 없앱니다.", nullptr, nullptr},
    {L"indent", LR"~(\indent)~", L"문단 들여쓰기만큼 띄웁니다.", nullptr, nullptr},
    {L"par", LR"~(\par)~", L"문단을 끝냅니다(빈 줄과 같음).", nullptr, nullptr},
    {L"smallskip", LR"~(\smallskip)~", L"작은 세로 간격을 넣습니다.", nullptr, nullptr},
    {L"medskip", LR"~(\medskip)~", L"중간 세로 간격을 넣습니다.", nullptr, nullptr},
    {L"bigskip", LR"~(\bigskip)~", L"큰 세로 간격을 넣습니다.", nullptr, nullptr},
    {L"vspace", LR"~(\vspace{길이})~", L"세로 간격을 넣습니다. 음수면 줄어듭니다. 쪽 맨 위에서는 무시됩니다(\\vspace*는 유지).",
     LR"~(\vspace{1cm})~", nullptr},
    {L"vspace*", LR"~(\vspace*{길이})~", L"쪽 맨 위에서도 사라지지 않는 세로 간격입니다.", nullptr, nullptr},
    {L"hspace", LR"~(\hspace{길이})~", L"가로 간격을 넣습니다. 줄 처음에서는 무시됩니다(\\hspace*는 유지).", LR"~(\hspace{2em})~",
     nullptr},
    {L"hspace*", LR"~(\hspace*{길이})~", L"줄 처음에서도 사라지지 않는 가로 간격입니다.", nullptr, nullptr},
    {L"vfill", LR"~(\vfill)~", L"남은 세로 공간을 채웁니다(아래로 밀기).", nullptr, nullptr},
    {L"hfill", LR"~(\hfill)~", L"남은 가로 공간을 채웁니다(오른쪽 정렬, 양끝 배치).", LR"~(왼쪽 \hfill 오른쪽)~", nullptr},
    {L"dotfill", LR"~(\dotfill)~", L"남은 가로 공간을 점선으로 채웁니다.", nullptr, nullptr},
    {L"hrulefill", LR"~(\hrulefill)~", L"남은 가로 공간을 선으로 채웁니다.", nullptr, nullptr},
    {L"rule", LR"~(\rule{너비}{두께})~", L"검은 막대(선)를 그립니다.", LR"~(\rule{\linewidth}{0.4pt})~", nullptr},
    {L"centering", LR"~(\centering)~", L"이후 내용을 가운데 정렬합니다. figure/table 안에서 주로 씁니다.", nullptr, nullptr},
    {L"raggedright", LR"~(\raggedright)~", L"이후 내용을 왼쪽 정렬합니다(오른쪽 들쭉날쭉).", nullptr, nullptr},
    {L"raggedleft", LR"~(\raggedleft)~", L"이후 내용을 오른쪽 정렬합니다.", nullptr, nullptr},
    {L"item", LR"~(\item 내용   또는   \item[기호] 내용)~", L"목록(itemize, enumerate, description)의 항목입니다. [ ]로 기호를 직접 정할 수 있습니다.",
     LR"~(\item 첫 번째 항목)~", nullptr},
    {L"includegraphics", LR"~(\includegraphics[옵션]{파일})~",
     L"그림을 넣습니다. 옵션: width=, height=, scale=, angle=, page=(PDF). PNG, JPG, PDF를 쓸 수 있습니다.",
     LR"~(\includegraphics[width=0.8\linewidth]{images/fig1.png})~", L"graphicx"},
    {L"textwidth", LR"~(\textwidth)~", L"본문 영역의 폭(길이)입니다. 그림 폭을 정할 때 0.8\\textwidth처럼 씁니다.", nullptr, nullptr},
    {L"linewidth", LR"~(\linewidth)~", L"현재 줄의 폭입니다. minipage나 목록 안에서는 줄어든 폭이 됩니다(그림 폭에 권장).", nullptr, nullptr},
    {L"textheight", LR"~(\textheight)~", L"본문 영역의 높이입니다.", nullptr, nullptr},
    {L"columnwidth", LR"~(\columnwidth)~", L"단의 폭입니다(2단 문서에서 한 단).", nullptr, nullptr},
    {L"paperwidth", LR"~(\paperwidth)~", L"용지 폭입니다.", nullptr, nullptr},
    {L"paperheight", LR"~(\paperheight)~", L"용지 높이입니다.", nullptr, nullptr},
    {L"baselineskip", LR"~(\baselineskip)~", L"줄과 줄 사이 기준 간격(길이)입니다.", nullptr, nullptr},
    {L"parindent", LR"~(\parindent)~", L"문단 첫 줄 들여쓰기 길이입니다. \\setlength{\\parindent}{0pt}면 들여쓰기가 없어집니다.", nullptr,
     nullptr},
    {L"parskip", LR"~(\parskip)~", L"문단 사이 세로 간격(길이)입니다.", nullptr, nullptr},
    {L"tabcolsep", LR"~(\tabcolsep)~", L"표의 열 사이 간격(길이)입니다.", nullptr, nullptr},
    {L"arraystretch", LR"~(\renewcommand{\arraystretch}{배율})~", L"표의 행 높이 배율입니다. 1.2~1.5로 늘리면 표가 덜 빽빽합니다.", nullptr,
     nullptr},
    // ---- tables
    {L"hline", LR"~(\hline)~", L"표 전체 폭의 가로선입니다.", nullptr, nullptr},
    {L"cline", LR"~(\cline{i-j})~", L"i열부터 j열까지만 가로선을 긋습니다.", LR"~(\cline{2-3})~", nullptr},
    {L"toprule", LR"~(\toprule)~", L"표 맨 위의 굵은 선입니다.", nullptr, L"booktabs"},
    {L"midrule", LR"~(\midrule)~", L"표 제목 행과 본문 사이의 선입니다.", nullptr, L"booktabs"},
    {L"bottomrule", LR"~(\bottomrule)~", L"표 맨 아래의 굵은 선입니다.", nullptr, L"booktabs"},
    {L"cmidrule", LR"~(\cmidrule(lr){i-j})~", L"일부 열에만 긋는 가는 선입니다. (lr)은 양끝을 조금 줄입니다.", LR"~(\cmidrule(lr){2-3})~",
     L"booktabs"},
    {L"addlinespace", LR"~(\addlinespace)~", L"표 행 사이에 약간의 간격을 넣습니다.", nullptr, L"booktabs"},
    {L"multicolumn", LR"~(\multicolumn{열 수}{정렬}{내용})~", L"여러 열을 하나로 합칩니다.", LR"~(\multicolumn{2}{c}{합계})~", nullptr},
    {L"multirow", LR"~(\multirow{행 수}{너비}{내용})~", L"여러 행을 하나로 합칩니다. 너비에 *를 쓰면 자연 폭입니다.",
     LR"~(\multirow{2}{*}{이름})~", L"multirow"},
    {L"makecell", LR"~(\makecell{줄1 \\ 줄2})~", L"표 칸 안에서 줄을 바꿉니다.", nullptr, L"makecell"},
    {L"rowcolor", LR"~(\rowcolor{색})~", L"표의 한 행에 배경색을 칠합니다(행 맨 앞에 씀).", nullptr, L"xcolor (table 옵션)"},
    {L"cellcolor", LR"~(\cellcolor{색})~", L"표의 한 칸에 배경색을 칠합니다.", nullptr, L"xcolor (table 옵션)"},
    // ---- math structures
    {L"frac", LR"~(\frac{분자}{분모})~", L"분수를 만듭니다.", LR"~($\frac{1}{2}$)~", nullptr},
    {L"dfrac", LR"~(\dfrac{분자}{분모})~", L"본문 안에서도 크게(디스플레이 크기로) 그리는 분수입니다.", nullptr, L"amsmath"},
    {L"tfrac", LR"~(\tfrac{분자}{분모})~", L"작게(본문 크기로) 그리는 분수입니다.", nullptr, L"amsmath"},
    {L"cfrac", LR"~(\cfrac{분자}{분모})~", L"연분수용 분수입니다.", nullptr, L"amsmath"},
    {L"sqrt", LR"~(\sqrt{x}   \sqrt[n]{x})~", L"제곱근을 씁니다. [n]을 주면 n제곱근입니다.", LR"~($\sqrt{2}$, $\sqrt[3]{8}$)~", nullptr},
    {L"binom", LR"~(\binom{n}{k})~", L"이항계수를 씁니다.", nullptr, L"amsmath"},
    {L"dbinom", LR"~(\dbinom{n}{k})~", L"크게 그리는 이항계수입니다.", nullptr, L"amsmath"},
    {L"sum", LR"~(\sum_{아래}^{위})~", L"합 기호(∑)입니다.", LR"~(\sum_{i=1}^{n} a_i)~", nullptr},
    {L"prod", LR"~(\prod_{아래}^{위})~", L"곱 기호(∏)입니다.", nullptr, nullptr},
    {L"coprod", LR"~(\coprod)~", L"쌍대곱 기호(∐)입니다.", nullptr, nullptr},
    {L"int", LR"~(\int_{a}^{b})~", L"적분 기호(∫)입니다. 미분소 앞에는 \\,으로 조금 띄우면 보기 좋습니다.",
     LR"~(\int_{0}^{1} x^2 \,dx)~", nullptr},
    {L"iint", LR"~(\iint)~", L"이중 적분(∬)입니다.", nullptr, L"amsmath"},
    {L"iiint", LR"~(\iiint)~", L"삼중 적분(∭)입니다.", nullptr, L"amsmath"},
    {L"oint", LR"~(\oint)~", L"선적분(∮)입니다.", nullptr, nullptr},
    {L"lim", LR"~(\lim_{x \to a})~", L"극한입니다.", LR"~(\lim_{x \to 0} \frac{\sin x}{x} = 1)~", nullptr},
    {L"limsup", LR"~(\limsup)~", kFunc, nullptr, nullptr},
    {L"liminf", LR"~(\liminf)~", kFunc, nullptr, nullptr},
    {L"sup", LR"~(\sup)~", kFunc, nullptr, nullptr},
    {L"inf", LR"~(\inf)~", kFunc, nullptr, nullptr},
    {L"max", LR"~(\max)~", kFunc, nullptr, nullptr},
    {L"min", LR"~(\min)~", kFunc, nullptr, nullptr},
    {L"arg", LR"~(\arg)~", kFunc, nullptr, nullptr},
    {L"det", LR"~(\det)~", kFunc, nullptr, nullptr},
    {L"exp", LR"~(\exp)~", kFunc, nullptr, nullptr},
    {L"log", LR"~(\log)~", kFunc, LR"~($\log_2 n$)~", nullptr},
    {L"ln", LR"~(\ln)~", kFunc, nullptr, nullptr},
    {L"lg", LR"~(\lg)~", kFunc, nullptr, nullptr},
    {L"sin", LR"~(\sin)~", kFunc, LR"~($\sin^2 x + \cos^2 x = 1$)~", nullptr},
    {L"cos", LR"~(\cos)~", kFunc, nullptr, nullptr},
    {L"tan", LR"~(\tan)~", kFunc, nullptr, nullptr},
    {L"sec", LR"~(\sec)~", kFunc, nullptr, nullptr},
    {L"csc", LR"~(\csc)~", kFunc, nullptr, nullptr},
    {L"cot", LR"~(\cot)~", kFunc, nullptr, nullptr},
    {L"arcsin", LR"~(\arcsin)~", kFunc, nullptr, nullptr},
    {L"arccos", LR"~(\arccos)~", kFunc, nullptr, nullptr},
    {L"arctan", LR"~(\arctan)~", kFunc, nullptr, nullptr},
    {L"sinh", LR"~(\sinh)~", kFunc, nullptr, nullptr},
    {L"cosh", LR"~(\cosh)~", kFunc, nullptr, nullptr},
    {L"tanh", LR"~(\tanh)~", kFunc, nullptr, nullptr},
    {L"gcd", LR"~(\gcd)~", kFunc, nullptr, nullptr},
    {L"deg", LR"~(\deg)~", kFunc, nullptr, nullptr},
    {L"dim", LR"~(\dim)~", kFunc, nullptr, nullptr},
    {L"ker", LR"~(\ker)~", kFunc, nullptr, nullptr},
    {L"Pr", LR"~(\Pr)~", kFunc, nullptr, nullptr},
    {L"bmod", LR"~(a \bmod b)~", L"나머지 연산 mod를 이항 연산자로 씁니다.", nullptr, nullptr},
    {L"pmod", LR"~(\pmod{n})~", L"합동식의 (mod n)을 씁니다.", LR"~(a \equiv b \pmod{n})~", nullptr},
    {L"overline", LR"~(\overline{식})~", L"식 위에 가로줄을 긋습니다(켤레, 평균 등).", LR"~($\overline{z}$)~", nullptr},
    {L"overbrace", LR"~(\overbrace{식}^{설명})~", L"식 위에 중괄호를 달고 설명을 붙입니다.", nullptr, nullptr},
    {L"underbrace", LR"~(\underbrace{식}_{설명})~", L"식 아래에 중괄호를 달고 설명을 붙입니다.",
     LR"~(\underbrace{a+\dots+a}_{n\text{개}})~", nullptr},
    {L"overset", LR"~(\overset{위}{기호})~", L"기호 위에 다른 기호를 얹습니다.", LR"~(\overset{\text{def}}{=})~", L"amsmath"},
    {L"underset", LR"~(\underset{아래}{기호})~", L"기호 아래에 다른 기호를 붙입니다.", nullptr, L"amsmath"},
    {L"stackrel", LR"~(\stackrel{위}{관계})~", L"관계 기호 위에 기호를 얹습니다(오래된 방식, \\overset 권장).", nullptr, nullptr},
    {L"xrightarrow", LR"~(\xrightarrow[아래]{위})~", L"글자 길이만큼 늘어나는 오른쪽 화살표입니다.", LR"~(A \xrightarrow{f} B)~",
     L"amsmath"},
    {L"xleftarrow", LR"~(\xleftarrow[아래]{위})~", L"글자 길이만큼 늘어나는 왼쪽 화살표입니다.", nullptr, L"amsmath"},
    {L"hat", LR"~(\hat{x})~", L"모자 악센트(x̂)입니다.", nullptr, nullptr},
    {L"widehat", LR"~(\widehat{xy})~", L"여러 글자에 걸친 넓은 모자 악센트입니다.", nullptr, nullptr},
    {L"tilde", LR"~(\tilde{x})~", L"물결 악센트(x̃)입니다.", nullptr, nullptr},
    {L"widetilde", LR"~(\widetilde{xy})~", L"여러 글자에 걸친 넓은 물결 악센트입니다.", nullptr, nullptr},
    {L"bar", LR"~(\bar{x})~", L"짧은 윗줄 악센트(x̄)입니다. 여러 글자는 \\overline을 쓰세요.", nullptr, nullptr},
    {L"vec", LR"~(\vec{v})~", L"벡터 화살표 악센트(v⃗)입니다.", nullptr, nullptr},
    {L"dot", LR"~(\dot{x})~", L"점 악센트(ẋ, 시간 미분)입니다.", nullptr, nullptr},
    {L"ddot", LR"~(\ddot{x})~", L"두 점 악센트(ẍ, 2계 미분)입니다.", nullptr, nullptr},
    {L"check", LR"~(\check{x})~", L"체크 악센트(x̌)입니다.", nullptr, nullptr},
    {L"breve", LR"~(\breve{x})~", L"브레브 악센트(x̆)입니다.", nullptr, nullptr},
    {L"acute", LR"~(\acute{x})~", L"양음 악센트(x́)입니다.", nullptr, nullptr},
    {L"grave", LR"~(\grave{x})~", L"억음 악센트(x̀)입니다.", nullptr, nullptr},
    {L"mathbb", LR"~(\mathbb{R})~", L"칠판 굵은 글씨(ℝ, ℕ, ℤ, ℚ, ℂ)입니다. 대문자만 됩니다.", LR"~($x \in \mathbb{R}$)~", L"amssymb"},
    {L"mathbf", LR"~(\mathbf{x})~", L"수식에서 굵은 똑바른 글자입니다(벡터·행렬). 그리스 문자는 \\boldsymbol을 쓰세요.", nullptr, nullptr},
    {L"mathrm", LR"~(\mathrm{d})~", L"수식에서 똑바른 글자입니다(단위, 미분소 d 등).", LR"~(\,\mathrm{d}x)~", nullptr},
    {L"mathit", LR"~(\mathit{text})~", L"수식에서 기울인 글자(여러 글자 이름)입니다.", nullptr, nullptr},
    {L"mathsf", LR"~(\mathsf{A})~", L"수식에서 고딕(산세리프) 글자입니다.", nullptr, nullptr},
    {L"mathtt", LR"~(\mathtt{x})~", L"수식에서 고정폭 글자입니다.", nullptr, nullptr},
    {L"mathcal", LR"~(\mathcal{A})~", L"필기체 대문자(𝒜, ℬ)입니다.", nullptr, nullptr},
    {L"mathfrak", LR"~(\mathfrak{g})~", L"프락투어 글자(𝔤, 𝔄)입니다.", nullptr, L"amssymb"},
    {L"mathscr", LR"~(\mathscr{L})~", L"스크립트 대문자(ℒ)입니다.", nullptr, L"mathrsfs"},
    {L"boldsymbol", LR"~(\boldsymbol{\alpha})~", L"그리스 문자나 기호까지 굵게 합니다.", nullptr, L"amsmath"},
    {L"bm", LR"~(\bm{\alpha})~", L"수식 기호를 굵게 합니다(\\boldsymbol보다 결과가 좋음).", nullptr, L"bm"},
    {L"text", LR"~(\text{글})~", L"수식 안에 일반 글을 씁니다. 한글도 됩니다.", LR"~($x > 0 \text{일 때}$)~", L"amsmath"},
    {L"operatorname", LR"~(\operatorname{이름})~", L"그 자리에서만 쓰는 연산자 이름을 똑바른 글꼴로 씁니다.",
     LR"~(\operatorname{rank} A)~", L"amsmath"},
    {L"left", LR"~(\left( … \right))~", L"안의 내용 크기에 맞춰 괄호 크기를 자동으로 키웁니다. 반드시 \\right와 짝을 맞춥니다(한쪽만이면 \\left.).",
     LR"~(\left( \frac{a}{b} \right))~", nullptr},
    {L"right", LR"~(\right))~", L"\\left와 짝이 되는 닫는 괄호입니다.", nullptr, nullptr},
    {L"big", LR"~(\big( … \big))~", L"괄호를 한 단계 크게 합니다. 크기 순서: \\big < \\Big < \\bigg < \\Bigg.", nullptr, nullptr},
    {L"Big", LR"~(\Big()~", L"괄호를 두 단계 크게 합니다.", nullptr, nullptr},
    {L"bigg", LR"~(\bigg()~", L"괄호를 세 단계 크게 합니다.", nullptr, nullptr},
    {L"Bigg", LR"~(\Bigg()~", L"괄호를 네 단계 크게 합니다.", nullptr, nullptr},
    {L"bigl", LR"~(\bigl( … \bigr))~", L"여는 괄호로 쓰는 \\big입니다(간격이 바르게 잡힘).", nullptr, nullptr},
    {L"bigr", LR"~(\bigr))~", L"닫는 괄호로 쓰는 \\big입니다.", nullptr, nullptr},
    {L"displaystyle", LR"~(\displaystyle)~", L"본문 수식을 디스플레이(큰) 크기로 그립니다. 분수·합이 커집니다.", nullptr, nullptr},
    {L"textstyle", LR"~(\textstyle)~", L"수식을 본문 크기로 그립니다.", nullptr, nullptr},
    {L"scriptstyle", LR"~(\scriptstyle)~", L"수식을 첨자 크기로 그립니다.", nullptr, nullptr},
    {L"limits", LR"~(\sum\limits_{i}^{n})~", L"첨자를 기호의 위아래에 붙입니다.", nullptr, nullptr},
    {L"nolimits", LR"~(\int\nolimits_{a}^{b})~", L"첨자를 기호의 오른쪽에 붙입니다.", nullptr, nullptr},
    {L"tag", LR"~(\tag{표시})~", L"수식 번호 대신 원하는 표시를 붙입니다.", LR"~(\tag{$\ast$})~", L"amsmath"},
    {L"notag", LR"~(\notag)~", L"align 등에서 이 줄에 번호를 붙이지 않습니다.", nullptr, L"amsmath"},
    {L"nonumber", LR"~(\nonumber)~", L"이 줄에 수식 번호를 붙이지 않습니다.", nullptr, nullptr},
    {L"intertext", LR"~(\intertext{글})~", L"align 정렬을 유지한 채 줄 사이에 일반 문장을 넣습니다.", nullptr, L"amsmath"},
    {L"substack", LR"~(\substack{조건1 \\ 조건2})~", L"합 기호 등의 첨자를 여러 줄로 씁니다.", LR"~(\sum_{\substack{i<n \\ j<m}})~",
     L"amsmath"},
    {L"quad", LR"~(\quad)~", L"1em(글자 하나 폭) 가로 간격입니다.", nullptr, nullptr},
    {L"qquad", LR"~(\qquad)~", L"2em 가로 간격입니다.", nullptr, nullptr},
    {L"enspace", LR"~(\enspace)~", L"0.5em 가로 간격입니다.", nullptr, nullptr},
    // ---- fonts (kotex / fontspec)
    {L"setmainhangulfont", LR"~(\setmainhangulfont{글꼴}[옵션])~", L"한글 본문(명조 계열) 글꼴을 정합니다. XeLaTeX·LuaLaTeX에서 씁니다.",
     LR"~(\setmainhangulfont{Noto Serif KR})~", L"kotex"},
    {L"setsanshangulfont", LR"~(\setsanshangulfont{글꼴}[옵션])~", L"한글 고딕(\\sffamily, \\textsf) 글꼴을 정합니다.",
     LR"~(\setsanshangulfont{Pretendard})~", L"kotex"},
    {L"setmonohangulfont", LR"~(\setmonohangulfont{글꼴}[옵션])~", L"한글 고정폭(\\ttfamily, \\texttt) 글꼴을 정합니다.", nullptr, L"kotex"},
    {L"setmainfont", LR"~(\setmainfont{글꼴}[옵션])~", L"영문 본문 글꼴을 정합니다.", LR"~(\setmainfont{TeX Gyre Termes})~", L"fontspec"},
    {L"setsansfont", LR"~(\setsansfont{글꼴}[옵션])~", L"영문 고딕 글꼴을 정합니다.", nullptr, L"fontspec"},
    {L"setmonofont", LR"~(\setmonofont{글꼴}[옵션])~", L"영문 고정폭 글꼴을 정합니다.", nullptr, L"fontspec"},
    {L"fontspec", LR"~(\fontspec{글꼴}[옵션])~", L"이후 글의 글꼴을 바꿉니다. { } 로 범위를 감싸 쓰세요.", nullptr, L"fontspec"},
    {L"newfontfamily", LR"~(\newfontfamily\이름{글꼴}[옵션])~", L"글꼴을 바꾸는 새 명령(\\이름)을 만듭니다.",
     LR"~(\newfontfamily\titlefont{Paperlogy})~", L"fontspec"},
    {L"hangulfontspec", LR"~(\hangulfontspec{글꼴})~", L"이후 한글 글꼴을 바꿉니다.", nullptr, L"kotex"},
    {L"setmainhanjafont", LR"~(\setmainhanjafont{글꼴}[옵션])~", L"한자 본문 글꼴을 정합니다.",
     LR"~(\setmainhanjafont{Noto Serif CJK KR})~", L"kotex"},
    {L"setsanshanjafont", LR"~(\setsanshanjafont{글꼴}[옵션])~", L"한자 고딕(\\sffamily) 글꼴을 정합니다.", nullptr, L"kotex"},
    {L"setmonohanjafont", LR"~(\setmonohanjafont{글꼴}[옵션])~", L"한자 고정폭(\\ttfamily) 글꼴을 정합니다.", nullptr, L"kotex"},
    {L"hanjafontspec", LR"~(\hanjafontspec{글꼴})~", L"이후 한자 글꼴을 바꿉니다.", nullptr, L"kotex"},
    {L"setmainfallbackfont", LR"~(\setmainfallbackfont{글꼴}[옵션])~",
     L"한글·한자 글꼴에 없는 글자(옛한글 등)를 대신 찍을 글꼴을 정합니다. LuaLaTeX(luatexko) 전용.", nullptr, L"kotex"},
    {L"newfontface", LR"~(\newfontface\이름{글꼴}[옵션])~",
     L"글꼴 하나(굵게·기울임 없이)로 바꾸는 새 명령(\\이름)을 만듭니다.", LR"~(\newfontface\logo{Paperlogy})~", L"fontspec"},
    {L"newhangulfontfamily", LR"~(\newhangulfontfamily\이름{글꼴}[옵션])~",
     L"한글 글꼴을 바꾸는 새 명령(\\이름)을 만듭니다.", LR"~(\newhangulfontfamily\gungseo{Gungsuh})~", L"kotex"},
    {L"newhanjafontfamily", LR"~(\newhanjafontfamily\이름{글꼴}[옵션])~", L"한자 글꼴을 바꾸는 새 명령(\\이름)을 만듭니다.",
     nullptr, L"kotex"},
    {L"setmathfont", LR"~(\setmathfont{글꼴}[옵션])~", L"수식 글꼴(OpenType Math)을 정합니다.",
     LR"~(\setmathfont{Latin Modern Math})~", L"unicode-math"},
    {L"setmathrm", LR"~(\setmathrm{글꼴}[옵션])~", L"수식 안 \\mathrm 글꼴을 정합니다.", nullptr, L"fontspec"},
    {L"babelfont", LR"~(\babelfont[언어]{rm|sf|tt}{글꼴}[옵션])~",
     L"babel로 글꼴을 정합니다. rm은 본문, sf는 고딕, tt는 고정폭이고, [언어]를 주면 그 언어에만 씁니다. "
     L"XeLaTeX·LuaLaTeX에서 씁니다.",
     LR"~(\babelfont{rm}{Noto Serif KR})~", L"babel"},
    {L"setmathhangulfont", LR"~(\setmathhangulfont{글꼴}[옵션])~", L"수식 안에 쓴 한글의 글꼴을 정합니다.", nullptr, L"kotex"},
    {L"IfFontExistsTF", LR"~(\IfFontExistsTF{글꼴}{있을 때}{없을 때})~",
     L"글꼴이 설치돼 있는지에 따라 다른 내용을 씁니다.",
     LR"~(\IfFontExistsTF{Pretendard}{\setsansfont{Pretendard}}{})~", L"fontspec"},
    {L"setmainjfont", LR"~(\setmainjfont{글꼴}[옵션])~", L"일본어 본문(명조, \\mcfamily) 글꼴을 정합니다. LuaLaTeX 전용.",
     LR"~(\setmainjfont{Yu Mincho})~", L"luatexja-fontspec"},
    {L"setsansjfont", LR"~(\setsansjfont{글꼴}[옵션])~", L"일본어 고딕(\\gtfamily) 글꼴을 정합니다. LuaLaTeX 전용.",
     LR"~(\setsansjfont{Yu Gothic})~", L"luatexja-fontspec"},
    {L"setmonojfont", LR"~(\setmonojfont{글꼴}[옵션])~", L"일본어 고정폭 글꼴을 정합니다. LuaLaTeX 전용.", nullptr,
     L"luatexja-fontspec"},
    {L"newjfontfamily", LR"~(\newjfontfamily\이름{글꼴}[옵션])~", L"일본어 글꼴을 바꾸는 새 명령(\\이름)을 만듭니다.",
     nullptr, L"luatexja-fontspec"},
    {L"jfontspec", LR"~(\jfontspec{글꼴}[옵션])~", L"이후 일본어 글꼴을 바꿉니다.", nullptr, L"luatexja-fontspec"},
    {L"setCJKmainfont", LR"~(\setCJKmainfont{글꼴}[옵션])~", L"중국어·일본어(CJK) 본문 글꼴을 정합니다. XeLaTeX용.",
     LR"~(\setCJKmainfont{SimSun})~", L"xeCJK / ctex"},
    {L"setCJKsansfont", LR"~(\setCJKsansfont{글꼴}[옵션])~", L"CJK 고딕(\\sffamily) 글꼴을 정합니다.", nullptr, L"xeCJK / ctex"},
    {L"setCJKmonofont", LR"~(\setCJKmonofont{글꼴}[옵션])~", L"CJK 고정폭(\\ttfamily) 글꼴을 정합니다.", nullptr,
     L"xeCJK / ctex"},
    {L"setCJKfamilyfont", LR"~(\setCJKfamilyfont{이름}[옵션]{글꼴})~",
     L"CJK 글꼴 묶음에 이름을 붙입니다. \\CJKfamily{이름}으로 바꿔 씁니다.", LR"~(\setCJKfamilyfont{kai}{KaiTi})~",
     L"xeCJK / ctex"},
    {L"newCJKfontfamily", LR"~(\newCJKfontfamily\이름{글꼴}[옵션])~", L"CJK 글꼴을 바꾸는 새 명령(\\이름)을 만듭니다.",
     nullptr, L"xeCJK"},
    {L"CJKfontspec", LR"~(\CJKfontspec{글꼴}[옵션])~", L"이후 CJK 글꼴을 바꿉니다.", nullptr, L"xeCJK"},
    {L"setmathsfont", LR"~(\setmathsfont(Digits,Latin,Greek)[옵션]{글꼴})~",
     L"수식의 숫자·라틴·그리스 문자 글꼴을 따로 정합니다. XeLaTeX 전용.", LR"~(\setmathsfont(Digits,Latin){Cambria})~",
     L"mathspec"},
    {L"setallmainfonts", LR"~(\setallmainfonts(Digits,Latin,Greek)[옵션]{글꼴})~",
     L"본문 글꼴과 수식의 해당 문자 글꼴을 한꺼번에 정합니다. XeLaTeX 전용.", nullptr, L"mathspec"},
    // ---- beamer / tikz / misc
    {L"frametitle", LR"~(\frametitle{제목})~", L"슬라이드(frame) 제목입니다.", nullptr, L"beamer"},
    {L"framesubtitle", LR"~(\framesubtitle{부제})~", L"슬라이드 부제입니다.", nullptr, L"beamer"},
    {L"pause", LR"~(\pause)~", L"이후 내용을 다음 클릭에 보이게 합니다.", nullptr, L"beamer"},
    {L"alert", LR"~(\alert{글})~", L"글을 강조색(보통 빨강)으로 표시합니다.", nullptr, L"beamer"},
    {L"usetheme", LR"~(\usetheme{테마})~", L"슬라이드 테마를 정합니다(Madrid, Berlin, metropolis …).", LR"~(\usetheme{Madrid})~",
     L"beamer"},
    {L"usecolortheme", LR"~(\usecolortheme{테마})~", L"슬라이드 색 테마를 정합니다.", nullptr, L"beamer"},
    {L"usefonttheme", LR"~(\usefonttheme{테마})~", L"슬라이드 글꼴 테마를 정합니다(serif, professionalfonts …).", nullptr, L"beamer"},
    {L"institute", LR"~(\institute{소속})~", L"발표자 소속입니다.", nullptr, L"beamer"},
    {L"titlepage", LR"~(\titlepage)~", L"제목 슬라이드를 출력합니다(frame 안에서).", nullptr, L"beamer"},
    {L"tikz", LR"~(\tikz{그리기 명령})~", L"본문 안에 작은 TikZ 그림을 넣습니다.", LR"~(\tikz \draw (0,0) circle (2pt);)~", L"tikz"},
    {L"usetikzlibrary", LR"~(\usetikzlibrary{라이브러리})~", L"TikZ 기능 묶음을 불러옵니다.", LR"~(\usetikzlibrary{arrows.meta,positioning})~",
     L"tikz"},
    {L"draw", LR"~(\draw[옵션] 경로;)~", L"선·도형을 그립니다(tikzpicture 안). 끝에 ;이 필요합니다.", LR"~(\draw[->] (0,0) -- (1,1);)~",
     L"tikz"},
    {L"node", LR"~(\node[옵션] at (x,y) {글};)~", L"글이 든 노드를 놓습니다.", LR"~(\node at (0,0) {A};)~", L"tikz"},
    {L"fill", LR"~(\fill[색] 경로;)~", L"도형을 채웁니다.", LR"~(\fill[blue] (0,0) rectangle (1,1);)~", L"tikz"},
    {L"path", LR"~(\path 경로;)~", L"그리지 않는 경로(위치 지정용)를 만듭니다.", nullptr, L"tikz"},
    {L"coordinate", LR"~(\coordinate (이름) at (x,y);)~", L"이름 붙인 좌표를 만듭니다.", nullptr, L"tikz"},
    {L"lipsum", LR"~(\lipsum[1-3])~", L"자리 채움용 영문 더미 문단을 넣습니다.", nullptr, L"lipsum"},
    {L"blindtext", LR"~(\blindtext)~", L"자리 채움용 더미 글을 넣습니다.", nullptr, L"blindtext"},
    {L"todo", LR"~(\todo{메모})~", L"여백에 할 일 메모를 답니다.", nullptr, L"todonotes"},
    {L"verb", LR"~(\verb|글|)~", L"사이의 글을 명령으로 해석하지 않고 그대로(고정폭) 출력합니다. 구분자는 |, + 등 아무 문자나 됩니다.",
     LR"~(\verb|\section|)~", nullptr},
    {L"lstinline", LR"~(\lstinline|코드|)~", L"본문 안에 짧은 코드를 넣습니다.", nullptr, L"listings"},
    {L"si", LR"~(\si{단위})~", L"단위를 바르게 조판합니다(구 siunitx).", LR"~(\si{\meter\per\second})~", L"siunitx"},
    {L"SI", LR"~(\SI{값}{단위})~", L"값과 단위를 함께 조판합니다(구 siunitx, 새 버전은 \\qty).", LR"~(\SI{9.8}{m/s^2})~", L"siunitx"},
    {L"qty", LR"~(\qty{값}{단위})~", L"값과 단위를 함께 조판합니다.", LR"~(\qty{9.8}{m/s^2})~", L"siunitx (v3)"},
    {L"unit", LR"~(\unit{단위})~", L"단위만 조판합니다.", LR"~(\unit{kg.m/s^2})~", L"siunitx (v3)"},
};

const Sym kSymbols[] = {
    {L"cdot", L"⋅", L"가운데 점(곱셈)", nullptr}, {L"cdots", L"⋯", L"가운데 말줄임표", nullptr},
    {L"vdots", L"⋮", L"세로 말줄임표", nullptr}, {L"ddots", L"⋱", L"대각선 말줄임표", nullptr},
    {L"times", L"×", L"곱하기", nullptr}, {L"div", L"÷", L"나누기", nullptr}, {L"pm", L"±", L"플러스마이너스", nullptr},
    {L"mp", L"∓", L"마이너스플러스", nullptr}, {L"ast", L"∗", L"별표 연산자", nullptr}, {L"star", L"⋆", L"별", nullptr},
    {L"circ", L"∘", L"합성 함수", nullptr}, {L"bullet", L"•", L"굵은 점", nullptr}, {L"oplus", L"⊕", L"동그라미 더하기(직합)", nullptr},
    {L"ominus", L"⊖", L"동그라미 빼기", nullptr}, {L"otimes", L"⊗", L"텐서곱", nullptr}, {L"odot", L"⊙", L"동그라미 점", nullptr},
    {L"wedge", L"∧", L"쐐기곱, 논리곱", nullptr}, {L"vee", L"∨", L"논리합", nullptr},
    {L"leq", L"≤", L"작거나 같다", nullptr}, {L"geq", L"≥", L"크거나 같다", nullptr}, {L"le", L"≤", L"작거나 같다(\\leq와 같음)", nullptr},
    {L"ge", L"≥", L"크거나 같다(\\geq와 같음)", nullptr}, {L"leqslant", L"⩽", L"작거나 같다(기울어진 등호)", L"amssymb"},
    {L"geqslant", L"⩾", L"크거나 같다(기울어진 등호)", L"amssymb"}, {L"neq", L"≠", L"같지 않다", nullptr},
    {L"ne", L"≠", L"같지 않다(\\neq와 같음)", nullptr}, {L"approx", L"≈", L"근사적으로 같다", nullptr}, {L"equiv", L"≡", L"합동, 항등", nullptr},
    {L"sim", L"∼", L"닮음, 비례", nullptr}, {L"simeq", L"≃", L"근사적 동치", nullptr}, {L"cong", L"≅", L"합동, 동형", nullptr},
    {L"propto", L"∝", L"비례", nullptr}, {L"ll", L"≪", L"매우 작다", nullptr}, {L"gg", L"≫", L"매우 크다", nullptr},
    {L"prec", L"≺", L"선행", nullptr}, {L"succ", L"≻", L"후행", nullptr}, {L"subset", L"⊂", L"진부분집합", nullptr},
    {L"subseteq", L"⊆", L"부분집합", nullptr}, {L"supset", L"⊃", L"진상위집합", nullptr}, {L"supseteq", L"⊇", L"상위집합", nullptr},
    {L"in", L"∈", L"원소이다", nullptr}, {L"notin", L"∉", L"원소가 아니다", nullptr}, {L"ni", L"∋", L"원소로 갖는다", nullptr},
    {L"cup", L"∪", L"합집합", nullptr}, {L"cap", L"∩", L"교집합", nullptr}, {L"bigcup", L"⋃", L"큰 합집합(첨자 사용)", nullptr},
    {L"bigcap", L"⋂", L"큰 교집합(첨자 사용)", nullptr}, {L"setminus", L"∖", L"차집합", nullptr}, {L"emptyset", L"∅", L"공집합", nullptr},
    {L"varnothing", L"∅", L"공집합(둥근 모양)", L"amssymb"}, {L"forall", L"∀", L"모든", nullptr}, {L"exists", L"∃", L"존재한다", nullptr},
    {L"nexists", L"∄", L"존재하지 않는다", L"amssymb"}, {L"neg", L"¬", L"부정", nullptr}, {L"lnot", L"¬", L"부정(\\neg와 같음)", nullptr},
    {L"land", L"∧", L"논리곱", nullptr}, {L"lor", L"∨", L"논리합", nullptr}, {L"implies", L"⟹", L"이면(함의)", L"amsmath"},
    {L"impliedby", L"⟸", L"역함의", L"amsmath"}, {L"iff", L"⟺", L"필요충분조건", nullptr}, {L"to", L"→", L"보낸다, 수렴한다", nullptr},
    {L"gets", L"←", L"왼쪽 화살표", nullptr}, {L"mapsto", L"↦", L"대응시킨다", nullptr}, {L"rightarrow", L"→", L"오른쪽 화살표", nullptr},
    {L"leftarrow", L"←", L"왼쪽 화살표", nullptr}, {L"Rightarrow", L"⇒", L"이중 오른쪽 화살표", nullptr},
    {L"Leftarrow", L"⇐", L"이중 왼쪽 화살표", nullptr}, {L"leftrightarrow", L"↔", L"양방향 화살표", nullptr},
    {L"Leftrightarrow", L"⇔", L"이중 양방향 화살표", nullptr}, {L"longrightarrow", L"⟶", L"긴 오른쪽 화살표", nullptr},
    {L"Longrightarrow", L"⟹", L"긴 이중 오른쪽 화살표", nullptr}, {L"longleftarrow", L"⟵", L"긴 왼쪽 화살표", nullptr},
    {L"longmapsto", L"⟼", L"긴 대응 화살표", nullptr}, {L"uparrow", L"↑", L"위 화살표", nullptr}, {L"downarrow", L"↓", L"아래 화살표", nullptr},
    {L"hookrightarrow", L"↪", L"갈고리 화살표(단사, 포함)", nullptr}, {L"rightharpoonup", L"⇀", L"작살 화살표(약수렴)", nullptr},
    {L"infty", L"∞", L"무한대", nullptr}, {L"partial", L"∂", L"편미분", nullptr}, {L"nabla", L"∇", L"나블라(기울기)", nullptr},
    {L"hbar", L"ℏ", L"디랙 상수(h바)", nullptr}, {L"ell", L"ℓ", L"필기체 l", nullptr}, {L"Re", L"ℜ", L"실수부", nullptr},
    {L"Im", L"ℑ", L"허수부", nullptr}, {L"aleph", L"ℵ", L"알레프(기수)", nullptr}, {L"prime", L"′", L"프라임(x' 로도 입력)", nullptr},
    {L"angle", L"∠", L"각", nullptr}, {L"perp", L"⊥", L"수직", nullptr}, {L"parallel", L"∥", L"평행", nullptr},
    {L"mid", L"∣", L"나누어떨어진다, 조건 막대", nullptr}, {L"nmid", L"∤", L"나누어떨어지지 않는다", L"amssymb"},
    {L"triangle", L"△", L"삼각형", nullptr}, {L"square", L"□", L"사각형", L"amssymb"}, {L"blacksquare", L"■", L"검은 사각형(증명 끝)", L"amssymb"},
    {L"Box", L"□", L"상자", L"amssymb"}, {L"checkmark", L"✓", L"체크 표시", L"amssymb"}, {L"therefore", L"∴", L"그러므로", L"amssymb"},
    {L"because", L"∵", L"왜냐하면", L"amssymb"}, {L"langle", L"⟨", L"왼쪽 꺾쇠괄호", nullptr}, {L"rangle", L"⟩", L"오른쪽 꺾쇠괄호", nullptr},
    {L"lfloor", L"⌊", L"바닥 함수 왼쪽", nullptr}, {L"rfloor", L"⌋", L"바닥 함수 오른쪽", nullptr}, {L"lceil", L"⌈", L"천장 함수 왼쪽", nullptr},
    {L"rceil", L"⌉", L"천장 함수 오른쪽", nullptr}, {L"lvert", L"|", L"절댓값 왼쪽 막대", L"amsmath"}, {L"rvert", L"|", L"절댓값 오른쪽 막대", L"amsmath"},
    {L"lVert", L"‖", L"노름 왼쪽 막대", L"amsmath"}, {L"rVert", L"‖", L"노름 오른쪽 막대", L"amsmath"}, {L"vert", L"|", L"세로 막대", nullptr},
    {L"Vert", L"‖", L"이중 세로 막대(노름)", nullptr}, {L"backslash", L"\\", L"역슬래시(수식)", nullptr},
    {L"alpha", L"α", L"그리스 소문자 알파", nullptr}, {L"beta", L"β", L"그리스 소문자 베타", nullptr}, {L"gamma", L"γ", L"그리스 소문자 감마", nullptr},
    {L"delta", L"δ", L"그리스 소문자 델타", nullptr}, {L"epsilon", L"ϵ", L"그리스 소문자 엡실론", nullptr},
    {L"varepsilon", L"ε", L"그리스 소문자 엡실론(둥근 모양)", nullptr}, {L"zeta", L"ζ", L"그리스 소문자 제타", nullptr},
    {L"eta", L"η", L"그리스 소문자 에타", nullptr}, {L"theta", L"θ", L"그리스 소문자 세타", nullptr}, {L"vartheta", L"ϑ", L"그리스 소문자 세타(필기체)", nullptr},
    {L"iota", L"ι", L"그리스 소문자 이오타", nullptr}, {L"kappa", L"κ", L"그리스 소문자 카파", nullptr}, {L"lambda", L"λ", L"그리스 소문자 람다", nullptr},
    {L"mu", L"μ", L"그리스 소문자 뮤", nullptr}, {L"nu", L"ν", L"그리스 소문자 뉴", nullptr}, {L"xi", L"ξ", L"그리스 소문자 크시", nullptr},
    {L"pi", L"π", L"그리스 소문자 파이", nullptr}, {L"varpi", L"ϖ", L"그리스 소문자 파이(변형)", nullptr}, {L"rho", L"ρ", L"그리스 소문자 로", nullptr},
    {L"varrho", L"ϱ", L"그리스 소문자 로(변형)", nullptr}, {L"sigma", L"σ", L"그리스 소문자 시그마", nullptr},
    {L"varsigma", L"ς", L"그리스 소문자 시그마(어말형)", nullptr}, {L"tau", L"τ", L"그리스 소문자 타우", nullptr},
    {L"upsilon", L"υ", L"그리스 소문자 입실론", nullptr}, {L"phi", L"ϕ", L"그리스 소문자 피", nullptr}, {L"varphi", L"φ", L"그리스 소문자 피(둥근 모양)", nullptr},
    {L"chi", L"χ", L"그리스 소문자 카이", nullptr}, {L"psi", L"ψ", L"그리스 소문자 프사이", nullptr}, {L"omega", L"ω", L"그리스 소문자 오메가", nullptr},
    {L"Gamma", L"Γ", L"그리스 대문자 감마", nullptr}, {L"Delta", L"Δ", L"그리스 대문자 델타", nullptr}, {L"Theta", L"Θ", L"그리스 대문자 세타", nullptr},
    {L"Lambda", L"Λ", L"그리스 대문자 람다", nullptr}, {L"Xi", L"Ξ", L"그리스 대문자 크시", nullptr}, {L"Pi", L"Π", L"그리스 대문자 파이", nullptr},
    {L"Sigma", L"Σ", L"그리스 대문자 시그마", nullptr}, {L"Upsilon", L"Υ", L"그리스 대문자 입실론", nullptr}, {L"Phi", L"Φ", L"그리스 대문자 피", nullptr},
    {L"Psi", L"Ψ", L"그리스 대문자 프사이", nullptr}, {L"Omega", L"Ω", L"그리스 대문자 오메가", nullptr},
};

const Cmd kEnvironments[] = {
    {L"document", LR"~(\begin{document} … \end{document})~", L"본문 전체를 감쌉니다. 그 앞은 프리앰블(설정 영역)입니다.", nullptr, nullptr},
    {L"abstract", LR"~(\begin{abstract} … \end{abstract})~", L"초록(요약)입니다. article, report에서 씁니다.", nullptr, nullptr},
    {L"itemize", LR"~(\begin{itemize} \item … \end{itemize})~", L"글머리표(•) 목록입니다.",
     LR"~(\begin{itemize}
  \item 사과
  \item 배
\end{itemize})~", nullptr},
    {L"enumerate", LR"~(\begin{enumerate} \item … \end{enumerate})~", L"번호(1, 2, 3) 목록입니다. 중첩하면 (a), i. 순으로 바뀝니다.", nullptr, nullptr},
    {L"description", LR"~(\begin{description} \item[용어] 설명 \end{description})~", L"용어와 설명을 짝지은 목록입니다.", nullptr, nullptr},
    {L"equation", LR"~(\begin{equation} … \end{equation})~", L"번호가 붙는 한 줄 디스플레이 수식입니다.",
     LR"~(\begin{equation}
  E = mc^2 \label{eq:energy}
\end{equation})~", nullptr},
    {L"equation*", LR"~(\begin{equation*} … \end{equation*})~", L"번호 없는 디스플레이 수식입니다(\\[ … \\]와 같음).", nullptr, L"amsmath"},
    {L"align", LR"~(\begin{align} … \end{align})~", L"여러 줄 수식을 & 위치에 맞춰 정렬합니다. 줄바꿈은 \\\\, 줄마다 번호가 붙습니다.",
     LR"~(\begin{align}
  f(x) &= x^2 + 2x + 1 \\
       &= (x+1)^2
\end{align})~", L"amsmath"},
    {L"align*", LR"~(\begin{align*} … \end{align*})~", L"번호 없는 정렬 수식입니다.", nullptr, L"amsmath"},
    {L"alignat", LR"~(\begin{alignat}{열 수} … \end{alignat})~", L"열 사이 간격을 직접 정하는 정렬 수식입니다.", nullptr, L"amsmath"},
    {L"alignat*", LR"~(\begin{alignat*}{열 수})~", L"번호 없는 alignat입니다.", nullptr, L"amsmath"},
    {L"gather", LR"~(\begin{gather} … \end{gather})~", L"여러 줄 수식을 각각 가운데 정렬합니다.", nullptr, L"amsmath"},
    {L"gather*", LR"~(\begin{gather*})~", L"번호 없는 gather입니다.", nullptr, L"amsmath"},
    {L"multline", LR"~(\begin{multline} … \end{multline})~", L"긴 수식 하나를 여러 줄로 나눕니다(첫 줄 왼쪽, 끝 줄 오른쪽).", nullptr, L"amsmath"},
    {L"multline*", LR"~(\begin{multline*})~", L"번호 없는 multline입니다.", nullptr, L"amsmath"},
    {L"flalign", LR"~(\begin{flalign})~", L"정렬 수식을 양끝까지 펼칩니다.", nullptr, L"amsmath"},
    {L"flalign*", LR"~(\begin{flalign*})~", L"번호 없는 flalign입니다.", nullptr, L"amsmath"},
    {L"split", LR"~(\begin{split} … \end{split})~", L"equation 안에서 번호 하나로 여러 줄을 정렬합니다.", nullptr, L"amsmath"},
    {L"cases", LR"~(\begin{cases} 값 & 조건 \\ … \end{cases})~", L"경우를 나누는 왼쪽 중괄호 수식입니다.",
     LR"~(|x| = \begin{cases} x & x \ge 0 \\ -x & x < 0 \end{cases})~", L"amsmath"},
    {L"dcases", LR"~(\begin{dcases} … \end{dcases})~", L"안의 분수 등을 크게 그리는 cases입니다.", nullptr, L"mathtools"},
    {L"subequations", LR"~(\begin{subequations} … \end{subequations})~", L"안의 수식 번호를 (1a), (1b) … 로 붙입니다.", nullptr, L"amsmath"},
    {L"array", LR"~(\begin{array}{열 형식} … \end{array})~", L"수식 안의 표입니다. 열 형식은 tabular와 같습니다(l c r |).",
     LR"~(\left(\begin{array}{cc} a & b \\ c & d \end{array}\right))~", nullptr},
    {L"matrix", LR"~(\begin{matrix} … \end{matrix})~", L"괄호 없는 행렬입니다. & 로 열, \\\\ 로 행을 나눕니다.", nullptr, L"amsmath"},
    {L"pmatrix", LR"~(\begin{pmatrix} … \end{pmatrix})~", L"둥근 괄호 ( ) 행렬입니다.",
     LR"~(\begin{pmatrix} 1 & 0 \\ 0 & 1 \end{pmatrix})~", L"amsmath"},
    {L"bmatrix", LR"~(\begin{bmatrix} … \end{bmatrix})~", L"대괄호 [ ] 행렬입니다.", nullptr, L"amsmath"},
    {L"Bmatrix", LR"~(\begin{Bmatrix} … \end{Bmatrix})~", L"중괄호 { } 행렬입니다.", nullptr, L"amsmath"},
    {L"vmatrix", LR"~(\begin{vmatrix} … \end{vmatrix})~", L"| | 로 감싼 행렬(행렬식)입니다.", nullptr, L"amsmath"},
    {L"Vmatrix", LR"~(\begin{Vmatrix} … \end{Vmatrix})~", L"‖ ‖ 로 감싼 행렬입니다.", nullptr, L"amsmath"},
    {L"smallmatrix", LR"~(\begin{smallmatrix} … \end{smallmatrix})~", L"본문 줄 안에 넣는 작은 행렬입니다.", nullptr, L"amsmath"},
    {L"figure", LR"~(\begin{figure}[htbp] … \end{figure})~",
     L"그림을 담는 떠다니는 영역입니다. [htbp]는 놓일 위치 후보(여기, 위, 아래, 별도 쪽)입니다.",
     LR"~(\begin{figure}[htbp]
  \centering
  \includegraphics[width=0.7\linewidth]{fig.png}
  \caption{설명}\label{fig:a}
\end{figure})~", nullptr},
    {L"figure*", LR"~(\begin{figure*})~", L"2단 문서에서 두 단에 걸치는 그림입니다.", nullptr, nullptr},
    {L"table", LR"~(\begin{table}[htbp] … \end{table})~", L"표를 담는 떠다니는 영역입니다. 표 캡션은 보통 표 위에 둡니다.", nullptr, nullptr},
    {L"table*", LR"~(\begin{table*})~", L"2단 문서에서 두 단에 걸치는 표입니다.", nullptr, nullptr},
    {L"tabular", LR"~(\begin{tabular}{열 형식} … \end{tabular})~",
     L"표 본체입니다. 열 형식: l 왼쪽, c 가운데, r 오른쪽, p{폭} 줄바꿈 열, | 세로선. & 로 칸, \\\\ 로 행을 나눕니다.",
     LR"~(\begin{tabular}{lcr}
  \toprule
  이름 & 수량 & 가격 \\
  \midrule
  사과 & 3 & 1500 \\
  \bottomrule
\end{tabular})~", nullptr},
    {L"tabular*", LR"~(\begin{tabular*}{폭}{열 형식})~", L"전체 폭을 정한 표입니다.", nullptr, nullptr},
    {L"tabularx", LR"~(\begin{tabularx}{\linewidth}{lX})~", L"전체 폭에 맞추는 표입니다. X 열이 남은 폭을 나눠 가집니다.", nullptr, L"tabularx"},
    {L"longtable", LR"~(\begin{longtable}{열 형식})~", L"여러 쪽에 걸쳐 이어지는 표입니다.", nullptr, L"longtable"},
    {L"subfigure", LR"~(\begin{subfigure}{폭} … \end{subfigure})~", L"그림 안의 하위 그림 (a), (b)입니다.",
     LR"~(\begin{subfigure}{0.48\linewidth} … \end{subfigure})~", L"subcaption"},
    {L"subtable", LR"~(\begin{subtable}{폭})~", L"표 안의 하위 표입니다.", nullptr, L"subcaption"},
    {L"wrapfigure", LR"~(\begin{wrapfigure}{r}{폭})~", L"글이 옆으로 둘러싸는 그림입니다. {r} 오른쪽, {l} 왼쪽.", nullptr, L"wrapfig"},
    {L"minipage", LR"~(\begin{minipage}{폭} … \end{minipage})~", L"작은 페이지 상자입니다. 그림·표를 나란히 놓을 때 씁니다.",
     LR"~(\begin{minipage}{0.48\linewidth} … \end{minipage})~", nullptr},
    {L"center", LR"~(\begin{center} … \end{center})~", L"가운데 정렬합니다. 앞뒤에 간격이 생기므로 figure 안에서는 \\centering을 쓰세요.", nullptr,
     nullptr},
    {L"flushleft", LR"~(\begin{flushleft})~", L"왼쪽 정렬합니다.", nullptr, nullptr},
    {L"flushright", LR"~(\begin{flushright})~", L"오른쪽 정렬합니다.", nullptr, nullptr},
    {L"quote", LR"~(\begin{quote} … \end{quote})~", L"짧은 인용문(양쪽 들여쓴 블록)입니다.", nullptr, nullptr},
    {L"quotation", LR"~(\begin{quotation})~", L"여러 문단의 긴 인용문입니다(문단 들여쓰기 포함).", nullptr, nullptr},
    {L"verse", LR"~(\begin{verse})~", L"시를 조판합니다.", nullptr, nullptr},
    {L"verbatim", LR"~(\begin{verbatim} … \end{verbatim})~", L"안의 글을 명령으로 해석하지 않고 그대로(고정폭) 출력합니다.", nullptr, nullptr},
    {L"verbatim*", LR"~(\begin{verbatim*})~", L"verbatim과 같되 공백을 ␣로 보여 줍니다.", nullptr, nullptr},
    {L"lstlisting", LR"~(\begin{lstlisting}[language=Python] … \end{lstlisting})~", L"프로그램 코드 목록입니다.", nullptr, L"listings"},
    {L"minted", LR"~(\begin{minted}{python} … \end{minted})~", L"Pygments로 구문을 강조한 코드입니다(-shell-escape 필요).", nullptr,
     L"minted"},
    {L"theorem", LR"~(\begin{theorem}[이름] … \end{theorem})~", kTheorem, LR"~(\newtheorem{theorem}{정리})~", L"amsthm 권장"},
    {L"lemma", LR"~(\begin{lemma})~", kTheorem, nullptr, L"amsthm 권장"},
    {L"proposition", LR"~(\begin{proposition})~", kTheorem, nullptr, L"amsthm 권장"},
    {L"corollary", LR"~(\begin{corollary})~", kTheorem, nullptr, L"amsthm 권장"},
    {L"definition", LR"~(\begin{definition})~", kTheorem, nullptr, L"amsthm 권장"},
    {L"example", LR"~(\begin{example})~", kTheorem, nullptr, L"amsthm 권장"},
    {L"remark", LR"~(\begin{remark})~", kTheorem, nullptr, L"amsthm 권장"},
    {L"proof", LR"~(\begin{proof} … \end{proof})~", L"증명입니다. 끝에 □ 표시가 자동으로 붙습니다.", nullptr, L"amsthm"},
    {L"thebibliography", LR"~(\begin{thebibliography}{99} \bibitem{키} … \end{thebibliography})~",
     L"BibTeX 없이 참고문헌을 직접 씁니다. {99}는 번호 폭의 견본입니다.", nullptr, nullptr},
    {L"titlepage", LR"~(\begin{titlepage} … \end{titlepage})~", L"제목 쪽을 직접 꾸밉니다(쪽 번호 없음).", nullptr, nullptr},
    {L"appendices", LR"~(\begin{appendices})~", L"부록 묶음입니다.", nullptr, L"appendix"},
    {L"frame", LR"~(\begin{frame}{제목} … \end{frame})~", L"beamer 슬라이드 한 장입니다.", nullptr, L"beamer"},
    {L"block", LR"~(\begin{block}{제목} … \end{block})~", L"제목이 있는 강조 상자입니다.", nullptr, L"beamer"},
    {L"alertblock", LR"~(\begin{alertblock}{제목})~", L"경고 색 상자입니다.", nullptr, L"beamer"},
    {L"exampleblock", LR"~(\begin{exampleblock}{제목})~", L"예시 색 상자입니다.", nullptr, L"beamer"},
    {L"columns", LR"~(\begin{columns} \begin{column}{0.5\textwidth} … \end{columns})~", L"슬라이드를 여러 단으로 나눕니다.", nullptr,
     L"beamer"},
    {L"column", LR"~(\begin{column}{폭})~", L"columns 안의 한 단입니다.", nullptr, L"beamer"},
    {L"tikzpicture", LR"~(\begin{tikzpicture} … \end{tikzpicture})~", L"TikZ 그림입니다.",
     LR"~(\begin{tikzpicture}
  \draw[->] (0,0) -- (2,0);
\end{tikzpicture})~", L"tikz"},
    {L"scope", LR"~(\begin{scope}[옵션])~", L"TikZ 옵션을 일부 그리기에만 적용합니다.", nullptr, L"tikz"},
    {L"axis", LR"~(\begin{axis}[옵션] … \end{axis})~", L"pgfplots 그래프의 좌표축입니다(tikzpicture 안).", nullptr, L"pgfplots"},
    {L"multicols", LR"~(\begin{multicols}{단 수})~", L"본문을 여러 단으로 나눕니다(단 길이 자동 균형).", nullptr, L"multicol"},
    {L"comment", LR"~(\begin{comment} … \end{comment})~", L"출력하지 않는 주석 블록입니다.", nullptr, L"comment"},
    {L"landscape", LR"~(\begin{landscape})~", L"가로 방향 쪽입니다(넓은 표에).", nullptr, L"pdflscape"},
    {L"tcolorbox", LR"~(\begin{tcolorbox}[옵션])~", L"테두리와 배경이 있는 꾸밈 상자입니다.", nullptr, L"tcolorbox"},
    {L"algorithm", LR"~(\begin{algorithm} … \end{algorithm})~", L"알고리즘을 담는 떠다니는 영역(캡션 포함)입니다.", nullptr, L"algorithm"},
    {L"algorithmic", LR"~(\begin{algorithmic}[1])~", L"의사코드 본문입니다(\\State, \\If, \\For …).", nullptr, L"algpseudocode"},
    {L"list", LR"~(\begin{list}{기호}{설정})~", L"모양을 직접 정하는 목록입니다.", nullptr, nullptr},
};

const Named kPackages[] = {
    {L"amsmath", L"수식 확장: align, cases, \\text, \\eqref, 행렬 환경 등. 수식이 있는 문서라면 거의 항상 씁니다."},
    {L"amssymb", L"추가 수학 기호: \\mathbb, \\therefore, ⩽ 등."},
    {L"amsthm", L"정리·증명 환경(\\newtheorem 스타일, proof)."},
    {L"mathtools", L"amsmath 보강: dcases, \\coloneqq, 수식 조정 도구."},
    {L"graphicx", L"그림 삽입(\\includegraphics), 회전·확대(\\rotatebox, \\scalebox)."},
    {L"xcolor", L"색(\\textcolor, \\colorbox, \\definecolor). [table] 옵션은 표 색칠."},
    {L"hyperref", L"문서 안 링크, URL, PDF 책갈피. 다른 패키지 뒤, 가능한 한 마지막에 불러오세요."},
    {L"geometry", L"용지 크기와 여백. 예: \\usepackage[a4paper,margin=25mm]{geometry}"},
    {L"kotex", L"한글 조판. XeLaTeX·LuaLaTeX·pdfLaTeX 모두 지원. [hangul] 옵션은 '차례', '그림' 등 한국어 표기."},
    {L"fontspec", L"시스템 글꼴 사용(\\setmainfont). XeLaTeX·LuaLaTeX 전용."},
    {L"booktabs", L"보기 좋은 표 선(\\toprule, \\midrule, \\bottomrule). 세로선은 쓰지 않는 것이 원칙."},
    {L"array", L"표 열 형식 확장(>{\\centering}p{3cm} 등)."},
    {L"tabularx", L"전체 폭에 맞추는 표(X 열)."},
    {L"longtable", L"여러 쪽에 걸치는 표."},
    {L"multirow", L"여러 행을 합치는 \\multirow."},
    {L"multicol", L"본문 여러 단(multicols 환경)."},
    {L"caption", L"캡션 글꼴·형식 조정."},
    {L"subcaption", L"하위 그림·표(subfigure, subtable)."},
    {L"float", L"떠다니는 영역의 [H] 옵션(정확히 그 자리에 고정)."},
    {L"wrapfig", L"글이 둘러싸는 그림(wrapfigure)."},
    {L"enumitem", L"목록 모양 조정: [label=(\\alph*)], 간격 등."},
    {L"fancyhdr", L"머리말·꼬리말 꾸미기(\\pagestyle{fancy})."},
    {L"titlesec", L"절 제목 모양 바꾸기."},
    {L"tocloft", L"차례 모양 바꾸기."},
    {L"setspace", L"줄 간격(\\onehalfspacing, \\doublespacing)."},
    {L"microtype", L"미세 조판(글자 간격·여백 돌출)으로 문단이 더 고르게 됩니다."},
    {L"biblatex", L"현대적 참고문헌 관리(biber 사용, \\addbibresource, \\printbibliography)."},
    {L"natbib", L"저자-연도 인용(\\citet, \\citep)."},
    {L"cleveref", L"참조 종류 자동 표기(\\cref). hyperref 뒤에 불러오세요."},
    {L"listings", L"프로그램 코드(lstlisting, \\lstinline)."},
    {L"minted", L"Pygments 구문 강조 코드. -shell-escape와 Python이 필요합니다."},
    {L"algorithm", L"알고리즘 떠다니는 영역."},
    {L"algpseudocode", L"의사코드(\\State, \\If, \\For)."},
    {L"tikz", L"그림 그리기(tikzpicture, \\draw, \\node)."},
    {L"pgfplots", L"그래프·차트(axis 환경)."},
    {L"siunitx", L"숫자와 단위(\\qty, \\num, \\unit)."},
    {L"physics", L"물리 표기 단축(\\dv, \\pdv, \\abs, \\bra, \\ket)."},
    {L"bm", L"굵은 수식 기호(\\bm)."},
    {L"mathrsfs", L"스크립트 글자(\\mathscr)."},
    {L"cancel", L"수식 취소선(\\cancel, \\cancelto)."},
    {L"ulem", L"밑줄·취소선(\\uline, \\sout). [normalem] 옵션으로 \\emph 동작 유지."},
    {L"soul", L"강조·밑줄·자간(\\hl, \\ul, \\so)."},
    {L"url", L"URL 출력(\\url)."},
    {L"xparse", L"강력한 명령 정의(\\NewDocumentCommand). 최신 LaTeX에는 기본 포함."},
    {L"etoolbox", L"명령 수정·조건문 등 프로그래밍 도구."},
    {L"tcolorbox", L"색 상자, 박스 꾸미기."},
    {L"lipsum", L"더미 문단(\\lipsum)."},
    {L"todonotes", L"할 일 메모(\\todo)."},
    {L"pdfpages", L"다른 PDF의 쪽을 그대로 삽입(\\includepdf)."},
    {L"subfiles", L"장 파일을 따로 컴파일할 수 있게 합니다."},
    {L"makeidx", L"색인(\\index, \\printindex)."},
    {L"glossaries", L"용어집·약어 목록."},
    {L"mhchem", L"화학식(\\ce{H2O})."},
    {L"chemfig", L"분자 구조식."},
    {L"tikz-cd", L"가환 다이어그램."},
    {L"forest", L"트리(구문 트리 등)."},
    {L"circuitikz", L"전기 회로도."},
    {L"adjustbox", L"상자 크기·위치 조정."},
    {L"rotating", L"회전 그림·표(sidewaysfigure)."},
    {L"pdflscape", L"가로 방향 쪽(landscape, PDF에서 회전)."},
    {L"colortbl", L"표 색칠(xcolor [table]이 불러옴)."},
    {L"makecell", L"표 칸 안 줄바꿈(\\makecell)."},
    {L"threeparttable", L"표 아래 주석."},
    {L"diagbox", L"대각선으로 나눈 표 칸."},
    {L"footmisc", L"각주 모양 조정."},
    {L"bookmark", L"PDF 책갈피 개선(hyperref 보완)."},
    {L"csquotes", L"언어에 맞는 인용 부호(\\enquote)."},
    {L"babel", L"언어 설정(하이픈 규칙, 표기)."},
    {L"polyglossia", L"다국어 설정(XeLaTeX)."},
    {L"xetexko", L"XeLaTeX 한글 처리. 보통 kotex가 대신 불러옵니다."},
    {L"luatexko", L"LuaLaTeX 한글 처리. 보통 kotex가 대신 불러옵니다."},
};

const Named kClasses[] = {
    {L"article", L"논문·보고서 같은 짧은 문서. \\chapter가 없습니다."},
    {L"report", L"장(\\chapter)이 있는 긴 보고서·학위논문."},
    {L"book", L"책. 양면 조판, \\frontmatter/\\mainmatter 지원."},
    {L"oblivoir", L"한글 책·문서용 클래스(memoir 기반). kotex 포함."},
    {L"memoir", L"유연하게 꾸밀 수 있는 책·문서 클래스."},
    {L"beamer", L"발표 슬라이드(frame 환경)."},
    {L"letter", L"편지."},
    {L"scrartcl", L"KOMA-Script article(유럽식 판면)."},
    {L"scrreprt", L"KOMA-Script report."},
    {L"scrbook", L"KOMA-Script book."},
    {L"amsart", L"미국수학회(AMS) 논문 양식."},
    {L"amsbook", L"AMS 책 양식."},
    {L"standalone", L"그림·도식 하나만 잘라낸 크기로 출력."},
    {L"extarticle", L"8~20pt 글자 크기를 지원하는 article."},
    {L"IEEEtran", L"IEEE 논문 양식."},
    {L"llncs", L"Springer LNCS 논문 양식."},
    {L"elsarticle", L"Elsevier 논문 양식."},
    {L"revtex4-2", L"APS(미국물리학회) 논문 양식."},
    {L"moderncv", L"이력서."},
};

const Named kBibStyles[] = {
    {L"plain", L"번호 인용 [1], 저자 이름순 정렬."},
    {L"unsrt", L"번호 인용, 본문에 인용된 순서대로."},
    {L"alpha", L"[Knu84]처럼 저자·연도 약어 인용."},
    {L"abbrv", L"plain과 같되 이름·월을 약어로."},
    {L"ieeetr", L"IEEE 양식, 인용 순서."},
    {L"acm", L"ACM 양식."},
    {L"siam", L"SIAM 양식."},
    {L"apalike", L"APA 비슷한 저자-연도 양식."},
    {L"plainnat", L"natbib용 plain(저자-연도 가능)."},
    {L"unsrtnat", L"natbib용 unsrt."},
    {L"abbrvnat", L"natbib용 abbrv."},
    {L"IEEEtran", L"IEEEtran 클래스용 참고문헌 양식."},
};

struct ArgValue {
    const wchar_t* command;
    const wchar_t* value;
    const wchar_t* desc;
};
const ArgValue kArgValues[] = {
    {L"pagestyle", L"plain", L"꼬리말 가운데에 쪽 번호만 (article 기본)."},
    {L"pagestyle", L"empty", L"머리말·꼬리말 모두 없음."},
    {L"pagestyle", L"headings", L"머리말에 절 제목과 쪽 번호."},
    {L"pagestyle", L"myheadings", L"\\markright로 정한 머리말."},
    {L"pagestyle", L"fancy", L"fancyhdr로 꾸민 머리말·꼬리말."},
    {L"pagenumbering", L"arabic", L"1, 2, 3"},
    {L"pagenumbering", L"roman", L"i, ii, iii"},
    {L"pagenumbering", L"Roman", L"I, II, III"},
    {L"pagenumbering", L"alph", L"a, b, c"},
    {L"pagenumbering", L"Alph", L"A, B, C"},
    {L"pagenumbering", L"gobble", L"쪽 번호를 출력하지 않음"},
    {L"babelfont", L"rm", L"본문(명조, \\rmfamily) 글꼴을 정합니다."},
    {L"babelfont", L"sf", L"고딕(\\sffamily, \\textsf) 글꼴을 정합니다."},
    {L"babelfont", L"tt", L"고정폭(\\ttfamily, \\texttt) 글꼴을 정합니다."},
};

std::wstring S(const wchar_t* s) { return s ? std::wstring(s) : std::wstring(); }

template <class T, size_t N>
const T* FindByName(const T (&table)[N], const std::wstring& name) {
    for (const T& t : table)
        if (name == t.name) return &t;
    return nullptr;
}

}  // namespace

bool LookupCommand(const std::wstring& name, DocEntry& out) {
    if (const Sym* s = FindByName(kSymbols, name)) {
        out = DocEntry{L"\\" + name, s->glyph, std::wstring(s->desc) + L" — 수식 모드($ … $ 안)에서 씁니다.", L"", S(s->pkg)};
        return true;
    }
    if (const Cmd* c = FindByName(kCommands, name)) {
        out = DocEntry{S(c->usage), L"", S(c->desc), S(c->example), S(c->pkg)};
        return true;
    }
    return false;
}

bool LookupEnvironment(const std::wstring& name, DocEntry& out) {
    const Cmd* c = FindByName(kEnvironments, name);
    if (!c) return false;
    out = DocEntry{S(c->usage), L"", S(c->desc), S(c->example), S(c->pkg)};
    return true;
}

static bool LookupNamed(const Named* table, size_t n, const std::wstring& name, const wchar_t* kind, DocEntry& out) {
    for (size_t i = 0; i < n; i++) {
        if (name == table[i].name) {
            out = DocEntry{name, L"", table[i].desc, L"", kind};
            return true;
        }
    }
    return false;
}

bool LookupPackage(const std::wstring& name, DocEntry& out) {
    return LookupNamed(kPackages, sizeof(kPackages) / sizeof(kPackages[0]), name, L"", out);
}
bool LookupClass(const std::wstring& name, DocEntry& out) {
    return LookupNamed(kClasses, sizeof(kClasses) / sizeof(kClasses[0]), name, L"", out);
}
bool LookupBibStyle(const std::wstring& name, DocEntry& out) {
    return LookupNamed(kBibStyles, sizeof(kBibStyles) / sizeof(kBibStyles[0]), name, L"", out);
}

bool LookupArgumentValue(const std::wstring& command, const std::wstring& value, DocEntry& out) {
    for (const ArgValue& a : kArgValues) {
        if (command == a.command && value == a.value) {
            out = DocEntry{L"\\" + command + L"{" + value + L"}", L"", a.desc, L"", L""};
            return true;
        }
    }
    return false;
}

// Commands whose {argument} is a font name, from the font-selection packages in TeX Live:
// fontspec, unicode-math, mathspec, babel, kotex (xetexko / luatexko), xeCJK / ctex (Chinese),
// luatexja-fontspec / zxjatype (Japanese).
// The "family" ones take another argument first: a new \command (\newfontfamily\titlefont{Paperlogy})
// or a family (\babelfont{rm}{Noto Serif KR}, \setCJKfamilyfont{kai}{KaiTi}).
static const wchar_t* const kFontFamilyDefs[] = {
    // fontspec, unicode-math, babel
    L"newfontfamily", L"renewfontfamily", L"setfontfamily", L"providefontfamily", L"newfontface",
    L"renewfontface", L"setfontface", L"providefontface", L"setmathfontface", L"babelfont",
    // kotex
    L"newhangulfontfamily", L"newhangulfontface", L"newhanjafontfamily", L"newhanjafontface",
    L"newfallbackfontfamily", L"newfallbackfontface",
    // xeCJK / ctex
    L"newCJKfontfamily", L"setCJKfamilyfont", L"setCJKfallbackfamilyfont",
    // luatexja-fontspec / zxjatype
    L"newjfontfamily", L"renewjfontfamily", L"setjfontfamily", L"providejfontfamily", L"newjfontface",
    L"renewjfontface", L"setjfontface", L"providejfontface", L"setjafamilyfont"};
static const wchar_t* const kFontCommands[] = {
    // fontspec, unicode-math
    L"setmainfont", L"setsansfont", L"setmonofont", L"setromanfont", L"fontspec", L"setmathrm", L"setmathsf",
    L"setmathtt", L"setboldmathrm", L"setmathfont", L"IfFontExistsTF",
    // mathspec: \setmathsfont(Digits,Latin)[opt]{font}
    L"setmathsfont", L"setallmainfonts", L"setallsansfonts", L"setallmonofonts", L"setprimaryfont",
    L"setsansfonts", L"setmonofonts",
    // kotex
    L"setmainhangulfont", L"setsanshangulfont", L"setmonohangulfont", L"setmainhanjafont", L"setsanshanjafont",
    L"setmonohanjafont", L"setmathhangulfont", L"setmainfallbackfont", L"setsansfallbackfont",
    L"setmonofallbackfont", L"setfallbackfont", L"sethangulfont", L"sethanjafont", L"setkormainfont",
    L"setkorsansfont", L"setkormonofont", L"hangulfontspec", L"hanjafontspec", L"fallbackfontspec",
    // xeCJK / ctex
    L"setCJKmainfont", L"setCJKsansfont", L"setCJKmonofont", L"setCJKmathfont", L"setCJKromanfont",
    L"CJKfontspec",
    // luatexja-fontspec / zxjatype
    L"setmainjfont", L"setsansjfont", L"setmonojfont", L"jfontspec", L"setjamainfont", L"setjasansfont",
    L"setjamonofont"};

bool IsFontFamilyDef(const std::wstring& name) {
    for (auto n : kFontFamilyDefs)
        if (name == n) return true;
    return false;
}

bool IsFontCommand(const std::wstring& rawName) {
    std::wstring name = rawName;
    if (!name.empty() && name.back() == L'*') name.pop_back();
    if (IsFontFamilyDef(name)) return true;
    for (auto n : kFontCommands)
        if (name == n) return true;
    return false;
}

std::vector<std::wstring> ArgumentValues(const std::wstring& command) {
    std::vector<std::wstring> out;
    for (const ArgValue& a : kArgValues)
        if (command == a.command) out.push_back(a.value);
    return out;
}
