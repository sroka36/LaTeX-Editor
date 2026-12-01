#include "editor.h"
#include "theme.h"
#include <commctrl.h>
#include <algorithm>
#include <regex>

#include "Scintilla.h"
#include "SciLexer.h"
#include "ILexer.h"
#include "LexerModule.h"

extern const Lexilla::LexerModule lmLatex;   // lexilla/lexers/LexLaTeX.cxx

static const wchar_t* kClass = L"TeXJopanEditor";
static const UINT WM_APP_ACCEPT = WM_APP + 61;
static const UINT_PTR TIMER_FLASH = 12;
static const wchar_t CUR = 0x2038;

// markers
enum { MARK_ERR = 0, MARK_WARN = 1, MARK_ERR_BG = 2, MARK_WARN_BG = 3, MARK_FLASH = 4 };
// indicators
enum { IND_ERR = 8, IND_WARN = 9 };
// extra styles
enum { STYLE_ANN_ERR = 40, STYLE_ANN_WARN = 41 };

// palette (COLORREF = 0x00BBGGRR, which is also Scintilla's colour format)
static const COLORREF C_TEXT = theme::Text;
static const COLORREF C_BG = theme::EditorBg;
static const COLORREF C_CMD = theme::SynCommand;
static const COLORREF C_ENV = theme::SynEnv;
static const COLORREF C_MATH = theme::SynMath;
static const COLORREF C_COMMENT = theme::SynComment;
static const COLORREF C_OPT = theme::SynOption;
static const COLORREF C_SPECIAL = theme::SynSpecial;
static const COLORREF C_VERB = theme::SynVerbatim;
static const COLORREF C_GUTTER = RGB(0xF1, 0xF7, 0xFC);
static const COLORREF C_GUTTER_TEXT = theme::Faint;
static const COLORREF C_ERR = theme::Error;
static const COLORREF C_ERR_BG = theme::ErrorBg;
static const COLORREF C_WARN = theme::Warn;
static const COLORREF C_WARN_BG = theme::WarnBg;
static const COLORREF C_FLASH_BG = theme::AccentSoft;
static intptr_t Alpha(COLORREF c, int a) { return (intptr_t)(c | ((COLORREF)a << 24)); }

// ------------------------------------------------------------------ completion data

static const wchar_t* kCommands[] = {
    L"section{#}", L"subsection{#}", L"subsubsection{#}", L"paragraph{#}", L"chapter{#}", L"part{#}",
    L"textbf{#}", L"textit{#}", L"emph{#}", L"underline{#}", L"texttt{#}", L"textsc{#}", L"textsf{#}",
    L"label{#}", L"ref{#}", L"eqref{#}", L"pageref{#}", L"cite{#}", L"footnote{#}", L"url{#}", L"href{#}{}",
    L"includegraphics[width=\\linewidth]{#}", L"caption{#}", L"centering", L"begin{#}", L"end{#}", L"item ",
    L"frac{#}{}", L"sqrt{#}", L"sum_{#}^{}", L"int_{#}^{}", L"prod_{#}^{}", L"lim_{#}", L"infty", L"partial",
    L"alpha", L"beta", L"gamma", L"delta", L"epsilon", L"varepsilon", L"theta", L"lambda", L"mu", L"pi", L"rho",
    L"sigma", L"tau", L"phi", L"varphi", L"chi", L"psi", L"omega", L"Gamma", L"Delta", L"Theta", L"Lambda",
    L"Sigma", L"Phi", L"Omega", L"left(", L"right)", L"cdot", L"cdots", L"ldots", L"times", L"leq", L"geq",
    L"neq", L"approx", L"equiv", L"to", L"rightarrow", L"Rightarrow", L"leftrightarrow", L"in", L"subset",
    L"cup", L"cap", L"forall", L"exists", L"mathbb{#}", L"mathrm{#}", L"mathbf{#}", L"mathcal{#}", L"text{#}",
    L"operatorname{#}", L"quad", L"qquad", L"hspace{#}", L"vspace{#}", L"newpage", L"clearpage", L"noindent",
    L"par", L"linebreak", L"medskip", L"bigskip", L"tableofcontents", L"listoffigures", L"listoftables",
    L"maketitle", L"title{#}", L"author{#}", L"date{#}", L"usepackage{#}", L"usepackage[#]{}",
    L"documentclass{#}", L"documentclass[#]{}", L"input{#}", L"include{#}", L"hline", L"toprule", L"midrule",
    L"bottomrule", L"cmidrule{#}", L"multicolumn{#}{}{}", L"multirow{#}{}{}", L"tiny", L"scriptsize",
    L"footnotesize", L"small", L"normalsize", L"large", L"Large", L"LARGE", L"huge", L"Huge", L"textwidth",
    L"linewidth", L"baselineskip", L"setmainhangulfont{#}", L"setsanshangulfont{#}", L"setmonohangulfont{#}",
    L"setmainfont{#}", L"setsansfont{#}", L"newcommand{#}{}", L"renewcommand{#}{}", L"bibliography{#}",
    L"bibliographystyle{#}", L"printbibliography", L"addbibresource{#}", L"appendix", L"textsuperscript{#}",
    L"textsubscript{#}", L"today", L"thanks{#}", L"geometry{#}", L"setlength{#}{}",
};
static const wchar_t* kEnvironments[] = {
    L"document", L"itemize", L"enumerate", L"description", L"equation", L"equation*", L"align", L"align*",
    L"gather", L"gather*", L"multline", L"split", L"cases", L"figure", L"table", L"tabular", L"tabularx",
    L"center", L"flushleft", L"flushright", L"quote", L"quotation", L"verbatim", L"minipage", L"abstract",
    L"theorem", L"lemma", L"definition", L"proof", L"matrix", L"pmatrix", L"bmatrix", L"array",
    L"thebibliography", L"titlepage",
};

template <class T, class KeyFn>
static std::vector<T> Rank(const std::vector<T>& items, const std::wstring& typed, KeyFn key) {
    std::wstring t = Lower(typed);
    std::vector<T> starts, contains;
    for (auto& it : items) {
        std::wstring k = Lower(key(it));
        if (StartsWith(k, t)) starts.push_back(it);
        else if (!t.empty() && k.find(t) != std::wstring::npos) contains.push_back(it);
    }
    starts.insert(starts.end(), contains.begin(), contains.end());
    if (starts.size() > 60) starts.resize(60);
    return starts;
}

static bool IsAsciiAlpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// ------------------------------------------------------------------ setup

bool Editor::Register(HINSTANCE inst) {
    Scintilla_RegisterClasses(inst);
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    return RegisterClassExW(&wc) != 0;
}

intptr_t Editor::Call(unsigned msg, uintptr_t w, intptr_t l) {
    return ((SciFnDirect)m_fn)(m_ptr, msg, w, l);
}

HWND Editor::Create(HWND parent, int id) {
    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE);
    m_hwnd = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 10, 10, parent,
                             (HMENU)(INT_PTR)id, inst, this);
    m_sci = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN, 0, 0, 10,
                            10, m_hwnd, (HMENU)1, inst, nullptr);
    m_fn = (void*)SendMessageW(m_sci, SCI_GETDIRECTFUNCTION, 0, 0);
    m_ptr = (intptr_t)SendMessageW(m_sci, SCI_GETDIRECTPOINTER, 0, 0);

    Call(SCI_SETTECHNOLOGY, SC_TECHNOLOGY_DIRECTWRITE);
    Call(SCI_SETIMEINTERACTION, SC_IME_INLINE);   // compose Hangul in place, not in a floating IME window
    Call(SCI_SETPASTECONVERTENDINGS, 1);
    Call(SCI_SETMODEVENTMASK, SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT);
    Call(SCI_USEPOPUP, SC_POPUP_NEVER);
    Call(SCI_SETWRAPMODE, SC_WRAP_WORD);
    Call(SCI_SETWRAPINDENTMODE, SC_WRAPINDENT_SAME);
    Call(SCI_SETHSCROLLBAR, 0);
    Call(SCI_SETINDENTATIONGUIDES, SC_IV_LOOKBOTH);
    Call(SCI_SETMULTIPLESELECTION, 1);
    Call(SCI_SETADDITIONALSELECTIONTYPING, 1);
    Call(SCI_SETMULTIPASTE, SC_MULTIPASTE_EACH);
    Call(SCI_SETVIRTUALSPACEOPTIONS, SCVS_RECTANGULARSELECTION);
    Call(SCI_SETCARETWIDTH, 2);
    Call(SCI_SETCARETLINEVISIBLEALWAYS, 1);
    Call(SCI_SETENDATLASTLINE, 0);
    Call(SCI_SETSCROLLWIDTHTRACKING, 1);

    SetupDocument();
    Call(SCI_SETAUTOMATICFOLD, SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CLICK | SC_AUTOMATICFOLD_CHANGE);
    Call(SCI_SETFOLDFLAGS, SC_FOLDFLAG_LINEAFTER_CONTRACTED);

    // completion list
    Call(SCI_AUTOCSETSEPARATOR, '\n');
    Call(SCI_AUTOCSETORDER, SC_ORDER_CUSTOM);
    Call(SCI_AUTOCSETAUTOHIDE, 0);
    Call(SCI_AUTOCSETIGNORECASE, 1);
    Call(SCI_AUTOCSETCHOOSESINGLE, 0);
    Call(SCI_AUTOCSETCANCELATSTART, 1);
    Call(SCI_AUTOCSETMAXHEIGHT, 10);

    // annotations (compile errors shown under the line)
    Call(SCI_ANNOTATIONSETVISIBLE, ANNOTATION_BOXED);

    // pick the editor font
    m_face = "Consolas";
    HDC dc = GetDC(nullptr);
    LOGFONTW lf = {};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy(lf.lfFaceName, L"D2Coding");
    bool found = false;
    EnumFontFamiliesExW(dc, &lf, [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM p) -> int {
        *(bool*)p = true;
        return 0;
    }, (LPARAM)&found, 0);
    ReleaseDC(nullptr, dc);
    if (found) m_face = "D2Coding";

    SetupStyles();
    SetText(L"");
    SetReadOnly(true);
    return m_hwnd;
}

// Settings that Scintilla stores per document (re-applied to every new document).
void Editor::SetupDocument() {
    Call(SCI_SETCODEPAGE, SC_CP_UTF8);
    Call(SCI_SETEOLMODE, SC_EOL_LF);
    Call(SCI_SETUSETABS, 0);
    Call(SCI_SETTABWIDTH, 2);
    Call(SCI_SETINDENT, 2);
    Call(SCI_SETTABINDENTS, 1);
    Call(SCI_SETBACKSPACEUNINDENTS, 1);
    // LaTeX lexer with folding of \section-like commands and \begin...\end
    Call(SCI_SETILEXER, 0, (intptr_t)lmLatex.Create());
    Call(SCI_SETPROPERTY, (uintptr_t) "fold", (intptr_t) "1");
}

void* Editor::ShowDocument(void* doc, const std::wstring& textIfNew) {
    m_settingText = true;
    Call(SCI_AUTOCCANCEL);
    bool isNew = doc == nullptr;
    if (isNew) doc = (void*)Call(SCI_CREATEDOCUMENT, 0, SC_DOCUMENTOPTION_DEFAULT);  // our reference
    Call(SCI_SETDOCPOINTER, 0, (intptr_t)doc);
    if (isNew) {
        SetupDocument();
        std::string u = WideToUtf8(textIfNew);
        Call(SCI_SETTEXT, 0, (intptr_t)u.c_str());
        Call(SCI_EMPTYUNDOBUFFER);
        Call(SCI_SETSAVEPOINT);
        Call(SCI_GOTOPOS, 0);
    }
    m_issues.clear();
    ApplyIssues();
    m_settingText = false;
    SetReadOnly(false);
    UpdateMargins();
    return doc;
}

void Editor::ReleaseDocument(void* doc) {
    if (!doc) return;
    if ((void*)Call(SCI_GETDOCPOINTER) == doc) ShowEmpty();
    Call(SCI_RELEASEDOCUMENT, 0, (intptr_t)doc);
}

void Editor::ShowEmpty() {
    m_settingText = true;
    Call(SCI_AUTOCCANCEL);
    Call(SCI_SETDOCPOINTER, 0, 0);  // fresh empty document owned by the view
    SetupDocument();
    m_issues.clear();
    m_settingText = false;
    SetReadOnly(true);
    UpdateMargins();
}

void Editor::MarkSaved() { Call(SCI_SETSAVEPOINT); }

Editor::ViewState Editor::GetViewState() {
    ViewState v;
    v.anchor = Call(SCI_GETANCHOR);
    v.caret = Call(SCI_GETCURRENTPOS);
    v.firstLine = Call(SCI_GETFIRSTVISIBLELINE);
    return v;
}

void Editor::SetViewState(const ViewState& v) {
    Call(SCI_SETSEL, v.anchor, v.caret);
    Call(SCI_SETFIRSTVISIBLELINE, v.firstLine);
}

void Editor::SetupStyles() {
    Call(SCI_STYLESETFONT, STYLE_DEFAULT, (intptr_t)m_face.c_str());
    Call(SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, 1100);
    Call(SCI_STYLESETFORE, STYLE_DEFAULT, C_TEXT);
    Call(SCI_STYLESETBACK, STYLE_DEFAULT, C_BG);
    Call(SCI_SETFONTQUALITY, SC_EFF_QUALITY_LCD_OPTIMIZED);
    Call(SCI_STYLECLEARALL);

    auto fore = [this](int style, COLORREF c) { Call(SCI_STYLESETFORE, style, c); };
    fore(SCE_L_COMMAND, C_CMD);
    fore(SCE_L_SHORTCMD, C_CMD);
    fore(SCE_L_TAG, C_ENV);
    fore(SCE_L_TAG2, C_ENV);
    fore(SCE_L_MATH, C_MATH);
    fore(SCE_L_MATH2, C_MATH);
    fore(SCE_L_COMMENT, C_COMMENT);
    fore(SCE_L_COMMENT2, C_COMMENT);
    Call(SCI_STYLESETITALIC, SCE_L_COMMENT, 1);
    Call(SCI_STYLESETITALIC, SCE_L_COMMENT2, 1);
    fore(SCE_L_VERBATIM, C_VERB);
    Call(SCI_STYLESETBACK, SCE_L_VERBATIM, RGB(0xF0, 0xF5, 0xFA));
    fore(SCE_L_SPECIAL, C_SPECIAL);
    fore(SCE_L_CMDOPT, C_OPT);
    fore(SCE_L_ERROR, C_ERR);

    fore(STYLE_LINENUMBER, C_GUTTER_TEXT);
    Call(SCI_STYLESETBACK, STYLE_LINENUMBER, C_GUTTER);
    fore(STYLE_BRACELIGHT, C_CMD);
    Call(SCI_STYLESETBACK, STYLE_BRACELIGHT, theme::AccentSoft);
    Call(SCI_STYLESETBOLD, STYLE_BRACELIGHT, 1);
    fore(STYLE_BRACEBAD, RGB(0xFF, 0xFF, 0xFF));
    Call(SCI_STYLESETBACK, STYLE_BRACEBAD, C_ERR);
    fore(STYLE_INDENTGUIDE, theme::Border);

    for (int s : {STYLE_ANN_ERR, STYLE_ANN_WARN}) {
        Call(SCI_STYLESETFONT, s, (intptr_t) "Malgun Gothic");
        Call(SCI_STYLESETSIZEFRACTIONAL, s, 900);
    }
    fore(STYLE_ANN_ERR, RGB(0xA8, 0x2E, 0x2E));
    Call(SCI_STYLESETBACK, STYLE_ANN_ERR, C_ERR_BG);
    fore(STYLE_ANN_WARN, RGB(0x7A, 0x55, 0x05));
    Call(SCI_STYLESETBACK, STYLE_ANN_WARN, C_WARN_BG);

    Call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET, Alpha(theme::AccentDark, 0xFF));
    Call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_BACK, Alpha(RGB(0xB5, 0xD8, 0xF5), 0xA0));
    Call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_ADDITIONAL_BACK, Alpha(RGB(0xB5, 0xD8, 0xF5), 0x70));
    Call(SCI_SETSELECTIONLAYER, SC_LAYER_UNDER_TEXT);

    // markers: margin symbols + full-line backgrounds
    Call(SCI_MARKERDEFINE, MARK_ERR, SC_MARK_CIRCLE);
    Call(SCI_MARKERSETFORE, MARK_ERR, C_ERR);
    Call(SCI_MARKERSETBACK, MARK_ERR, C_ERR);
    Call(SCI_MARKERDEFINE, MARK_WARN, SC_MARK_CIRCLE);
    Call(SCI_MARKERSETFORE, MARK_WARN, C_WARN);
    Call(SCI_MARKERSETBACK, MARK_WARN, C_WARN);
    Call(SCI_MARKERDEFINE, MARK_ERR_BG, SC_MARK_BACKGROUND);
    Call(SCI_MARKERSETBACK, MARK_ERR_BG, C_ERR_BG);
    Call(SCI_MARKERDEFINE, MARK_WARN_BG, SC_MARK_BACKGROUND);
    Call(SCI_MARKERSETBACK, MARK_WARN_BG, C_WARN_BG);
    Call(SCI_MARKERDEFINE, MARK_FLASH, SC_MARK_BACKGROUND);
    Call(SCI_MARKERSETBACK, MARK_FLASH, C_FLASH_BG);

    // fold markers (box tree)
    struct { int num, sym; } folds[] = {
        {SC_MARKNUM_FOLDEROPEN, SC_MARK_BOXMINUS}, {SC_MARKNUM_FOLDER, SC_MARK_BOXPLUS},
        {SC_MARKNUM_FOLDERSUB, SC_MARK_VLINE}, {SC_MARKNUM_FOLDERTAIL, SC_MARK_LCORNER},
        {SC_MARKNUM_FOLDEREND, SC_MARK_BOXPLUSCONNECTED}, {SC_MARKNUM_FOLDEROPENMID, SC_MARK_BOXMINUSCONNECTED},
        {SC_MARKNUM_FOLDERMIDTAIL, SC_MARK_TCORNER},
    };
    for (auto& f : folds) {
        Call(SCI_MARKERDEFINE, f.num, f.sym);
        Call(SCI_MARKERSETFORE, f.num, RGB(0xFF, 0xFF, 0xFF));
        Call(SCI_MARKERSETBACK, f.num, theme::Faint);
        Call(SCI_MARKERSETBACKSELECTED, f.num, C_CMD);
    }
    Call(SCI_MARKERENABLEHIGHLIGHT, 1);
    Call(SCI_SETFOLDMARGINCOLOUR, 1, C_GUTTER);
    Call(SCI_SETFOLDMARGINHICOLOUR, 1, C_GUTTER);

    Call(SCI_INDICSETSTYLE, IND_ERR, INDIC_SQUIGGLEPIXMAP);
    Call(SCI_INDICSETFORE, IND_ERR, C_ERR);
    Call(SCI_INDICSETSTYLE, IND_WARN, INDIC_SQUIGGLEPIXMAP);
    Call(SCI_INDICSETFORE, IND_WARN, C_WARN);

    UpdateMargins();
}

void Editor::UpdateMargins() {
    int dpi = (int)GetDpiForWindow(m_sci);
    if (!dpi) dpi = 96;
    int lines = (int)Call(SCI_GETLINECOUNT);
    int digits = 3;
    while (lines >= 1000) { digits++; lines /= 10; }
    std::string sample = "_" + std::string(digits, '9');
    int numW = (int)Call(SCI_TEXTWIDTH, STYLE_LINENUMBER, (intptr_t)sample.c_str()) + MulDiv(6, dpi, 96);
    Call(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    Call(SCI_SETMARGINWIDTHN, 0, numW);
    Call(SCI_SETMARGINTYPEN, 1, SC_MARGIN_SYMBOL);
    Call(SCI_SETMARGINMASKN, 1, (1 << MARK_ERR) | (1 << MARK_WARN));
    Call(SCI_SETMARGINWIDTHN, 1, MulDiv(12, dpi, 96));
    Call(SCI_SETMARGINBACKN, 1, C_GUTTER);
    Call(SCI_SETMARGINTYPEN, 2, SC_MARGIN_SYMBOL);
    Call(SCI_SETMARGINMASKN, 2, SC_MASK_FOLDERS);
    Call(SCI_SETMARGINWIDTHN, 2, MulDiv(14, dpi, 96));
    Call(SCI_SETMARGINSENSITIVEN, 2, 1);
    Call(SCI_SETMARGINLEFT, 0, 0);
    Call(SCI_SETMARGINRIGHT, 0, MulDiv(6, dpi, 96));
}

void Editor::OnDpiChanged() { UpdateMargins(); }

LRESULT CALLBACK Editor::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    Editor* self = (Editor*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        self = (Editor*)((CREATESTRUCTW*)lp)->lpCreateParams;
        self->m_hwnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    }
    if (self) return self->Handle(msg, wp, lp);
    return DefWindowProcW(h, msg, wp, lp);
}

// ------------------------------------------------------------------ text access

std::string Editor::Range(intptr_t a, intptr_t b) {
    if (b <= a) return std::string();
    std::string s((size_t)(b - a) + 1, '\0');
    Sci_TextRangeFull tr;
    tr.chrg.cpMin = a;
    tr.chrg.cpMax = b;
    tr.lpstrText = &s[0];
    intptr_t n = Call(SCI_GETTEXTRANGEFULL, 0, (intptr_t)&tr);
    s.resize((size_t)std::max<intptr_t>(0, n));
    return s;
}

void Editor::SetText(const std::wstring& textLF) {
    m_settingText = true;
    bool ro = Call(SCI_GETREADONLY) != 0;
    Call(SCI_SETREADONLY, 0);
    Call(SCI_AUTOCCANCEL);
    std::string u = WideToUtf8(textLF);
    Call(SCI_SETTEXT, 0, (intptr_t)u.c_str());
    Call(SCI_EMPTYUNDOBUFFER);
    Call(SCI_SETSAVEPOINT);
    Call(SCI_GOTOPOS, 0);
    Call(SCI_SETREADONLY, ro);
    m_issues.clear();
    ApplyIssues();
    Call(SCI_MARKERDELETEALL, MARK_FLASH);
    m_settingText = false;
    UpdateMargins();
}

std::wstring Editor::GetText() {
    intptr_t n = Call(SCI_GETLENGTH);
    std::string s((size_t)n + 1, '\0');
    Call(SCI_GETTEXT, (uintptr_t)n + 1, (intptr_t)&s[0]);
    s.resize((size_t)n);
    std::wstring w = Utf8ToWide(s);
    w.erase(std::remove(w.begin(), w.end(), L'\r'), w.end());
    return w;
}

void Editor::SetReadOnly(bool ro) {
    Call(SCI_SETREADONLY, ro);
    // Caret-line highlight only while editable. (SCI_SETCARETLINEVISIBLE would reset the colour to legacy yellow.)
    if (ro) Call(SCI_RESETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK);
    else Call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, Alpha(RGB(0xEE, 0xF6, 0xFD), 0xFF));
}

int Editor::LineCount() { return (int)Call(SCI_GETLINECOUNT); }

void Editor::GetCaret(int& line1, int& col1) {
    intptr_t pos = Call(SCI_GETCURRENTPOS);
    intptr_t line = Call(SCI_LINEFROMPOSITION, pos);
    line1 = (int)line + 1;
    col1 = (int)Call(SCI_COUNTCHARACTERS, Call(SCI_POSITIONFROMLINE, line), pos) + 1;
}

std::wstring Editor::SelectedText() {
    return Utf8ToWide(Range(Call(SCI_GETSELECTIONSTART), Call(SCI_GETSELECTIONEND)));
}

// ------------------------------------------------------------------ navigation / editing

void Editor::JumpToLine(int line1, bool flash) {
    int line = std::max(0, std::min((int)Call(SCI_GETLINECOUNT) - 1, line1 - 1));
    Call(SCI_ENSUREVISIBLEENFORCEPOLICY, line);
    Call(SCI_GOTOLINE, line);
    intptr_t vis = Call(SCI_VISIBLEFROMDOCLINE, line);
    intptr_t screen = Call(SCI_LINESONSCREEN);
    Call(SCI_SETFIRSTVISIBLELINE, std::max<intptr_t>(0, vis - screen / 3));
    if (flash) {
        Call(SCI_MARKERDELETEALL, MARK_FLASH);
        Call(SCI_MARKERADD, line, MARK_FLASH);
        SetTimer(m_hwnd, TIMER_FLASH, 1400, nullptr);
    }
    SetFocus(m_sci);
}

void Editor::InsertTemplate(const std::wstring& tpl) {
    if (Call(SCI_GETREADONLY)) return;
    intptr_t a = Call(SCI_GETSELECTIONSTART), b = Call(SCI_GETSELECTIONEND);
    std::wstring sel = Utf8ToWide(Range(a, b));
    intptr_t line = Call(SCI_LINEFROMPOSITION, a);
    std::wstring indent = Utf8ToWide(Range(Call(SCI_POSITIONFROMLINE, line), Call(SCI_GETLINEINDENTPOSITION, line)));
    std::wstring s = ::ReplaceAll(tpl, L"\n", L"\n" + indent);
    s = ::ReplaceAll(s, L"{SEL}", sel);
    size_t idx = s.find(CUR);
    if (idx != std::wstring::npos) s.erase(idx, 1);
    std::string u = WideToUtf8(s);
    Call(SCI_SETTARGETRANGE, a, b);
    Call(SCI_REPLACETARGET, (uintptr_t)u.size(), (intptr_t)u.c_str());
    intptr_t caret = a + (intptr_t)(idx == std::wstring::npos ? u.size() : WideToUtf8(s.substr(0, idx)).size());
    Call(SCI_SETSEL, caret, caret);
    SetFocus(m_sci);
}

void Editor::Wrap(const std::wstring& before, const std::wstring& after) {
    InsertTemplate(before + L"{SEL}" + std::wstring(1, CUR) + after);
}

void Editor::ToggleComment() {
    if (Call(SCI_GETREADONLY)) return;
    intptr_t a = Call(SCI_GETSELECTIONSTART), b = Call(SCI_GETSELECTIONEND);
    intptr_t l1 = Call(SCI_LINEFROMPOSITION, a), l2 = Call(SCI_LINEFROMPOSITION, b);
    if (b > a && b == Call(SCI_POSITIONFROMLINE, l2) && l2 > l1) l2--;
    std::vector<std::wstring> lines;
    for (intptr_t l = l1; l <= l2; l++)
        lines.push_back(Utf8ToWide(Range(Call(SCI_POSITIONFROMLINE, l), Call(SCI_GETLINEENDPOSITION, l))));
    bool all = true, any = false;
    for (auto& l : lines) {
        std::wstring t = Trim(l);
        if (t.empty()) continue;
        any = true;
        if (t[0] != L'%') all = false;
    }
    if (!any) all = false;
    std::wstring block;
    for (size_t i = 0; i < lines.size(); i++) {
        std::wstring l = lines[i];
        size_t ws = l.find_first_not_of(L" \t");
        if (all) {
            if (ws != std::wstring::npos && l[ws] == L'%') l.erase(ws, (ws + 1 < l.size() && l[ws + 1] == L' ') ? 2 : 1);
        } else if (ws != std::wstring::npos) {
            l.insert(0, L"% ");
        }
        if (i) block += L"\n";
        block += l;
    }
    std::string u = WideToUtf8(block);
    intptr_t s = Call(SCI_POSITIONFROMLINE, l1);
    Call(SCI_SETTARGETRANGE, s, Call(SCI_GETLINEENDPOSITION, l2));
    Call(SCI_REPLACETARGET, (uintptr_t)u.size(), (intptr_t)u.c_str());
    Call(SCI_SETSEL, s, s + (intptr_t)u.size());
}

void Editor::FoldAll(bool expand) { Call(SCI_FOLDALL, expand ? SC_FOLDACTION_EXPAND : SC_FOLDACTION_CONTRACT); }

void Editor::AutoIndent() {
    intptr_t pos = Call(SCI_GETCURRENTPOS);
    intptr_t line = Call(SCI_LINEFROMPOSITION, pos);
    if (line == 0) return;
    intptr_t indent = Call(SCI_GETLINEINDENTATION, line - 1);
    if (indent <= 0) return;
    Call(SCI_SETLINEINDENTATION, line, indent);
    Call(SCI_GOTOPOS, Call(SCI_GETLINEINDENTPOSITION, line));
}

void Editor::UpdateBraces() {
    intptr_t pos = Call(SCI_GETCURRENTPOS);
    auto isBrace = [](int c) { return c == '{' || c == '}' || c == '[' || c == ']'; };
    intptr_t p = -1;
    if (pos > 0 && isBrace((int)Call(SCI_GETCHARAT, pos - 1))) p = pos - 1;
    else if (isBrace((int)Call(SCI_GETCHARAT, pos))) p = pos;
    if (p < 0) {
        Call(SCI_BRACEHIGHLIGHT, (uintptr_t)-1, -1);
        return;
    }
    intptr_t m = Call(SCI_BRACEMATCH, p, 0);
    if (m >= 0) Call(SCI_BRACEHIGHLIGHT, p, m);
    else Call(SCI_BRACEBADLIGHT, p);
}

void Editor::Undo() { Call(SCI_UNDO); }
void Editor::Redo() { Call(SCI_REDO); }
void Editor::Cut() { Call(SCI_CUT); }
void Editor::Copy() { Call(SCI_COPY); }
void Editor::Paste() { Call(SCI_PASTE); }
void Editor::SelectAll() { Call(SCI_SELECTALL); }

// ------------------------------------------------------------------ issues

void Editor::SetIssues(const std::map<int, LineIssue>& lines) {
    m_issues = lines;
    ApplyIssues();
}

void Editor::SetAnnotationsVisible(bool on) {
    m_annotations = on;
    ApplyIssues();
}

void Editor::ApplyIssues() {
    for (int m : {MARK_ERR, MARK_WARN, MARK_ERR_BG, MARK_WARN_BG}) Call(SCI_MARKERDELETEALL, m);
    intptr_t len = Call(SCI_GETLENGTH);
    for (int ind : {IND_ERR, IND_WARN}) {
        Call(SCI_SETINDICATORCURRENT, ind);
        Call(SCI_INDICATORCLEARRANGE, 0, len);
    }
    Call(SCI_ANNOTATIONCLEARALL);
    intptr_t count = Call(SCI_GETLINECOUNT);
    for (auto& kv : m_issues) {
        intptr_t line = kv.first - 1;
        if (line < 0 || line >= count) continue;
        bool err = kv.second.type == 0;
        Call(SCI_MARKERADD, line, err ? MARK_ERR : MARK_WARN);
        Call(SCI_MARKERADD, line, err ? MARK_ERR_BG : MARK_WARN_BG);
        intptr_t s = Call(SCI_GETLINEINDENTPOSITION, line), e = Call(SCI_GETLINEENDPOSITION, line);
        if (e > s) {
            Call(SCI_SETINDICATORCURRENT, err ? IND_ERR : IND_WARN);
            Call(SCI_INDICATORFILLRANGE, s, e - s);
        }
        if (m_annotations && !kv.second.message.empty()) {
            std::string u = WideToUtf8((err ? L"오류: " : L"경고: ") + kv.second.message);
            Call(SCI_ANNOTATIONSETTEXT, line, (intptr_t)u.c_str());
            Call(SCI_ANNOTATIONSETSTYLE, line, err ? STYLE_ANN_ERR : STYLE_ANN_WARN);
        }
    }
}

// ------------------------------------------------------------------ find / replace

void Editor::SetSearchTarget(intptr_t a, intptr_t b, bool matchCase, bool wholeWord, bool regex) {
    int flags = (matchCase ? SCFIND_MATCHCASE : 0) | (wholeWord ? SCFIND_WHOLEWORD : 0) |
                (regex ? (SCFIND_REGEXP | SCFIND_CXX11REGEX) : 0);
    Call(SCI_SETSEARCHFLAGS, flags);
    Call(SCI_SETTARGETRANGE, a, b);
}

bool Editor::Find(const std::wstring& what, bool down, bool matchCase, bool wholeWord, bool regex, bool wrap) {
    if (what.empty()) return false;
    std::string w = WideToUtf8(what);
    intptr_t a = Call(SCI_GETSELECTIONSTART), b = Call(SCI_GETSELECTIONEND), len = Call(SCI_GETLENGTH);
    if (down) SetSearchTarget(b, len, matchCase, wholeWord, regex);
    else SetSearchTarget(a, 0, matchCase, wholeWord, regex);
    intptr_t r = Call(SCI_SEARCHINTARGET, w.size(), (intptr_t)w.c_str());
    if (r < 0 && wrap) {
        if (down) SetSearchTarget(0, len, matchCase, wholeWord, regex);
        else SetSearchTarget(len, 0, matchCase, wholeWord, regex);
        r = Call(SCI_SEARCHINTARGET, w.size(), (intptr_t)w.c_str());
    }
    if (r < 0) return false;
    intptr_t s = Call(SCI_GETTARGETSTART), e = Call(SCI_GETTARGETEND);
    Call(SCI_ENSUREVISIBLEENFORCEPOLICY, Call(SCI_LINEFROMPOSITION, s));
    Call(SCI_SETSEL, s, e);
    Call(SCI_SCROLLRANGE, e, s);
    return true;
}

bool Editor::ReplaceCurrent(const std::wstring& what, const std::wstring& with, bool matchCase, bool wholeWord,
                            bool regex) {
    if (what.empty() || Call(SCI_GETREADONLY)) return false;
    std::string w = WideToUtf8(what), rep = WideToUtf8(with);
    intptr_t a = Call(SCI_GETSELECTIONSTART), b = Call(SCI_GETSELECTIONEND);
    if (b > a) {
        // Replace only if the selection itself is a match.
        SetSearchTarget(a, b, matchCase, wholeWord, regex);
        intptr_t r = Call(SCI_SEARCHINTARGET, w.size(), (intptr_t)w.c_str());
        if (r == a && Call(SCI_GETTARGETEND) == b) {
            if (regex) Call(SCI_REPLACETARGETRE, rep.size(), (intptr_t)rep.c_str());
            else Call(SCI_REPLACETARGET, rep.size(), (intptr_t)rep.c_str());
            intptr_t e = Call(SCI_GETTARGETEND);
            Call(SCI_SETSEL, e, e);
        }
    }
    return Find(what, true, matchCase, wholeWord, regex);
}

int Editor::ReplaceAll(const std::wstring& what, const std::wstring& with, bool matchCase, bool wholeWord, bool regex) {
    if (what.empty() || Call(SCI_GETREADONLY)) return 0;
    std::string w = WideToUtf8(what), rep = WideToUtf8(with);
    int count = 0;
    intptr_t pos = 0;
    Call(SCI_BEGINUNDOACTION);
    for (;;) {
        intptr_t len = Call(SCI_GETLENGTH);
        if (pos > len) break;
        SetSearchTarget(pos, len, matchCase, wholeWord, regex);
        intptr_t r = Call(SCI_SEARCHINTARGET, w.size(), (intptr_t)w.c_str());
        if (r < 0) break;
        intptr_t matchLen = Call(SCI_GETTARGETEND) - r;
        if (regex) Call(SCI_REPLACETARGETRE, rep.size(), (intptr_t)rep.c_str());
        else Call(SCI_REPLACETARGET, rep.size(), (intptr_t)rep.c_str());
        pos = Call(SCI_GETTARGETEND);
        if (matchLen == 0) pos = Call(SCI_POSITIONAFTER, pos);  // avoid looping on empty regex matches
        if (++count > 100000) break;
    }
    Call(SCI_ENDUNDOACTION);
    return count;
}

// ------------------------------------------------------------------ completion

void Editor::ShowCompletion(bool explicitRequest) { UpdateCompletion(explicitRequest); }

void Editor::UpdateCompletion(bool explicitRequest) {
    static const std::wregex reRef(LR"(\\(?:ref|eqref|autoref|cref|Cref|pageref|nameref|vref)\{([^}]*)$)");
    static const std::wregex reCite(
        LR"(\\(?:cite|citep|citet|parencite|textcite|autocite|footcite|nocite)(?:\[[^\]]*\])*\{(?:[^}]*,\s*)?([^},\s]*)$)");
    static const std::wregex reBegin(LR"(\\begin\{([A-Za-z*]*)$)");
    static const std::wregex reCmd(LR"(\\([A-Za-z]+)$)");

    if (Call(SCI_GETREADONLY) || Call(SCI_GETSELECTIONEMPTY) == 0) {
        Call(SCI_AUTOCCANCEL);
        return;
    }
    intptr_t pos = Call(SCI_GETCURRENTPOS);
    intptr_t lineStart = Call(SCI_POSITIONFROMLINE, Call(SCI_LINEFROMPOSITION, pos));
    std::wstring before = Utf8ToWide(Range(lineStart, pos));
    std::wsmatch m;
    std::wstring typed;
    m_items.clear();
    auto self = [](const std::wstring& s) { return s; };
    if (std::regex_search(before, m, reRef)) {
        typed = m[1].str();
        for (auto& l : Rank(getLabels ? getLabels() : std::vector<std::wstring>(), typed, self))
            m_items.push_back({l, l, -1, 2});
    } else if (std::regex_search(before, m, reCite)) {
        typed = m[1].str();
        for (auto& k : Rank(getCiteKeys ? getCiteKeys() : std::vector<std::wstring>(), typed, self))
            m_items.push_back({k, k, -1, 2});
    } else if (std::regex_search(before, m, reBegin)) {
        typed = m[1].str();
        std::vector<std::wstring> envs(std::begin(kEnvironments), std::end(kEnvironments));
        for (auto& e : Rank(envs, typed, self)) m_items.push_back({e, e, -1, 1});
    } else if (std::regex_search(before, m, reCmd)) {
        typed = m[1].str();
        std::vector<std::wstring> cmds(std::begin(kCommands), std::end(kCommands));
        auto key = [](const std::wstring& s) {
            size_t i = 0;
            while (i < s.size() && IsAsciiAlpha(s[i])) i++;
            return s.substr(0, i);
        };
        for (auto& c : Rank(cmds, typed, key)) {
            Completion it;
            size_t hash = c.find(L'#');
            it.insert = c;
            if (hash != std::wstring::npos) it.insert.erase(hash, 1);
            it.cursor = hash == std::wstring::npos ? -1 : (int)hash;
            it.display = it.insert;
            it.kind = 0;
            m_items.push_back(it);
        }
    }
    if (m_items.empty() ||
        (!explicitRequest && m_items.size() == 1 && m_items[0].insert == typed)) {
        Call(SCI_AUTOCCANCEL);
        return;
    }
    std::string typedU = WideToUtf8(typed);
    m_compFrom = pos - (intptr_t)typedU.size();
    std::string list;
    for (size_t i = 0; i < m_items.size(); i++) {
        if (i) list += '\n';
        list += WideToUtf8(m_items[i].display);
    }
    Call(SCI_AUTOCSHOW, typedU.size(), (intptr_t)list.c_str());
}

void Editor::AcceptCompletion(int index) {
    if (index < 0 || index >= (int)m_items.size()) return;
    Completion it = m_items[index];
    intptr_t pos = Call(SCI_GETCURRENTPOS);
    std::string ins = WideToUtf8(it.insert);
    intptr_t caret;
    if (it.kind == 1) {
        intptr_t end = pos;
        if (Call(SCI_GETCHARAT, end) == '}') end++;
        intptr_t line = Call(SCI_LINEFROMPOSITION, pos);
        std::string indent = Range(Call(SCI_POSITIONFROMLINE, line), Call(SCI_GETLINEINDENTPOSITION, line));
        std::string body = (it.insert == L"itemize" || it.insert == L"enumerate") ? "\\item " : "";
        std::string text = ins + "}\n" + indent + "  " + body + "\n" + indent + "\\end{" + ins + "}";
        Call(SCI_SETTARGETRANGE, m_compFrom, end);
        Call(SCI_REPLACETARGET, text.size(), (intptr_t)text.c_str());
        caret = m_compFrom + (intptr_t)(ins.size() + 2 + indent.size() + 2 + body.size());
    } else {
        Call(SCI_SETTARGETRANGE, m_compFrom, pos);
        Call(SCI_REPLACETARGET, ins.size(), (intptr_t)ins.c_str());
        caret = m_compFrom + (it.cursor >= 0 ? (intptr_t)WideToUtf8(it.insert.substr(0, it.cursor)).size()
                                             : (intptr_t)ins.size());
    }
    Call(SCI_SETSEL, caret, caret);
}

// ------------------------------------------------------------------ messages

void Editor::ContextMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    bool ro = Call(SCI_GETREADONLY) != 0;
    bool sel = Call(SCI_GETSELECTIONEMPTY) == 0;
    UINT canEdit = ro ? MF_GRAYED : 0;
    AppendMenuW(m, MF_STRING | (Call(SCI_CANUNDO) && !ro ? 0 : MF_GRAYED), 1, L"실행 취소\tCtrl+Z");
    AppendMenuW(m, MF_STRING | (Call(SCI_CANREDO) && !ro ? 0 : MF_GRAYED), 2, L"다시 실행\tCtrl+Y");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (sel ? canEdit : MF_GRAYED), 3, L"잘라내기\tCtrl+X");
    AppendMenuW(m, MF_STRING | (sel ? 0 : MF_GRAYED), 4, L"복사\tCtrl+C");
    AppendMenuW(m, MF_STRING | (Call(SCI_CANPASTE) && !ro ? 0 : MF_GRAYED), 5, L"붙여넣기\tCtrl+V");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | canEdit, 7, L"주석 토글\tCtrl+/");
    AppendMenuW(m, MF_STRING, 8, L"모두 접기");
    AppendMenuW(m, MF_STRING, 9, L"모두 펼치기");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 6, L"모두 선택\tCtrl+A");
    if (x == -1 && y == -1) {
        intptr_t pos = Call(SCI_GETCURRENTPOS);
        POINT pt = {(LONG)Call(SCI_POINTXFROMPOSITION, 0, pos),
                    (LONG)(Call(SCI_POINTYFROMPOSITION, 0, pos) + Call(SCI_TEXTHEIGHT, 0))};
        ClientToScreen(m_sci, &pt);
        x = pt.x;
        y = pt.y;
    }
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, m_hwnd, nullptr);
    DestroyMenu(m);
    switch (cmd) {
    case 1: Undo(); break;
    case 2: Redo(); break;
    case 3: Cut(); break;
    case 4: Copy(); break;
    case 5: Paste(); break;
    case 6: SelectAll(); break;
    case 7: ToggleComment(); break;
    case 8: FoldAll(false); break;
    case 9: FoldAll(true); break;
    }
}

void Editor::OnNotify(void* p) {
    SCNotification* n = (SCNotification*)p;
    switch (n->nmhdr.code) {
    case SCN_MODIFIED:
        if (m_settingText) break;
        if (n->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) {
            if (n->linesAdded) UpdateMargins();
            if (onChange) onChange();
        }
        break;
    case SCN_UPDATEUI:
        if (n->updated & (SC_UPDATE_SELECTION | SC_UPDATE_CONTENT)) {
            UpdateBraces();
            if (onCaretMove) onCaretMove();
        }
        break;
    case SCN_CHARADDED: {
        int ch = n->ch;
        if (ch == '\n') {
            AutoIndent();
        } else if (IsAsciiAlpha(ch) || ch == '{' || ch == ',') {
            UpdateCompletion(false);
        } else if (Call(SCI_AUTOCACTIVE)) {
            Call(SCI_AUTOCCANCEL);
        }
        break;
    }
    case SCN_AUTOCSELECTION: {
        // Do our own insertion (cursor placement, \end{...}) instead of Scintilla's plain text insert.
        int idx = (int)Call(SCI_AUTOCGETCURRENT);
        Call(SCI_AUTOCCANCEL);
        PostMessageW(m_hwnd, WM_APP_ACCEPT, (WPARAM)idx, 0);
        break;
    }
    case SCN_ZOOM:
        UpdateMargins();
        break;
    case SCN_SAVEPOINTLEFT:
    case SCN_SAVEPOINTREACHED:
        if (!m_settingText && onModifiedChanged) onModifiedChanged(n->nmhdr.code == SCN_SAVEPOINTLEFT);
        break;
    }
}

LRESULT Editor::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE: {
        RECT rc;
        GetClientRect(m_hwnd, &rc);
        MoveWindow(m_sci, 0, 0, rc.right, rc.bottom, TRUE);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SETFOCUS:
        SetFocus(m_sci);
        return 0;
    case WM_NOTIFY: {
        NMHDR* hdr = (NMHDR*)lp;
        if (hdr->hwndFrom == m_sci) OnNotify((void*)lp);
        return 0;
    }
    case WM_CONTEXTMENU:
        ContextMenu((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_APP_ACCEPT:
        AcceptCompletion((int)wp);
        return 0;
    case WM_TIMER:
        if (wp == TIMER_FLASH) {
            KillTimer(m_hwnd, TIMER_FLASH);
            Call(SCI_MARKERDELETEALL, MARK_FLASH);
        }
        return 0;
    case WM_DPICHANGED_AFTERPARENT:
        UpdateMargins();
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}
