// TeX 조판기 — native Windows LaTeX editor
// Win32 + Scintilla editor with document tabs, latexmk compile, Ghostscript-rendered PDF preview, SyncTeX.

#include "util.h"
#include "process.h"
#include "logparse.h"
#include "editor.h"
#include "latexdocs.h"
#include "pdfview.h"
#include "tabbar.h"
#include "theme.h"
#include "resource.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <algorithm>
#include <map>
#include <regex>
#include <set>
#include <atomic>
#include <cstring>
namespace Gdiplus {
using std::max;
using std::min;
}
#include <objidl.h>
#include <gdiplus.h>

static const wchar_t* kAppName = L"TeX 조판기";
static const wchar_t* kMainClass = L"TeXJopanMain";
static const UINT WM_APP_COMPILED = WM_APP + 1;
static const UINT WM_APP_DISK = WM_APP + 3;  // something in the workspace folder changed on disk
static const UINT_PTR TIMER_AUTO = 1, TIMER_OUTLINE = 2, TIMER_FONTS = 3, TIMER_DISK = 4;
static const wchar_t CUR = 0x2038;

enum {
    IDC_EDITOR = 100, IDC_PDF, IDC_FILES, IDC_OUTLINE, IDC_ISSUES, IDC_STATUS, IDC_COMPILE, IDC_ENGINE, IDC_MAIN,
    IDC_AUTO, IDC_BOLD, IDC_ITALIC, IDC_MATH, IDC_INSERT, IDC_ZOOMOUT, IDC_ZOOMIN, IDC_FIT, IDC_SYNC, IDC_OPENPDF,
    IDC_LBL_FILES, IDC_LBL_OUTLINE, IDC_LBL_ZOOM, IDC_LBL_MAIN, IDC_LBL_ENGINE, IDC_TABS, IDC_NEWFILE,

    ID_FILE_NEW = 1000, ID_FILE_OPENFOLDER, ID_FILE_SAVE, ID_FILE_ADDIMAGE, ID_FILE_REFRESH, ID_FILE_EXPLORER,
    ID_FILE_EXIT, ID_FILE_CLOSETAB, ID_TAB_NEXT, ID_TAB_PREV,
    ID_EDIT_UNDO = 1020, ID_EDIT_REDO, ID_EDIT_CUT, ID_EDIT_COPY, ID_EDIT_PASTE, ID_EDIT_SELALL, ID_EDIT_FIND,
    ID_EDIT_FINDNEXT, ID_EDIT_FINDPREV, ID_EDIT_REPLACE, ID_EDIT_COMMENT, ID_EDIT_COMPLETE, ID_EDIT_FOLDALL, ID_EDIT_UNFOLDALL,
    ID_FMT_BOLD = 1040, ID_FMT_ITALIC, ID_FMT_MATH,
    ID_SNIP_BASE = 1100,
    ID_BUILD_COMPILE = 1200, ID_BUILD_XE, ID_BUILD_LUA, ID_BUILD_PDF, ID_BUILD_AUTO, ID_BUILD_CLEAN, ID_BUILD_LOG,
    ID_VIEW_SYNC = 1300, ID_VIEW_ZOOMIN, ID_VIEW_ZOOMOUT, ID_VIEW_FIT, ID_VIEW_ISSUES, ID_VIEW_OPENPDF, ID_VIEW_ANNOT,
    ID_HELP_KEYS = 1400, ID_HELP_ABOUT,
};

struct Snippet {
    const wchar_t* label;
    const wchar_t* tpl;
};
// "{SEL}" = current selection, U+2038 = caret position afterwards
static const Snippet kSnippets[] = {
    {L"절\t\\section", L"\\section{{SEL}\u2038}\n"},
    {L"소절\t\\subsection", L"\\subsection{{SEL}\u2038}\n"},
    {L"번호 붙은 수식\tequation", L"\\begin{equation}\n  {SEL}\u2038\n  \\label{eq:}\n\\end{equation}"},
    {L"정렬 수식\talign", L"\\begin{align}\n  {SEL}\u2038 &=  \\\\\n    &= \n\\end{align}"},
    {L"글머리표 목록\titemize", L"\\begin{itemize}\n  \\item {SEL}\u2038\n  \\item \n\\end{itemize}"},
    {L"번호 목록\tenumerate", L"\\begin{enumerate}\n  \\item {SEL}\u2038\n  \\item \n\\end{enumerate}"},
    {L"그림\tfigure",
     L"\\begin{figure}[htbp]\n  \\centering\n  \\includegraphics[width=0.8\\linewidth]{\u2038{SEL}}\n  \\caption{}\n  "
     L"\\label{fig:}\n\\end{figure}"},
    {L"표\ttable (booktabs)",
     L"\\begin{table}[htbp]\n  \\centering\n  \\caption{\u2038}\n  \\label{tab:}\n  \\begin{tabular}{lcr}\n    "
     L"\\toprule\n    항목 & 값 & 비고 \\\\\n    \\midrule\n    {SEL} &  &  \\\\\n    \\bottomrule\n  "
     L"\\end{tabular}\n\\end{table}"},
    {L"각주\t\\footnote", L"\\footnote{{SEL}\u2038}"},
    {L"쪽 나눔\t\\newpage", L"\\newpage\n\u2038"},
};

struct FileEntry {
    std::wstring rel;
    bool text = false;
    bool root = false;
};

// Last-write time and size of a file, to notice when another program changed it.
struct DiskStamp {
    ULONGLONG time = 0, size = 0;
    bool exists = false;
    bool operator==(const DiskStamp& o) const { return time == o.time && size == o.size && exists == o.exists; }
};

struct Buffer {
    std::wstring text;  // '\n' line endings; stale while the buffer is open in the editor
    bool bom = false, crlf = false, dirty = false;
    void* doc = nullptr;           // Scintilla document while the file has a tab (keeps undo history)
    bool needSavePoint = false;    // saved while not shown: move the document's save point when shown
    bool reloadPending = false;    // `text` was reloaded from disk while `doc` was not shown
    DiskStamp disk;                // the file as last loaded or saved
    Editor::ViewState view;        // caret / scroll position to restore when switching back
};

struct CompileJob {
    HWND hwnd;
    std::wstring latexmk, args, dir, log, pdf;
    std::wstring target;  // workspace-relative document being compiled
    ProcResult r;
    std::string logBytes;
    bool pdfExists = false;
};

// ------------------------------------------------------------------ application state

struct App {
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr;
    HWND status = nullptr, files = nullptr, outline = nullptr, issues = nullptr;
    HWND btnCompile = nullptr, cbEngine = nullptr, chkAuto = nullptr;
    HWND btnBold = nullptr, btnItalic = nullptr, btnMath = nullptr, btnInsert = nullptr;
    HWND btnZoomOut = nullptr, btnZoomIn = nullptr, btnFit = nullptr, btnSync = nullptr, btnOpenPdf = nullptr;
    HWND lblFiles = nullptr, lblOutline = nullptr, lblZoom = nullptr, lblMain = nullptr, lblEngine = nullptr;
    HWND btnNewFile = nullptr;
    HMENU menu = nullptr, snippetMenu = nullptr;
    HACCEL accel = nullptr;
    HFONT uiFont = nullptr, headerFont = nullptr, boldFont = nullptr, italicFont = nullptr;
    HBRUSH brChrome = nullptr, brSidebar = nullptr, brStrip = nullptr;
    HIMAGELIST treeImages = nullptr;
    HWND hotButton = nullptr;
    std::vector<int> toolbarSeps;  // x positions of separators in the toolbar
    RECT sideRect = {}, pdfBarRect = {};
    int toolbarH = 0;
    int dpi = 96;
    Editor editor;
    PdfView pdf;
    TabBar tabs;

    std::wstring settingsPath;
    std::wstring workspace;
    std::vector<FileEntry> fileList;
    std::vector<HTREEITEM> fileItems;          // tree item per fileList entry
    std::vector<std::wstring> folderPaths;     // tree folders (lParam = -1 - index)
    std::set<std::wstring> collapsedFolders;
    bool treeBusy = false;                     // ignore selection notifications we cause
    std::map<std::wstring, Buffer> buffers;
    std::wstring current, mainRel;
    int engine = 0;  // 0 xelatex, 1 lualatex, 2 pdflatex
    bool autoCompile = false;
    bool compiling = false, pendingCompile = false;
    std::vector<Issue> issueList;
    std::vector<int> outlineLines;
    bool showIssues = true;
    int pdfW96 = 520;  // PDF pane width at 96 dpi
    int sideW96 = 200;
    bool dragging = false;
    RECT splitter = {};

    std::wstring latexmk, synctex, gs, fcList;
    std::vector<std::wstring> fonts;          // font families for completion (fc-list)
    bool fontsLoading = false, fontsRescan = false;

    HWND findDlg = nullptr;
} g;

static int S(int v) { return MulDiv(v, g.dpi, 96); }

static void SetStatusPart(int part, const std::wstring& text) {
    SendMessageW(g.status, SB_SETTEXTW, part | SBT_NOBORDERS, (LPARAM)text.c_str());
}
static void SetStatus(const std::wstring& text) { SetStatusPart(0, L"  " + text); }

// ------------------------------------------------------------------ settings

static std::wstring IniGet(const wchar_t* key, const wchar_t* def) {
    wchar_t buf[2048];
    GetPrivateProfileStringW(L"app", key, def, buf, 2048, g.settingsPath.c_str());
    return buf;
}
static int IniGetInt(const wchar_t* key, int def) {
    return GetPrivateProfileIntW(L"app", key, def, g.settingsPath.c_str());
}
static void IniSet(const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(L"app", key, v.c_str(), g.settingsPath.c_str());
}

// ------------------------------------------------------------------ helpers

static bool IsTextExt(const std::wstring& e) {
    static const wchar_t* exts[] = {L"tex", L"bib", L"sty", L"cls", L"bst", L"txt", L"md", L"ltx", L"dtx"};
    for (auto x : exts)
        if (e == x) return true;
    return false;
}
static bool IsAssetExt(const std::wstring& e) {
    static const wchar_t* exts[] = {L"png", L"jpg", L"jpeg", L"pdf", L"eps", L"svg", L"gif"};
    for (auto x : exts)
        if (e == x) return true;
    return false;
}

static std::wstring AbsOf(const std::wstring& rel) { return JoinPath(g.workspace, ToNative(rel)); }

static DiskStamp StampOf(const std::wstring& rel) {
    DiskStamp s;
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(AbsOf(rel).c_str(), GetFileExInfoStandard, &a)) return s;
    s.exists = true;
    s.time = ((ULONGLONG)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
    s.size = ((ULONGLONG)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    return s;
}

static std::wstring MainDirRel() { return g.mainRel.empty() ? std::wstring() : DirName(g.mainRel); }

static std::wstring MainBuildDir() { return JoinPath(DirName(AbsOf(g.mainRel)), L".build"); }

static std::wstring MainPdf() {
    std::wstring base = BaseName(g.mainRel);
    base = base.substr(0, base.find_last_of(L'.'));
    return JoinPath(MainBuildDir(), base + L".pdf");
}
static std::wstring MainLog() {
    std::wstring base = BaseName(g.mainRel);
    base = base.substr(0, base.find_last_of(L'.'));
    return JoinPath(MainBuildDir(), base + L".log");
}

static std::wstring BufferText(const std::wstring& rel) {
    if (rel == g.current) return g.editor.GetText();
    auto it = g.buffers.find(rel);
    return it == g.buffers.end() ? std::wstring() : it->second.text;
}

static bool AnyDirty() {
    for (auto& kv : g.buffers)
        if (kv.second.dirty) return true;
    return false;
}

static void UpdateTitle() {
    std::wstring t;
    if (!g.current.empty()) {
        t = g.current;
        auto it = g.buffers.find(g.current);
        if (it != g.buffers.end() && it->second.dirty) t += L" ●";
        t += L" — ";
    }
    t += kAppName;
    if (!g.workspace.empty()) t += L"  [" + g.workspace + L"]";
    SetWindowTextW(g.hwnd, t.c_str());
}

// ------------------------------------------------------------------ workspace / files

static void ScanDir(const std::wstring& dir, std::vector<FileEntry>& out) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> subdirs;
    do {
        std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (name[0] != L'.' && !(fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) subdirs.push_back(name);
            continue;
        }
        std::wstring full = JoinPath(dir, name);
        std::wstring ext = ExtOf(name);
        if (!IsTextExt(ext) && !IsAssetExt(ext)) continue;
        FileEntry e;
        e.rel = RelativeTo(full, g.workspace);
        e.text = IsTextExt(ext);
        out.push_back(e);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(subdirs.begin(), subdirs.end());
    for (auto& s : subdirs) ScanDir(JoinPath(dir, s), out);
}

static bool HasDocumentClass(const std::wstring& text) {
    size_t pos = 0;
    while (pos < text.size()) {
        size_t e = text.find(L'\n', pos);
        if (e == std::wstring::npos) e = text.size();
        size_t i = pos;
        while (i < e && (text[i] == L' ' || text[i] == L'\t')) i++;
        if (text.compare(i, 14, L"\\documentclass") == 0) return true;
        pos = e + 1;
    }
    return false;
}

// ---- file tree ----

enum { ICON_FOLDER, ICON_FOLDER_OPEN, ICON_TEX, ICON_BIB, ICON_STY, ICON_IMAGE, ICON_PDF, ICON_OTHER, ICON_COUNT };

static int IconFor(const std::wstring& rel) {
    std::wstring e = ExtOf(rel);
    if (e == L"tex" || e == L"ltx") return ICON_TEX;
    if (e == L"bib" || e == L"bst") return ICON_BIB;
    if (e == L"sty" || e == L"cls" || e == L"dtx") return ICON_STY;
    if (e == L"pdf") return ICON_PDF;
    if (e == L"png" || e == L"jpg" || e == L"jpeg" || e == L"gif" || e == L"svg" || e == L"eps") return ICON_IMAGE;
    return ICON_OTHER;
}

// Paints one filled file-type icon (same family as the app icon) into a GDI+ surface of `size` px.
static void PaintFileIcon(Gdiplus::Graphics& gr, int type, Gdiplus::REAL size) {
    using namespace Gdiplus;
    auto col = [](int r, int g, int b) { return Color(255, (BYTE)r, (BYTE)g, (BYTE)b); };
    auto mix = [](Color c, Gdiplus::REAL t) {  // blend towards white
        return Color(255, (BYTE)(c.GetR() + (255 - c.GetR()) * t), (BYTE)(c.GetG() + (255 - c.GetG()) * t),
                     (BYTE)(c.GetB() + (255 - c.GetB()) * t));
    };
    SolidBrush white(Color(255, 255, 255, 255));
    StringFormat sf;
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetLineAlignment(StringAlignmentCenter);

    if (type == ICON_FOLDER || type == ICON_FOLDER_OPEN) {
        REAL x = size * 0.06f, w = size * 0.88f;
        PointF tab[] = {{x, size * 0.16f}, {x + size * 0.34f, size * 0.16f}, {x + size * 0.44f, size * 0.28f},
                        {x, size * 0.28f}};
        LinearGradientBrush back(PointF(0, size * 0.16f), PointF(0, size * 0.86f), col(0x5E, 0xAE, 0xEC),
                                 col(0x2C, 0x7B, 0xC9));
        gr.FillPolygon(&back, tab, 4);
        gr.FillRectangle(&back, x, size * 0.26f, w, size * 0.60f);
        if (type == ICON_FOLDER) {
            LinearGradientBrush body(PointF(0, size * 0.34f), PointF(0, size * 0.86f), col(0x8C, 0xCD, 0xFA),
                                     col(0x4B, 0xA0, 0xE8));
            gr.FillRectangle(&body, x, size * 0.34f, w, size * 0.52f);
        } else {
            // open: front panel tilted forward
            PointF front[] = {{x + size * 0.12f, size * 0.42f}, {x + w + size * 0.04f, size * 0.42f},
                              {x + w - size * 0.06f, size * 0.86f}, {x, size * 0.86f}};
            LinearGradientBrush body(PointF(0, size * 0.42f), PointF(0, size * 0.86f), col(0xA4, 0xD8, 0xFC),
                                     col(0x55, 0xA9, 0xEC));
            gr.FillPolygon(&body, front, 4);
        }
        return;
    }

    // document page with a folded corner, coloured per type
    Color top, bottom;
    switch (type) {
    case ICON_TEX: top = col(0x5B, 0xB8, 0xF7); bottom = col(0x1D, 0x6C, 0xC2); break;
    case ICON_BIB: top = col(0xF8, 0xC4, 0x5E); bottom = col(0xD0, 0x86, 0x14); break;
    case ICON_STY: top = col(0xBE, 0x93, 0xEC); bottom = col(0x77, 0x42, 0xBE); break;
    case ICON_IMAGE: top = col(0x52, 0xD6, 0xC1); bottom = col(0x11, 0x8C, 0x7C); break;
    case ICON_PDF: top = col(0xF5, 0x8E, 0x8E); bottom = col(0xC4, 0x38, 0x38); break;
    default: top = col(0xB9, 0xCB, 0xD9); bottom = col(0x6B, 0x84, 0x97); break;
    }
    REAL x = size * 0.14f, y = size * 0.03f, w = size * 0.72f, h = size * 0.94f, fold = size * 0.26f;
    PointF page[] = {{x, y}, {x + w - fold, y}, {x + w, y + fold}, {x + w, y + h}, {x, y + h}};
    LinearGradientBrush fill(PointF(0, y), PointF(0, y + h), top, bottom);
    gr.FillPolygon(&fill, page, 5);
    PointF ear[] = {{x + w - fold, y}, {x + w - fold, y + fold}, {x + w, y + fold}};
    SolidBrush earBrush(mix(top, 0.6f));
    gr.FillPolygon(&earBrush, ear, 3);

    RectF body(x, y + h * 0.22f, w, h * 0.76f);
    auto letter = [&](const wchar_t* text, const wchar_t* family, REAL em, int style) {
        FontFamily ff(family);
        Font f(&ff, em, style, UnitPixel);
        gr.DrawString(text, -1, &f, body, &sf, &white);
    };
    switch (type) {
    case ICON_TEX: letter(L"T", L"Georgia", h * 0.58f, FontStyleBold); break;
    case ICON_BIB: letter(L"@", L"Segoe UI", h * 0.62f, FontStyleBold); break;
    case ICON_STY: letter(L"{}", L"Consolas", h * 0.44f, FontStyleBold); break;
    case ICON_PDF:
        if (size >= 28) letter(L"PDF", L"Segoe UI", h * 0.25f, FontStyleBold);
        else letter(L"P", L"Segoe UI", h * 0.50f, FontStyleBold);
        break;
    case ICON_IMAGE: {
        // mountains and a sun
        PointF hills[] = {{x + w * 0.12f, y + h * 0.84f}, {x + w * 0.40f, y + h * 0.50f},
                          {x + w * 0.58f, y + h * 0.70f}, {x + w * 0.70f, y + h * 0.60f},
                          {x + w * 0.90f, y + h * 0.84f}};
        gr.FillPolygon(&white, hills, 5);
        REAL r = w * 0.12f;
        gr.FillEllipse(&white, x + w * 0.62f - r, y + h * 0.40f - r, 2 * r, 2 * r);
        break;
    }
    default: {
        // text lines
        REAL lh = std::max<REAL>(1.0f, h * 0.06f);
        for (int i = 0; i < 3; i++) {
            REAL ly = y + h * (0.46f + 0.16f * i);
            REAL lw = w * (i == 2 ? 0.40f : 0.62f);
            gr.FillRectangle(&white, x + w * 0.18f, ly, lw, lh);
        }
        break;
    }
    }
}

// Renders the file-type icons into a 32-bit alpha image list (crisp at any DPI).
static HIMAGELIST BuildIconList(int size) {
    HIMAGELIST il = ImageList_Create(size, size, ILC_COLOR32, ICON_COUNT, 0);
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    for (int idx = 0; idx < ICON_COUNT; idx++) {
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = size;
        bi.bmiHeader.biHeight = -size;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        memset(bits, 0, (size_t)size * size * 4);
        {
            Gdiplus::Bitmap gb(size, size, size * 4, PixelFormat32bppPARGB, (BYTE*)bits);
            Gdiplus::Graphics gr(&gb);
            gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            gr.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            gr.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            PaintFileIcon(gr, idx, (Gdiplus::REAL)size);
        }
        ImageList_Add(il, bmp, nullptr);
        DeleteObject(bmp);
    }
    DeleteDC(dc);
    return il;
}

static std::wstring TreeLabel(const FileEntry& f) {
    std::wstring label = BaseName(f.rel);
    auto it = g.buffers.find(f.rel);
    if (it != g.buffers.end() && it->second.dirty) label += L"  ●";
    return label;
}

// Updates labels (dirty dot), the compile-target highlight and the selection without rebuilding.
static void RefreshFileListBox() {
    if (!g.files) return;
    g.treeBusy = true;
    HTREEITEM sel = nullptr;
    for (size_t i = 0; i < g.fileList.size() && i < g.fileItems.size(); i++) {
        const FileEntry& f = g.fileList[i];
        std::wstring label = TreeLabel(f);
        TVITEMW it = {};
        it.mask = TVIF_TEXT | TVIF_STATE;
        it.hItem = g.fileItems[i];
        it.pszText = (LPWSTR)label.c_str();
        it.stateMask = TVIS_BOLD;
        it.state = f.rel == g.mainRel ? TVIS_BOLD : 0;
        TreeView_SetItem(g.files, &it);
        if (f.rel == g.current) sel = g.fileItems[i];
    }
    if (sel && TreeView_GetSelection(g.files) != sel) {
        TreeView_SelectItem(g.files, sel);
        TreeView_EnsureVisible(g.files, sel);
    } else if (!sel) {
        TreeView_SelectItem(g.files, nullptr);
    }
    InvalidateRect(g.files, nullptr, FALSE);
    g.treeBusy = false;
}

// Rebuilds the tree from g.fileList: folders first, then files, each alphabetically.
static void BuildFileTree() {
    if (!g.files) return;
    g.treeBusy = true;
    SendMessageW(g.files, WM_SETREDRAW, FALSE, 0);
    TreeView_DeleteAllItems(g.files);
    g.fileItems.assign(g.fileList.size(), nullptr);
    g.folderPaths.clear();

    std::set<std::wstring> folderSet;
    for (auto& f : g.fileList) {
        std::wstring d = DirName(f.rel);
        while (!d.empty()) {
            folderSet.insert(d);
            d = DirName(d);
        }
    }
    std::map<std::wstring, HTREEITEM> folderItems;
    folderItems[L""] = TVI_ROOT;
    for (auto& path : folderSet) {  // std::set order puts parents before children
        std::wstring label = BaseName(path);
        TVINSERTSTRUCTW ins = {};
        ins.hParent = folderItems[DirName(path)];
        ins.hInsertAfter = TVI_SORT;
        // The selected-item image ignores the expanded state, so both images are set explicitly
        // (here and in TVN_ITEMEXPANDED) rather than relying on iExpandedImage.
        int folderIcon = g.collapsedFolders.count(path) ? ICON_FOLDER : ICON_FOLDER_OPEN;
        ins.itemex.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM;
        ins.itemex.pszText = (LPWSTR)label.c_str();
        ins.itemex.iImage = ins.itemex.iSelectedImage = folderIcon;
        ins.itemex.lParam = -1 - (LPARAM)g.folderPaths.size();
        g.folderPaths.push_back(path);
        folderItems[path] = TreeView_InsertItem(g.files, &ins);
    }
    std::vector<size_t> order(g.fileList.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::sort(order.begin(), order.end(), [](size_t a, size_t b) {
        return Lower(BaseName(g.fileList[a].rel)) < Lower(BaseName(g.fileList[b].rel));
    });
    for (size_t i : order) {
        const FileEntry& f = g.fileList[i];
        std::wstring label = TreeLabel(f);
        TVINSERTSTRUCTW ins = {};
        ins.hParent = folderItems[DirName(f.rel)];
        ins.hInsertAfter = TVI_LAST;
        ins.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM;
        ins.item.pszText = (LPWSTR)label.c_str();
        ins.item.iImage = ins.item.iSelectedImage = IconFor(f.rel);
        ins.item.lParam = (LPARAM)i;
        g.fileItems[i] = TreeView_InsertItem(g.files, &ins);
    }
    for (auto& kv : folderItems)
        if (!kv.first.empty() && !g.collapsedFolders.count(kv.first)) TreeView_Expand(g.files, kv.second, TVE_EXPAND);
    SendMessageW(g.files, WM_SETREDRAW, TRUE, 0);
    g.treeBusy = false;
    RefreshFileListBox();
}

// The toolbar shows the compile target as a label (it follows the active tab).
static void RefreshMainCombo() {
    if (g.lblMain) InvalidateRect(g.lblMain, nullptr, TRUE);
}

static void DrawTargetLabel(const DRAWITEMSTRUCT* d) {
    RECT r = d->rcItem;
    FillRect(d->hDC, &r, g.brChrome);
    SetBkMode(d->hDC, TRANSPARENT);
    int x = r.left + S(4);
    HGDIOBJ old = SelectObject(d->hDC, g.uiFont);
    SetTextColor(d->hDC, theme::Muted);
    const wchar_t* caption = L"대상";
    SIZE sz;
    GetTextExtentPoint32W(d->hDC, caption, 2, &sz);
    RECT cr = {x, r.top, x + sz.cx, r.bottom};
    DrawTextW(d->hDC, caption, -1, &cr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    x += sz.cx + S(8);
    if (g.mainRel.empty()) {
        SetTextColor(d->hDC, theme::Faint);
        RECT tr = {x, r.top, r.right, r.bottom};
        DrawTextW(d->hDC, L"없음", -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    } else {
        if (g.treeImages) {
            int iw = 16, ih = 16;
            ImageList_GetIconSize(g.treeImages, &iw, &ih);
            ImageList_Draw(g.treeImages, ICON_TEX, d->hDC, x, (r.top + r.bottom - ih) / 2, ILD_NORMAL);
            x += iw + S(5);
        }
        SelectObject(d->hDC, g.boldFont);
        SetTextColor(d->hDC, theme::AccentDark);
        RECT tr = {x, r.top, r.right - S(2), r.bottom};
        DrawTextW(d->hDC, BaseName(g.mainRel).c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(d->hDC, old);
}

static void LoadFiles() {
    std::vector<FileEntry> list;
    ScanDir(g.workspace, list);
    for (auto& f : list) {
        if (!f.text) continue;
        auto it = g.buffers.find(f.rel);
        if (it == g.buffers.end()) {
            TextFile tf;
            Buffer b;
            b.disk = StampOf(f.rel);
            if (LoadTextFile(AbsOf(f.rel), tf)) {
                b.text = tf.text;
                b.bom = tf.bom;
                b.crlf = tf.crlf;
            }
            it = g.buffers.emplace(f.rel, b).first;
        }
        if (ExtOf(f.rel) == L"tex") f.root = HasDocumentClass(BufferText(f.rel));
    }
    g.fileList = list;
    bool mainOk = false;
    std::wstring firstRoot;
    for (auto& f : g.fileList) {
        if (!f.root) continue;
        if (firstRoot.empty() || f.rel == L"main.tex") firstRoot = f.rel;
        if (f.rel == g.mainRel) mainOk = true;
    }
    if (!mainOk) g.mainRel = firstRoot;
    BuildFileTree();
    RefreshMainCombo();
}

// ------------------------------------------------------------------ outline

static void RefreshOutline() {
    static const std::wregex re(
        LR"(\\(part|chapter|section|subsection|subsubsection|paragraph)\*?\s*(?:\[[^\]]*\])?\{([^}]*)\})");
    SendMessageW(g.outline, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g.outline, LB_RESETCONTENT, 0, 0);
    g.outlineLines.clear();
    if (!g.current.empty() && ExtOf(g.current) == L"tex") {
        std::wstring text = g.editor.GetText();
        size_t pos = 0;
        int line = 1;
        while (pos <= text.size()) {
            size_t e = text.find(L'\n', pos);
            if (e == std::wstring::npos) e = text.size();
            std::wstring l = text.substr(pos, e - pos);
            size_t pct = l.find(L'%');
            while (pct != std::wstring::npos && pct > 0 && l[pct - 1] == L'\\') pct = l.find(L'%', pct + 1);
            if (pct != std::wstring::npos) l = l.substr(0, pct);
            std::wsmatch m;
            if (std::regex_search(l, m, re)) {
                std::wstring kind = m[1].str();
                int level = kind == L"part" || kind == L"chapter" ? 0
                            : kind == L"section"                  ? 1
                            : kind == L"subsection"               ? 2
                            : kind == L"subsubsection"            ? 3
                                                                  : 4;
                std::wstring title = m[2].str();
                if (title.empty()) title = L"(제목 없음)";
                std::wstring item = std::wstring(level * 3, L' ') + title;
                SendMessageW(g.outline, LB_ADDSTRING, 0, (LPARAM)item.c_str());
                g.outlineLines.push_back(line);
            }
            pos = e + 1;
            line++;
        }
    }
    if (g.outlineLines.empty()) SendMessageW(g.outline, LB_ADDSTRING, 0, (LPARAM)L"   (절 제목 없음)");
    SendMessageW(g.outline, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g.outline, nullptr, TRUE);
}

// ------------------------------------------------------------------ issues

static void ApplyIssueMarksToEditor() {
    std::map<int, Editor::LineIssue> lines;
    for (auto& it : g.issueList) {
        if (it.line <= 0 || it.file != g.current || it.type == IssueType::BadBox) continue;
        int t = it.type == IssueType::Error ? 0 : 1;
        auto f = lines.find(it.line);
        if (f == lines.end()) {
            lines[it.line] = {t, it.message};
        } else {
            f->second.type = std::min(f->second.type, t);
            f->second.message += L"\n" + it.message;
        }
    }
    g.editor.SetIssues(lines);
}

static void RefreshIssueList() {
    ListView_DeleteAllItems(g.issues);
    static const wchar_t* names[] = {L"오류", L"경고", L"조판"};
    int idx = 0;
    for (size_t i = 0; i < g.issueList.size(); i++) {
        const Issue& it = g.issueList[i];
        LVITEMW item = {};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = idx;
        item.pszText = (LPWSTR)names[(int)it.type];
        item.lParam = (LPARAM)i;
        ListView_InsertItem(g.issues, &item);
        std::wstring loc = it.file.empty() ? std::wstring() : BaseName(it.file);
        if (it.line > 0) loc += (loc.empty() ? L"" : L":") + std::to_wstring(it.line);
        ListView_SetItemText(g.issues, idx, 1, (LPWSTR)loc.c_str());
        std::wstring msg = it.message;
        if (!it.detail.empty()) msg += L"   " + ReplaceAll(it.detail, L"\n", L"  ⏎ ");
        ListView_SetItemText(g.issues, idx, 2, (LPWSTR)msg.c_str());
        idx++;
    }
}

// ------------------------------------------------------------------ open / save

// ---- compile target: follows the active tab ----

// The document that should be compiled when `rel` is the active file:
//  1. rel itself if it is a complete document (\documentclass)
//  2. the file named by a "% !TEX root = ..." magic comment near the top
//  3. "" = no opinion (keep the current target, e.g. for .bib files)
static std::wstring ResolveTarget(const std::wstring& rel) {
    if (rel.empty() || ExtOf(rel) != L"tex") return L"";
    std::wstring text = BufferText(rel);
    if (HasDocumentClass(text)) return rel;
    static const std::wregex magic(LR"(^\s*%\s*!\s*TEX\s+root\s*=\s*(.+?)\s*$)", std::regex::icase);
    size_t pos = 0;
    for (int n = 0; n < 30 && pos < text.size(); n++) {
        size_t e = text.find(L'\n', pos);
        if (e == std::wstring::npos) e = text.size();
        std::wstring line = text.substr(pos, e - pos);
        std::wsmatch m;
        if (std::regex_match(line, m, magic)) {
            std::wstring target = NormJoinRel(DirName(rel), m[1].str());
            if (g.buffers.count(target)) return target;
            return L"";
        }
        pos = e + 1;
    }
    return L"";
}

// Makes `rel` the compile target and shows its last build (PDF + log issues).
static void SetCompileTarget(const std::wstring& rel) {
    if (rel.empty() || rel == g.mainRel) return;
    g.mainRel = rel;
    for (auto& f : g.fileList)  // \documentclass may have been typed but not saved yet
        if (ExtOf(f.rel) == L"tex") f.root = HasDocumentClass(BufferText(f.rel));
    RefreshMainCombo();
    RefreshFileListBox();
    g.pdf.Clear();
    g.issueList.clear();
    if (FileExists(MainPdf())) g.pdf.Load(MainPdf());
    std::string log;
    if (ReadFileBytes(MainLog(), log)) g.issueList = ParseLatexLog(Utf8ToWide(log), MainDirRel());
    RefreshIssueList();
    ApplyIssueMarksToEditor();
}

// Remember the text and caret/scroll of the file currently in the editor.
static void StashCurrent() {
    if (g.current.empty()) return;
    auto cur = g.buffers.find(g.current);
    if (cur == g.buffers.end()) return;
    cur->second.text = g.editor.GetText();
    cur->second.view = g.editor.GetViewState();
}

static void ReleaseDoc(const std::wstring& rel) {
    auto it = g.buffers.find(rel);
    if (it == g.buffers.end() || !it->second.doc) return;
    g.editor.ReleaseDocument(it->second.doc);
    it->second.doc = nullptr;
    it->second.view = Editor::ViewState();
}

// Opens a file in a tab. pin=false opens a VS Code-style preview tab, which is
// reused by the next preview open unless it was edited or pinned.
static void OpenFile(std::wstring rel, int line = 0, bool pin = false) {
    auto it = g.buffers.find(rel);
    if (it == g.buffers.end()) return;
    std::wstring releaseAfter;
    int ti = g.tabs.Find(rel);
    if (ti < 0) {
        int pv = g.tabs.PreviewIndex();
        if (!pin && pv >= 0 && !g.buffers[g.tabs.At(pv).rel].dirty) {
            releaseAfter = g.tabs.At(pv).rel;
            g.tabs.Replace(pv, rel, true);
            ti = pv;
        } else {
            ti = g.tabs.Add(rel, !pin);
        }
    } else if (pin) {
        g.tabs.Pin(ti);
    }
    g.tabs.SetActive(ti);
    if (g.current != rel) {
        StashCurrent();
        g.current = rel;
        it->second.doc = g.editor.ShowDocument(it->second.doc, it->second.text);
        g.editor.SetViewState(it->second.view);
        if (it->second.reloadPending) {  // changed on disk while in a background tab
            g.editor.ReloadText(it->second.text);
            it->second.reloadPending = false;
            it->second.needSavePoint = false;
        }
        if (it->second.needSavePoint) {
            g.editor.MarkSaved();
            it->second.needSavePoint = false;
        }
        SetCompileTarget(ResolveTarget(rel));
        RefreshFileListBox();
        RefreshOutline();
        ApplyIssueMarksToEditor();
        UpdateTitle();
    }
    if (!releaseAfter.empty() && releaseAfter != rel) ReleaseDoc(releaseAfter);
    if (line > 0) g.editor.JumpToLine(line);
    g.editor.Focus();
}

static bool SaveBuffer(const std::wstring& rel) {
    auto it = g.buffers.find(rel);
    if (it == g.buffers.end()) return false;
    Buffer& b = it->second;
    std::wstring text = rel == g.current ? g.editor.GetText() : b.text;
    if (!SaveTextFile(AbsOf(rel), text, b.bom, b.crlf)) {
        MessageBoxW(g.hwnd, (L"저장하지 못했습니다:\n" + AbsOf(rel)).c_str(), kAppName, MB_ICONERROR);
        return false;
    }
    b.dirty = false;
    b.text = text;
    b.disk = StampOf(rel);
    g.tabs.SetDirty(rel, false);
    if (rel == g.current) g.editor.MarkSaved();
    else if (b.doc) b.needSavePoint = true;
    return true;
}

static void ShowNoFile() {
    g.current.clear();
    g.editor.ShowEmpty();
    RefreshFileListBox();
    RefreshOutline();
    UpdateTitle();
}

// Closes a tab, asking to save first when it has unsaved changes.
static bool CloseTab(std::wstring rel) {  // by value: callers pass g.current or a tab's own string
    int i = g.tabs.Find(rel);
    if (i < 0) return true;
    auto it = g.buffers.find(rel);
    bool discard = false;
    if (it != g.buffers.end() && it->second.dirty) {
        g.tabs.SetActive(i);
        if (rel != g.current) OpenFile(rel);
        int r = MessageBoxW(g.hwnd, (L"'" + BaseName(rel) + L"'의 변경 내용을 저장할까요?\n\n저장하지 않으면 변경 내용이 사라집니다.").c_str(),
                            kAppName, MB_YESNOCANCEL | MB_ICONWARNING);
        if (r == IDCANCEL) return false;
        if (r == IDYES && !SaveBuffer(rel)) return false;
        discard = r == IDNO;
    }
    bool wasCurrent = rel == g.current;
    if (wasCurrent) StashCurrent();
    g.tabs.Remove(i);
    if (wasCurrent) {
        g.current.clear();
        if (g.tabs.Active() >= 0) OpenFile(g.tabs.At(g.tabs.Active()).rel);
        else ShowNoFile();
    }
    ReleaseDoc(rel);
    if (discard && it != g.buffers.end()) {
        TextFile tf;
        it->second.disk = StampOf(rel);
        if (LoadTextFile(AbsOf(rel), tf)) it->second.text = tf.text;
        it->second.dirty = false;
        it->second.reloadPending = false;
        RefreshFileListBox();
        UpdateTitle();
    }
    return true;
}

static void CloseTabs(std::vector<std::wstring> rels) {
    for (auto& r : rels)
        if (!CloseTab(r)) break;
}

static void CycleTab(int delta) {
    int n = g.tabs.Count();
    if (n < 2) return;
    int i = (g.tabs.Active() + delta + n) % n;
    OpenFile(g.tabs.At(i).rel);
}

static bool SaveAll() {
    bool ok = true;
    int saved = 0;
    for (auto& kv : g.buffers) {
        if (!kv.second.dirty) continue;
        if (SaveBuffer(kv.first)) saved++;
        else ok = false;
    }
    if (saved) {
        // \documentclass may have been added or removed
        for (auto& f : g.fileList)
            if (ExtOf(f.rel) == L"tex") f.root = HasDocumentClass(BufferText(f.rel));
        RefreshFileListBox();
        RefreshMainCombo();
        UpdateTitle();
    }
    return ok;
}

static bool ConfirmDiscard() {
    if (!AnyDirty()) return true;
    int r = MessageBoxW(g.hwnd, L"저장하지 않은 변경 사항이 있습니다. 저장할까요?", kAppName,
                        MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    if (r == IDYES) return SaveAll();
    return true;
}

// ---- files changed by other programs (Explorer, another editor, a drop that overwrote a file) ----

// Rescans the workspace and reloads every file whose last-write time or size changed on disk.
// A file with unsaved edits here is reloaded only if the user agrees; either way the reload is one
// undoable step in the editor.
static void CheckDiskChanges() {
    static bool busy = false;  // the question box below runs a message loop
    if (busy || g.workspace.empty()) return;
    busy = true;
    std::vector<FileEntry> list;
    ScanDir(g.workspace, list);
    bool sameList = list.size() == g.fileList.size();
    for (size_t i = 0; sameList && i < list.size(); i++) sameList = list[i].rel == g.fileList[i].rel;
    if (!sameList) LoadFiles();  // new or removed files: rebuild the tree

    int reloaded = 0;
    bool current = false;
    for (auto& kv : g.buffers) {
        const std::wstring& rel = kv.first;
        Buffer& b = kv.second;
        DiskStamp s = StampOf(rel);
        if (!s.exists || s == b.disk) continue;  // deleted files keep their text until closed
        TextFile tf;
        if (!LoadTextFile(AbsOf(rel), tf)) continue;  // still being written: try on the next change
        b.disk = s;
        std::wstring shown = rel == g.current ? g.editor.GetText() : b.text;
        if (tf.text == shown) continue;
        if (b.dirty) {
            if (rel != g.current && g.tabs.Find(rel) >= 0) OpenFile(rel);  // show the file being asked about
            std::wstring q = L"'" + rel + L"' 파일이 다른 프로그램에서 바뀌었습니다.\n\n"
                             L"바뀐 내용을 다시 불러올까요? 이 창에서 고치고 저장하지 않은 내용은 사라집니다 "
                             L"(불러온 뒤 Ctrl+Z로 되돌릴 수 있습니다).\n\n"
                             L"[아니요]를 누르면 지금 내용을 그대로 두고, 저장하면 디스크의 파일을 덮어씁니다.";
            if (MessageBoxW(g.hwnd, q.c_str(), kAppName, MB_YESNO | MB_ICONWARNING) != IDYES) continue;
        }
        b.text = tf.text;
        b.bom = tf.bom;
        b.crlf = tf.crlf;
        if (rel == g.current) {
            g.editor.ReloadText(tf.text);
            current = true;
        } else if (b.doc) {
            b.reloadPending = true;
            b.needSavePoint = false;
        }
        b.dirty = false;
        g.tabs.SetDirty(rel, false);
        reloaded++;
    }
    if (reloaded) {
        for (auto& f : g.fileList)
            if (ExtOf(f.rel) == L"tex") f.root = HasDocumentClass(BufferText(f.rel));
        if (current) {
            RefreshOutline();
            SetCompileTarget(ResolveTarget(g.current));
        }
        RefreshFileListBox();
        RefreshMainCombo();
        UpdateTitle();
        SetStatus(Format(L"다른 프로그램에서 바뀐 파일 %d개를 다시 불러왔습니다.", reloaded));
        if (g.autoCompile) SetTimer(g.hwnd, TIMER_AUTO, 1500, nullptr);
    }
    busy = false;
}

// Watches the workspace folder on a background thread and posts WM_APP_DISK when something in it
// changes (outside hidden folders such as .build, where compiles write).
struct FolderWatch {
    HANDLE dir = INVALID_HANDLE_VALUE;
    HWND hwnd = nullptr;
    std::atomic<bool> stop{false};
};
static FolderWatch* g_watch = nullptr;

static DWORD WINAPI WatchThread(LPVOID p) {
    FolderWatch* w = (FolderWatch*)p;
    alignas(DWORD) static thread_local BYTE buf[32768];
    while (!w->stop) {
        DWORD got = 0;
        if (!ReadDirectoryChangesW(w->dir, buf, sizeof(buf), TRUE,
                                   FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                       FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
                                   &got, nullptr, nullptr))
            break;
        if (w->stop) break;
        bool relevant = got == 0;  // too many changes to list: rescan anyway
        for (DWORD off = 0; got && !relevant;) {
            auto* fni = (FILE_NOTIFY_INFORMATION*)(buf + off);
            std::wstring name(fni->FileName, fni->FileNameLength / sizeof(wchar_t));
            bool hidden = !name.empty() && name[0] == L'.';
            for (size_t i = name.find(L'\\'); i != std::wstring::npos && !hidden; i = name.find(L'\\', i + 1))
                hidden = i + 1 < name.size() && name[i + 1] == L'.';
            relevant = !hidden;
            if (!fni->NextEntryOffset) break;
            off += fni->NextEntryOffset;
        }
        if (relevant) PostMessageW(w->hwnd, WM_APP_DISK, 0, 0);
    }
    CloseHandle(w->dir);
    delete w;
    return 0;
}

static void WatchWorkspace() {
    if (g_watch) {  // the old thread frees itself
        g_watch->stop = true;
        CancelIoEx(g_watch->dir, nullptr);
        g_watch = nullptr;
    }
    HANDLE dir = CreateFileW(g.workspace.c_str(), FILE_LIST_DIRECTORY,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (dir == INVALID_HANDLE_VALUE) return;
    FolderWatch* w = new FolderWatch;
    w->dir = dir;
    w->hwnd = g.hwnd;
    HANDLE t = CreateThread(nullptr, 0, WatchThread, w, 0, nullptr);
    if (!t) {
        CloseHandle(dir);
        delete w;
        return;
    }
    CloseHandle(t);
    g_watch = w;
}

static std::vector<std::wstring> SplitBar(const std::wstring& s) {
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start < s.size()) {
        size_t e = s.find(L'|', start);
        if (e == std::wstring::npos) e = s.size();
        if (e > start) out.push_back(s.substr(start, e - start));
        start = e + 1;
    }
    return out;
}

static void SaveTabState() {
    std::wstring list;
    for (int i = 0; i < g.tabs.Count(); i++) {
        if (g.tabs.At(i).preview) continue;
        if (!list.empty()) list += L"|";
        list += g.tabs.At(i).rel;
    }
    IniSet(L"tabs", list);
    IniSet(L"activeTab", g.current);
}

static void OpenWorkspace(const std::wstring& dir, const std::wstring& preferMain = std::wstring()) {
    std::wstring newWs = FullPath(dir);
    bool sameAsLast = Lower(IniGet(L"workspace", L"")) == Lower(newWs);
    // drop the previous workspace's documents
    g.editor.ShowEmpty();
    for (auto& kv : g.buffers)
        if (kv.second.doc) g.editor.ReleaseDocument(kv.second.doc);
    g.tabs.Clear();
    g.workspace = newWs;
    g.buffers.clear();
    g.current.clear();
    g.issueList.clear();
    g.mainRel = preferMain.empty() ? IniGet(L"main", L"main.tex") : preferMain;
    g.pdf.Clear();
    RefreshIssueList();
    LoadFiles();
    WatchWorkspace();
    IniSet(L"workspace", g.workspace);

    // Restore the tabs that were open last time (same workspace only).
    std::wstring active;
    if (sameAsLast) {
        for (auto& rel : SplitBar(IniGet(L"tabs", L"")))
            if (g.buffers.count(rel) && g.tabs.Find(rel) < 0) g.tabs.SetActive(g.tabs.Add(rel, false));
        active = IniGet(L"activeTab", L"");
    }
    if (!active.empty() && g.tabs.Find(active) < 0) active.clear();
    if (active.empty() && g.tabs.Count() > 0) active = g.tabs.At(0).rel;
    if (active.empty()) active = g.mainRel;
    if (active.empty())
        for (auto& f : g.fileList)
            if (f.text) { active = f.rel; break; }
    if (!active.empty()) OpenFile(active, 0, true);
    else ShowNoFile();
    UpdateTitle();
    if (!g.mainRel.empty() && FileExists(MainPdf())) {
        g.pdf.Load(MainPdf());
        std::string log;
        if (ReadFileBytes(MainLog(), log)) {
            g.issueList = ParseLatexLog(Utf8ToWide(log), MainDirRel());
            RefreshIssueList();
            ApplyIssueMarksToEditor();
        }
    }
    SetStatus(g.mainRel.empty() ? L"컴파일할 문서가 없습니다 — \\documentclass가 들어 있는 .tex 파일을 만드세요"
                                : L"준비 · Ctrl+Enter(F5)로 컴파일");
}

// ------------------------------------------------------------------ labels / citations for completion

static std::vector<std::wstring> CollectLabels() {
    static const std::wregex re(LR"(\\label\{([^}]+)\})");
    std::set<std::wstring> set;
    for (auto& kv : g.buffers) {
        if (ExtOf(kv.first) != L"tex") continue;
        std::wstring t = BufferText(kv.first);
        for (std::wsregex_iterator i(t.begin(), t.end(), re), e; i != e; ++i) set.insert((*i)[1].str());
    }
    return std::vector<std::wstring>(set.begin(), set.end());
}

static std::vector<std::wstring> CollectCiteKeys() {
    static const std::wregex reBib(LR"(@\w+\s*\{\s*([^,\s]+)\s*,)");
    static const std::wregex reItem(LR"(\\bibitem(?:\[[^\]]*\])?\{([^}]+)\})");
    std::set<std::wstring> set;
    for (auto& kv : g.buffers) {
        std::wstring ext = ExtOf(kv.first);
        if (ext != L"bib" && ext != L"tex") continue;
        std::wstring t = BufferText(kv.first);
        const std::wregex& re = ext == L"bib" ? reBib : reItem;
        for (std::wsregex_iterator i(t.begin(), t.end(), re), e; i != e; ++i) set.insert((*i)[1].str());
    }
    return std::vector<std::wstring>(set.begin(), set.end());
}

// ---- completion sources ----

// Installed TeX packages/classes/styles (from TeX Live's ls-R), loaded once in the background at startup.
static struct {
    std::vector<std::wstring> sty, cls, bst;
    std::atomic<bool> ready{false};
} g_texdb;

struct TexDbJob {
    std::wstring lsR;
};

// Font families as fontconfig (and so XeTeX) sees them. Runs in the background at startup and again
// whenever Windows reports a font change; the result is posted to the main window as a heap vector.
static const UINT WM_APP_FONTS = WM_APP + 2;
struct FontJob {
    HWND hwnd;
    std::wstring fcList;
};

static DWORD WINAPI LoadFontsThread(LPVOID p) {
    FontJob* job = (FontJob*)p;
    std::set<std::wstring> fonts;
    ProcResult r = RunProcess(job->fcList, L": family", L"", 60000);  // argv: ":" "family"
    std::wstring out = Utf8ToWide(r.output);
    size_t pos = 0;
    while (pos < out.size()) {
        size_t e = out.find(L'\n', pos);
        if (e == std::wstring::npos) e = out.size();
        std::wstring line = out.substr(pos, e - pos);
        size_t a = 0;
        while (a <= line.size()) {  // "Malgun Gothic,맑은 고딕" -> both names
            size_t b = line.find(L',', a);
            if (b == std::wstring::npos) b = line.size();
            std::wstring f = Trim(line.substr(a, b - a));
            f = ReplaceAll(f, L"\\-", L"-");
            if (!f.empty() && f[0] != L'.') fonts.insert(f);
            a = b + 1;
        }
        pos = e + 1;
    }
    auto* result = new std::vector<std::wstring>(fonts.begin(), fonts.end());
    if (!PostMessageW(job->hwnd, WM_APP_FONTS, 0, (LPARAM)result)) delete result;
    delete job;
    return 0;
}

static void StartFontScan() {
    if (g.fontsLoading || g.fcList.empty()) return;
    FontJob* job = new FontJob{g.hwnd, g.fcList};
    HANDLE th = CreateThread(nullptr, 0, LoadFontsThread, job, 0, nullptr);
    if (th) {
        CloseHandle(th);
        g.fontsLoading = true;
    } else {
        delete job;
    }
}

// fontconfig (used by XeTeX and fc-list) only reads C:\Windows\Fonts in TeX Live's default setup, so fonts
// installed "for me only" (%LOCALAPPDATA%\Microsoft\Windows\Fonts) are invisible to it. Point
// FONTCONFIG_FILE at a small wrapper that includes TeX Live's config and adds that folder. The variable is
// inherited by everything the app launches (latexmk, xelatex, fc-list); TeX Live's own files are untouched.
static void SetupFontConfig(const std::wstring& texRoot) {
    wchar_t existing[8];
    if (GetEnvironmentVariableW(L"FONTCONFIG_FILE", existing, 8) > 0) return;  // respect a user override
    std::wstring tlConf = JoinPath(texRoot, L"texmf-var\\fonts\\conf\\fonts.conf");
    if (!FileExists(tlConf)) return;
    wchar_t local[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local))) return;
    std::wstring userFonts = JoinPath(local, L"Microsoft\\Windows\\Fonts");
    auto xml = [](std::wstring s) {
        s = ReplaceAll(s, L"\\", L"/");
        s = ReplaceAll(s, L"&", L"&amp;");
        s = ReplaceAll(s, L"<", L"&lt;");
        return ReplaceAll(s, L">", L"&gt;");
    };
    std::wstring conf = L"<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"fonts.dtd\">\n"
                        L"<!-- written by TeX Jopan: TeX Live's fontconfig plus per-user installed fonts -->\n"
                        L"<fontconfig>\n  <include ignore_missing=\"yes\">" + xml(tlConf) + L"</include>\n"
                        L"  <dir>" + xml(userFonts) + L"</dir>\n</fontconfig>\n";
    std::wstring path = JoinPath(DirName(g.settingsPath), L"fonts.conf");
    if (SaveTextFile(path, conf, false, false)) SetEnvironmentVariableW(L"FONTCONFIG_FILE", path.c_str());
}

static DWORD WINAPI LoadTexDbThread(LPVOID p) {
    TexDbJob* job = (TexDbJob*)p;
    std::set<std::wstring> sty, cls, bst;
    std::string raw;
    if (!job->lsR.empty() && ReadFileBytes(job->lsR, raw)) {
        size_t pos = 0;
        while (pos < raw.size()) {
            size_t e = raw.find('\n', pos);
            if (e == std::string::npos) e = raw.size();
            size_t len = e - pos;
            if (len > 4 && raw[e - 1] == '\r') len--;
            std::string name = raw.substr(pos, len);
            auto ends = [&](const char* x) {
                size_t n = strlen(x);
                return name.size() > n && name.compare(name.size() - n, n, x) == 0;
            };
            if (ends(".sty")) sty.insert(Utf8ToWide(name.substr(0, name.size() - 4)));
            else if (ends(".cls")) cls.insert(Utf8ToWide(name.substr(0, name.size() - 4)));
            else if (ends(".bst")) bst.insert(Utf8ToWide(name.substr(0, name.size() - 4)));
            pos = e + 1;
        }
    }
    g_texdb.sty.assign(sty.begin(), sty.end());
    g_texdb.cls.assign(cls.begin(), cls.end());
    g_texdb.bst.assign(bst.begin(), bst.end());
    g_texdb.ready.store(true, std::memory_order_release);
    delete job;
    return 0;
}

// installed TeX lists once the background load is done (nullptr before that)
static const std::vector<std::wstring>* TexList(const std::vector<std::wstring>& v) {
    return g_texdb.ready.load(std::memory_order_acquire) ? &v : nullptr;
}

// curated names first, then everything installed
static std::vector<std::wstring> WithInstalled(std::vector<std::wstring> curated, const std::vector<std::wstring>* installed) {
    if (installed) {
        std::set<std::wstring> seen(curated.begin(), curated.end());
        for (auto& s : *installed)
            if (seen.insert(s).second) curated.push_back(s);
    }
    return curated;
}

static std::wstring RelFromDir(const std::wstring& fromDir, const std::wstring& target) {
    auto split = [](const std::wstring& s) {
        std::vector<std::wstring> v;
        size_t a = 0;
        while (a < s.size()) {
            size_t b = s.find(L'/', a);
            if (b == std::wstring::npos) b = s.size();
            if (b > a) v.push_back(s.substr(a, b - a));
            a = b + 1;
        }
        return v;
    };
    std::vector<std::wstring> f = split(fromDir), t = split(target);
    size_t k = 0;
    while (k < f.size() && k + 1 < t.size() && f[k] == t[k]) k++;
    std::wstring r;
    for (size_t i = k; i < f.size(); i++) r += L"../";
    for (size_t i = k; i < t.size(); i++) r += t[i] + (i + 1 < t.size() ? L"/" : L"");
    return r;
}

// Workspace files with one of `exts`, as paths relative to the compile target's folder.
static std::vector<std::wstring> WorkspaceFiles(std::initializer_list<const wchar_t*> exts, bool dropExt) {
    std::vector<std::wstring> out;
    for (auto& f : g.fileList) {
        std::wstring e = ExtOf(f.rel);
        bool match = false;
        for (auto x : exts) match = match || e == x;
        if (!match || f.rel == g.mainRel) continue;
        std::wstring r = RelFromDir(MainDirRel(), f.rel);
        if (dropExt) r = r.substr(0, r.size() - e.size() - 1);
        out.push_back(r);
    }
    return out;
}

static std::vector<std::wstring> ArgumentItems(const std::wstring& rawCmd) {
    std::wstring cmd = rawCmd;
    if (!cmd.empty() && cmd.back() == L'*') cmd.pop_back();
    auto is = [&cmd](std::initializer_list<const wchar_t*> names) {
        for (auto n : names)
            if (cmd == n) return true;
        return false;
    };
    if (is({L"ref", L"eqref", L"pageref", L"autoref", L"autopageref", L"cref", L"Cref", L"crefrange", L"vref",
            L"nameref", L"labelcref", L"hyperref"}))
        return CollectLabels();
    if (is({L"cite", L"citep", L"citet", L"citealp", L"citealt", L"citeauthor", L"citeyear", L"parencite",
            L"Parencite", L"textcite", L"Textcite", L"autocite", L"Autocite", L"footcite", L"supercite",
            L"smartcite", L"fullcite", L"nocite", L"cites", L"Cite"}))
        return CollectCiteKeys();
    if (is({L"usepackage", L"RequirePackage"}))
        return WithInstalled({L"amsmath", L"amssymb", L"amsthm", L"mathtools", L"graphicx", L"xcolor", L"hyperref",
                              L"geometry", L"kotex", L"fontspec", L"booktabs", L"array", L"tabularx", L"longtable",
                              L"multirow", L"multicol", L"caption", L"subcaption", L"float", L"wrapfig",
                              L"enumitem", L"fancyhdr", L"titlesec", L"tocloft", L"setspace", L"microtype",
                              L"biblatex", L"natbib", L"cleveref", L"listings", L"minted", L"algorithm",
                              L"algpseudocode", L"tikz", L"pgfplots", L"siunitx", L"physics", L"bm", L"mathrsfs",
                              L"cancel", L"ulem", L"soul", L"url", L"xparse", L"etoolbox", L"tcolorbox", L"lipsum",
                              L"todonotes", L"pdfpages", L"subfiles", L"makeidx", L"glossaries", L"mhchem",
                              L"chemfig", L"tikz-cd", L"forest", L"circuitikz", L"adjustbox", L"rotating",
                              L"pdflscape", L"colortbl", L"makecell", L"threeparttable", L"diagbox", L"footmisc",
                              L"bookmark", L"csquotes", L"babel", L"polyglossia", L"xetexko", L"luatexko"},
                             TexList(g_texdb.sty));
    if (is({L"documentclass", L"LoadClass"}))
        return WithInstalled({L"article", L"report", L"book", L"oblivoir", L"memoir", L"beamer", L"letter",
                              L"scrartcl", L"scrreprt", L"scrbook", L"amsart", L"amsbook", L"standalone",
                              L"extarticle", L"IEEEtran", L"llncs", L"elsarticle", L"revtex4-2", L"moderncv"},
                             TexList(g_texdb.cls));
    if (is({L"bibliographystyle"}))
        return WithInstalled({L"plain", L"unsrt", L"alpha", L"abbrv", L"ieeetr", L"acm", L"siam", L"apalike",
                              L"plainnat", L"unsrtnat", L"abbrvnat", L"IEEEtran"},
                             TexList(g_texdb.bst));
    if (is({L"input", L"include", L"subfile", L"subfileinclude", L"includeonly", L"InputIfFileExists"}))
        return WorkspaceFiles({L"tex"}, true);
    if (is({L"includegraphics", L"includepdf", L"includesvg"}))
        return WorkspaceFiles({L"png", L"jpg", L"jpeg", L"pdf", L"eps", L"svg", L"gif"}, false);
    if (is({L"bibliography"})) return WorkspaceFiles({L"bib"}, true);
    if (is({L"addbibresource"})) return WorkspaceFiles({L"bib"}, false);
    if (IsFontCommand(cmd)) {
        // \newfontfamily\name{...}: the editor only asks here for the font argument after \name
        return WithInstalled({L"HCR Batang", L"HCR Dotum", L"Noto Serif KR", L"Noto Sans KR", L"Malgun Gothic",
                              L"Batang", L"Dotum", L"UnBatang", L"UnDotum", L"Latin Modern Roman",
                              L"TeX Gyre Termes", L"TeX Gyre Pagella", L"Consolas"},
                             &g.fonts);  // refreshed on WM_FONTCHANGE
    }
    if (is({L"color", L"textcolor", L"colorbox", L"fcolorbox", L"pagecolor", L"rowcolor", L"cellcolor",
            L"columncolor"})) {
        std::vector<std::wstring> colors = {L"red", L"green", L"blue", L"cyan", L"magenta", L"yellow", L"black",
                                            L"white", L"gray", L"darkgray", L"lightgray", L"brown", L"lime",
                                            L"olive", L"orange", L"pink", L"purple", L"teal", L"violet"};
        static const std::wregex reDef(LR"(\\definecolor\{([^}]+)\})");
        for (auto& kv : g.buffers) {
            if (ExtOf(kv.first) != L"tex" && ExtOf(kv.first) != L"sty") continue;
            std::wstring t = BufferText(kv.first);
            for (std::wsregex_iterator i(t.begin(), t.end(), reDef), e; i != e; ++i) colors.push_back((*i)[1].str());
        }
        return colors;
    }
    if (is({L"pagestyle", L"thispagestyle"})) return {L"plain", L"empty", L"headings", L"myheadings", L"fancy"};
    if (is({L"pagenumbering"})) return {L"arabic", L"roman", L"Roman", L"alph", L"Alph", L"gobble"};
    if (is({L"usetheme"}))
        return {L"default", L"Madrid", L"Berlin", L"Warsaw", L"CambridgeUS", L"Copenhagen", L"Darmstadt",
                L"Frankfurt", L"Singapore", L"Boadilla", L"AnnArbor", L"Antibes", L"Bergen", L"Ilmenau",
                L"Luebeck", L"Malmoe", L"Montpellier", L"PaloAlto", L"Pittsburgh", L"Rochester", L"Szeged",
                L"metropolis"};
    if (is({L"usecolortheme"}))
        return {L"default", L"beaver", L"crane", L"dolphin", L"dove", L"orchid", L"rose", L"seagull", L"whale",
                L"wolverine", L"albatross", L"beetle", L"fly", L"seahorse"};
    if (is({L"usetikzlibrary"}))
        return {L"arrows.meta", L"positioning", L"calc", L"shapes", L"shapes.geometric", L"decorations.pathreplacing",
                L"patterns", L"fit", L"backgrounds", L"matrix", L"trees", L"intersections", L"angles", L"quotes",
                L"automata", L"chains", L"shadows", L"spy"};
    return {};
}

// Commands and environments defined or used anywhere in the project's text files.
static Editor::DocSymbols CollectDocSymbols() {
    static const std::set<std::wstring> cmdDefs = {L"newcommand", L"renewcommand", L"providecommand",
                                                   L"DeclareRobustCommand", L"DeclareMathOperator", L"def",
                                                   L"NewDocumentCommand", L"RenewDocumentCommand",
                                                   L"ProvideDocumentCommand", L"newrobustcmd"};
    static const std::set<std::wstring> envDefs = {L"newenvironment", L"renewenvironment", L"NewDocumentEnvironment",
                                                   L"newtheorem", L"declaretheorem", L"newtcolorbox", L"begin"};
    std::vector<std::wstring> defined;
    std::set<std::wstring> definedNames, used, envs;
    auto isLetter = [](wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'@'; };
    for (auto& kv : g.buffers) {
        std::wstring ext = ExtOf(kv.first);
        if (ext != L"tex" && ext != L"sty" && ext != L"cls") continue;
        std::wstring t = BufferText(kv.first);
        size_t i = 0, n = t.size();
        auto skipSpaces = [&](size_t& k) {
            while (k < n && (t[k] == L' ' || t[k] == L'*')) k++;
        };
        while (i < n) {
            if (t[i] == L'%' && (i == 0 || t[i - 1] != L'\\')) {
                size_t e = t.find(L'\n', i);
                i = e == std::wstring::npos ? n : e + 1;
                continue;
            }
            if (t[i] != L'\\' || i + 1 >= n || !isLetter(t[i + 1])) {
                i++;
                continue;
            }
            size_t s = i + 1, k = s;
            while (k < n && isLetter(t[k])) k++;
            std::wstring name = t.substr(s, k - s);
            i = k;
            if (cmdDefs.count(name)) {
                skipSpaces(k);
                bool braced = k < n && t[k] == L'{';
                if (braced) k++;
                if (k < n && t[k] == L'\\') {
                    size_t ns = ++k;
                    while (k < n && isLetter(t[k])) k++;
                    std::wstring def = t.substr(ns, k - ns);
                    if (braced && k < n && t[k] == L'}') k++;
                    int args = 0;
                    skipSpaces(k);
                    if (k < n && t[k] == L'[' && k + 1 < n && iswdigit(t[k + 1])) args = t[k + 1] - L'0';
                    else if (name.find(L"DocumentCommand") != std::wstring::npos && k < n && t[k] == L'{') {
                        size_t close = t.find(L'}', k);
                        for (size_t q = k; q < close && q < n; q++) args += t[q] == L'm';
                    }
                    if (!def.empty() && definedNames.insert(def).second)
                        defined.push_back(args > 0 ? def + L"{#}" + [&] {
                            std::wstring rest;
                            for (int a = 1; a < args; a++) rest += L"{}";
                            return rest;
                        }()
                                                   : def);
                }
                i = k;
            } else if (envDefs.count(name)) {
                skipSpaces(k);
                if (k < n && t[k] == L'{') {
                    // only a well-formed name closed right away (skip half-typed \begin{xy)
                    size_t e = k + 1;
                    while (e < n && (iswalnum(t[e]) || t[e] == L'*' || t[e] == L'@' || t[e] == L'-')) e++;
                    if (e < n && t[e] == L'}' && e > k + 1) envs.insert(t.substr(k + 1, e - k - 1));
                }
            } else if (name.size() > 1) {
                used.insert(name);
            }
        }
    }
    Editor::DocSymbols out;
    out.definedCommands = defined;
    for (auto& u : used)
        if (!definedNames.count(u)) out.commands.push_back(u);
    out.environments.assign(envs.begin(), envs.end());
    return out;
}

// ---- details popup: what the project itself says about a command, environment or argument ----

struct Hit {
    std::wstring rel, text;  // file and its whole text
    size_t pos = 0;
};
static int LineOf(const std::wstring& t, size_t pos) {
    return 1 + (int)std::count(t.begin(), t.begin() + std::min(pos, t.size()), L'\n');
}
static std::wstring LineAt(const std::wstring& t, size_t pos) {
    size_t a = pos == 0 ? std::wstring::npos : t.rfind(L'\n', pos - 1);
    a = a == std::wstring::npos ? 0 : a + 1;
    size_t b = t.find(L'\n', pos);
    if (b == std::wstring::npos) b = t.size();
    std::wstring line = Trim(t.substr(a, b - a));
    if (line.size() > 160) line = line.substr(0, 157) + L"…";
    return line;
}
static std::wstring Where(const Hit& h) { return h.rel + L" : " + std::to_wstring(LineOf(h.text, h.pos)) + L"번째 줄"; }
static bool TextExt(const std::wstring& rel) {
    std::wstring e = ExtOf(rel);
    return e == L"tex" || e == L"sty" || e == L"cls";
}
static bool InComment(const std::wstring& t, size_t pos) {
    size_t a = pos == 0 ? std::wstring::npos : t.rfind(L'\n', pos - 1);
    for (size_t i = a == std::wstring::npos ? 0 : a + 1; i < pos; i++)
        if (t[i] == L'%' && (i == 0 || t[i - 1] != L'\\')) return true;
    return false;
}

// `token` (e.g. "\foo" or "{name}") directly after one of the definition commands in `defs`,
// allowing "\newcommand{\foo}", "\newcommand*\foo", "\newtheorem{name}".
static bool FindDefinition(const std::wstring& token, bool isCommand, const std::set<std::wstring>& defs, Hit& hit) {
    auto letter = [](wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'@'; };
    for (auto& kv : g.buffers) {
        if (!TextExt(kv.first)) continue;
        std::wstring t = BufferText(kv.first);
        for (size_t p = t.find(token); p != std::wstring::npos; p = t.find(token, p + 1)) {
            size_t after = p + token.size();
            if (isCommand && after < t.size() && letter(t[after])) continue;
            size_t k = p;
            while (k > 0 && (t[k - 1] == L' ' || t[k - 1] == L'\t' || t[k - 1] == L'*' || (isCommand && t[k - 1] == L'{'))) k--;
            size_t e = k;
            while (k > 0 && letter(t[k - 1])) k--;
            if (k == 0 || t[k - 1] != L'\\' || !defs.count(t.substr(k, e - k)) || InComment(t, p)) continue;
            hit = {kv.first, t, k - 1};
            return true;
        }
    }
    return false;
}

// Value of `field = {...}` / "..." / 1999 inside one .bib entry, inner braces removed.
static std::wstring BibField(const std::wstring& entry, const wchar_t* field) {
    std::wstring low = Lower(entry);
    std::wstring f = field;
    for (size_t p = low.find(f); p != std::wstring::npos; p = low.find(f, p + 1)) {
        if (p > 0 && iswalnum(low[p - 1])) continue;
        size_t k = p + f.size();
        while (k < entry.size() && iswspace(entry[k])) k++;
        if (k >= entry.size() || entry[k] != L'=') continue;
        k++;
        while (k < entry.size() && iswspace(entry[k])) k++;
        std::wstring v;
        if (k < entry.size() && entry[k] == L'{') {
            int depth = 0;
            for (; k < entry.size(); k++) {
                if (entry[k] == L'{') { if (depth++ == 0) continue; }
                else if (entry[k] == L'}' && --depth == 0) break;
                v += entry[k];
            }
        } else if (k < entry.size() && entry[k] == L'"') {
            size_t e = entry.find(L'"', k + 1);
            v = entry.substr(k + 1, e == std::wstring::npos ? std::wstring::npos : e - k - 1);
        } else {
            while (k < entry.size() && entry[k] != L',' && entry[k] != L'\n' && entry[k] != L'}') v += entry[k++];
        }
        // drop BibTeX markup: {\TeX}book -> TeXbook, {\"o} -> o, \emph{x} -> x, ~ -> space
        std::wstring plain;
        for (size_t i = 0; i < v.size(); i++) {
            wchar_t c = v[i];
            if (c == L'{' || c == L'}') continue;
            if (c == L'~') c = L' ';
            if (c == L'\\' && i + 1 < v.size()) {
                size_t e = i + 1;
                while (e < v.size() && iswalpha(v[e])) e++;
                std::wstring word = v.substr(i + 1, e - i - 1);
                if (word == L"TeX" || word == L"LaTeX" || word == L"BibTeX") plain += word;
                i = word.empty() ? i + 1 : e - 1;  // an accent command such as \" drops its symbol
                continue;
            }
            plain += c;
        }
        v = plain;
        std::wstring out;
        for (wchar_t c : v) {  // collapse whitespace
            if (iswspace(c)) { if (!out.empty() && out.back() != L' ') out += L' '; }
            else out += c;
        }
        return Trim(out);
    }
    return L"";
}

// xcolor colour name (with "red!30" / "red!30!blue" mixes and \definecolor) -> COLORREF
static bool ColorValue(const std::wstring& spec, COLORREF& out, std::wstring& source, int depth = 0) {
    static const std::map<std::wstring, COLORREF> base = {
        {L"red", RGB(255, 0, 0)},       {L"green", RGB(0, 255, 0)},       {L"blue", RGB(0, 0, 255)},
        {L"cyan", RGB(0, 255, 255)},    {L"magenta", RGB(255, 0, 255)},   {L"yellow", RGB(255, 255, 0)},
        {L"black", RGB(0, 0, 0)},       {L"white", RGB(255, 255, 255)},   {L"gray", RGB(128, 128, 128)},
        {L"darkgray", RGB(64, 64, 64)}, {L"lightgray", RGB(191, 191, 191)}, {L"brown", RGB(191, 128, 64)},
        {L"lime", RGB(191, 255, 0)},    {L"olive", RGB(128, 128, 0)},     {L"orange", RGB(255, 128, 0)},
        {L"pink", RGB(255, 191, 191)},  {L"purple", RGB(191, 0, 64)},     {L"teal", RGB(0, 128, 128)},
        {L"violet", RGB(128, 0, 128)}};
    if (depth > 4) return false;
    size_t bang = spec.find(L'!');
    if (bang != std::wstring::npos) {  // a!p!b = p% of a + (100-p)% of b (b = white by default)
        std::wstring a = spec.substr(0, bang), rest = spec.substr(bang + 1), b = L"white";
        size_t bang2 = rest.find(L'!');
        if (bang2 != std::wstring::npos) {
            b = rest.substr(bang2 + 1);
            rest = rest.substr(0, bang2);
        }
        COLORREF ca, cb;
        std::wstring src;
        if (!ColorValue(a, ca, src, depth + 1) || !ColorValue(b, cb, src, depth + 1)) return false;
        double pct = std::max(0.0, std::min(100.0, _wtof(rest.c_str()))) / 100.0;
        auto mix = [&](int x, int y) { return (int)(x * pct + y * (1 - pct) + 0.5); };
        out = RGB(mix(GetRValue(ca), GetRValue(cb)), mix(GetGValue(ca), GetGValue(cb)), mix(GetBValue(ca), GetBValue(cb)));
        source = L"xcolor 혼합색: " + a + L" " + rest + L"% + " + b;
        return true;
    }
    Hit h;
    if (FindDefinition(L"{" + spec + L"}", false, {L"definecolor", L"colorlet"}, h)) {
        // \definecolor{name}{model}{values}
        size_t p = h.text.find(L'}', h.pos);
        auto arg = [&](size_t& k) {
            size_t a = h.text.find(L'{', k), b = a == std::wstring::npos ? a : h.text.find(L'}', a);
            if (b == std::wstring::npos) return std::wstring();
            k = b + 1;
            return Trim(h.text.substr(a + 1, b - a - 1));
        };
        size_t k = p + 1;
        std::wstring model = arg(k), vals = arg(k);
        source = Where(h);
        if (h.text.compare(h.pos, 9, L"\\colorlet") == 0) {  // \colorlet{name}{other!30}
            std::wstring ignored;
            return ColorValue(model, out, ignored, depth + 1);
        }
        std::vector<double> v;
        for (size_t a = 0; a <= vals.size();) {
            size_t b = vals.find(L',', a);
            if (b == std::wstring::npos) b = vals.size();
            v.push_back(_wtof(Trim(vals.substr(a, b - a)).c_str()));
            a = b + 1;
        }
        auto c255 = [](double x) { return (int)std::max(0.0, std::min(255.0, x * 255 + 0.5)); };
        if (model == L"HTML" && vals.size() == 6) {
            unsigned x = wcstoul(vals.c_str(), nullptr, 16);
            out = RGB((x >> 16) & 255, (x >> 8) & 255, x & 255);
        } else if (model == L"RGB" && v.size() == 3) out = RGB((int)v[0], (int)v[1], (int)v[2]);
        else if (model == L"rgb" && v.size() == 3) out = RGB(c255(v[0]), c255(v[1]), c255(v[2]));
        else if (model == L"gray" && v.size() == 1) out = RGB(c255(v[0]), c255(v[0]), c255(v[0]));
        else if (model == L"cmyk" && v.size() == 4)
            out = RGB(c255((1 - v[0]) * (1 - v[3])), c255((1 - v[1]) * (1 - v[3])), c255((1 - v[2]) * (1 - v[3])));
        else return false;
        return true;
    }
    auto it = base.find(spec);
    if (it == base.end()) return false;
    out = it->second;
    source = L"xcolor 기본 색";
    return true;
}

static bool IsOneOf(const std::wstring& s, std::initializer_list<const wchar_t*> names) {
    for (auto n : names)
        if (s == n) return true;
    return false;
}

static bool ProjectDetail(int kind, const std::wstring& cmd, const std::wstring& value, Detail& d) {
    static const std::set<std::wstring> cmdDefs = {L"newcommand", L"renewcommand", L"providecommand",
                                                   L"DeclareRobustCommand", L"DeclareMathOperator", L"def",
                                                   L"NewDocumentCommand", L"RenewDocumentCommand",
                                                   L"ProvideDocumentCommand", L"newrobustcmd", L"let"};
    static const std::set<std::wstring> envDefs = {L"newenvironment", L"renewenvironment", L"NewDocumentEnvironment",
                                                   L"newtheorem", L"declaretheorem", L"newtcolorbox"};
    Hit h;
    if (kind == 0) {
        if (!FindDefinition(L"\\" + value, true, cmdDefs, h)) return false;
        d.title = L"\\" + value;
        d.body = L"이 프로젝트에서 직접 정의한 명령입니다.";
        DocEntry e;
        if (LookupCommand(value, e)) d.body += L"\n원래 LaTeX 뜻: " + e.desc;
        d.example = LineAt(h.text, h.pos);
        d.note = L"정의 위치: " + Where(h);
        return true;
    }
    if (kind == 1) {
        if (!FindDefinition(L"{" + value + L"}", false, envDefs, h)) return false;
        d.title = L"\\begin{" + value + L"} … \\end{" + value + L"}";
        d.body = h.text.compare(h.pos, 11, L"\\newtheorem") == 0 ? L"이 프로젝트에서 \\newtheorem으로 만든 정리형 환경입니다."
                                                                 : L"이 프로젝트에서 직접 정의한 환경입니다.";
        d.example = LineAt(h.text, h.pos);
        d.note = L"정의 위치: " + Where(h);
        return true;
    }
    if (IsOneOf(cmd, {L"ref", L"eqref", L"pageref", L"autoref", L"autopageref", L"cref", L"Cref", L"crefrange",
                      L"vref", L"nameref", L"labelcref", L"hyperref", L"label"})) {
        d.title = L"\\label{" + value + L"}";
        std::wstring token = L"\\label{" + value + L"}";
        for (auto& kv : g.buffers) {
            if (ExtOf(kv.first) != L"tex") continue;
            std::wstring t = BufferText(kv.first);
            size_t p = t.find(token);
            if (p == std::wstring::npos) continue;
            static const std::pair<const wchar_t*, const wchar_t*> kinds[] = {
                {L"sec", L"절"}, {L"ssec", L"소절"}, {L"subsec", L"소절"}, {L"ch", L"장"}, {L"chap", L"장"},
                {L"fig", L"그림"}, {L"tab", L"표"}, {L"eq", L"수식"}, {L"thm", L"정리"}, {L"lem", L"보조정리"},
                {L"def", L"정의"}, {L"app", L"부록"}, {L"lst", L"코드"}, {L"alg", L"알고리즘"}};
            std::wstring prefix = value.substr(0, value.find(L':'));
            d.body = L"이 이름표가 붙은 곳을 참조합니다.";
            for (auto& k : kinds)
                if (value.find(L':') != std::wstring::npos && prefix == k.first)
                    d.body = std::wstring(L"참조 대상: ") + k.second + L" — 번호가 자동으로 들어갑니다.";
            // the label's line, with the line before it for context
            size_t ls = p == 0 ? std::wstring::npos : t.rfind(L'\n', p - 1);
            std::wstring prev = (ls == std::wstring::npos || ls == 0) ? L"" : LineAt(t, ls);
            std::wstring cur = LineAt(t, p);
            d.example = (prev.empty() || cur.find(L"\\caption") != std::wstring::npos || cur.find(L"section") != std::wstring::npos)
                            ? cur : prev + L"\n" + cur;
            d.note = L"위치: " + Where({kv.first, t, p});
            return true;
        }
        if (cmd == L"label") return false;
        d.body = L"이 이름의 \\label을 프로젝트에서 찾을 수 없습니다. 이대로 컴파일하면 ??로 나옵니다.";
        return true;
    }
    if (IsOneOf(cmd, {L"cite", L"citep", L"citet", L"citealp", L"citealt", L"citeauthor", L"citeyear", L"parencite",
                      L"Parencite", L"textcite", L"Textcite", L"autocite", L"Autocite", L"footcite", L"supercite",
                      L"smartcite", L"fullcite", L"nocite", L"cites", L"Cite"})) {
        if (value == L"*") return false;
        d.title = value;
        for (auto& kv : g.buffers) {
            std::wstring ext = ExtOf(kv.first);
            if (ext != L"bib" && ext != L"tex") continue;
            std::wstring t = BufferText(kv.first);
            for (size_t p = t.find(value); p != std::wstring::npos; p = t.find(value, p + 1)) {
                size_t a = p, b = p + value.size();
                while (a > 0 && iswspace(t[a - 1])) a--;
                while (b < t.size() && iswspace(t[b])) b++;
                if (ext == L"bib") {
                    if (a == 0 || t[a - 1] != L'{' || b >= t.size() || t[b] != L',') continue;
                    size_t at = t.rfind(L'@', a - 1);
                    if (at == std::wstring::npos) continue;
                    std::wstring type = Lower(Trim(t.substr(at + 1, a - 1 - at - 1)));
                    size_t end = t.find(L"\n@", b);
                    std::wstring entry = t.substr(b, end == std::wstring::npos ? std::wstring::npos : end - b);
                    std::wstring title = BibField(entry, L"title"), author = BibField(entry, L"author"),
                                 year = BibField(entry, L"year"), where = BibField(entry, L"journal");
                    if (where.empty()) where = BibField(entry, L"booktitle");
                    if (where.empty()) where = BibField(entry, L"publisher");
                    if (year.empty()) year = BibField(entry, L"date");
                    author = ReplaceAll(author, L" and ", L", ");
                    d.body = title.empty() ? L"(제목 없음)" : title;
                    std::wstring info;
                    if (!author.empty()) info += L"저자: " + author;
                    if (!year.empty()) info += (info.empty() ? L"" : L"\n") + (L"연도: " + year);
                    if (!where.empty()) info += (info.empty() ? L"" : L"\n") + (L"출처: " + where);
                    d.example = info;
                    d.note = L"@" + type + L" · " + Where({kv.first, t, at});
                    return true;
                }
                // \bibitem{key} text
                if (a < 9 || t.compare(a - 1, 1, L"{") != 0 || t.rfind(L"\\bibitem", a) == std::wstring::npos) continue;
                size_t bi = t.rfind(L"\\bibitem", a);
                if (a - bi > 40 || b >= t.size() || t[b] != L'}') continue;
                d.body = LineAt(t, b + 1).substr(0);
                d.note = L"\\bibitem · " + Where({kv.first, t, bi});
                return true;
            }
        }
        d.body = L"이 키는 .bib 파일이나 \\bibitem에서 찾을 수 없습니다. 이대로 컴파일하면 [?]로 나옵니다.";
        return true;
    }
    if (IsFontCommand(cmd)) {
        d.title = value;
        d.fontFamily = value;
        if (g.fonts.empty()) d.body = L"글꼴 목록을 불러오는 중입니다.";
        else if (std::find(g.fonts.begin(), g.fonts.end(), value) != g.fonts.end())
            d.body = L"설치된 글꼴입니다. 아래는 이 글꼴로 쓴 예시입니다.";
        else
            d.body = L"XeLaTeX/LuaLaTeX가 찾을 수 있는 글꼴 목록에 없습니다. 컴파일하면 글꼴을 찾지 못한다는 오류가 납니다.";
        d.note = L"XeLaTeX · LuaLaTeX에서 사용";
        return true;
    }
    if (IsOneOf(cmd, {L"color", L"textcolor", L"colorbox", L"fcolorbox", L"pagecolor", L"rowcolor", L"cellcolor",
                      L"columncolor", L"colorlet"})) {
        COLORREF c;
        std::wstring source;
        if (!ColorValue(value, c, source)) return false;
        d.title = value;
        d.swatch = c;
        d.body = Format(L"RGB(%d, %d, %d) · #%02X%02X%02X", GetRValue(c), GetGValue(c), GetBValue(c), GetRValue(c),
                        GetGValue(c), GetBValue(c));
        d.note = source;
        return true;
    }
    if (IsOneOf(cmd, {L"input", L"include", L"subfile", L"subfileinclude", L"includeonly", L"InputIfFileExists",
                      L"includegraphics", L"includepdf", L"includesvg", L"bibliography", L"addbibresource"})) {
        std::wstring rel = NormJoinRel(MainDirRel(), value);
        std::vector<std::wstring> tries = {rel};
        if (ExtOf(rel).empty()) {
            if (IsOneOf(cmd, {L"includegraphics", L"includepdf", L"includesvg"}))
                for (auto x : {L".pdf", L".png", L".jpg", L".jpeg", L".eps", L".svg"}) tries.push_back(rel + x);
            else tries.push_back(rel + (cmd == L"bibliography" ? L".bib" : L".tex"));
        }
        d.title = value;
        for (auto& r : tries)
            for (auto& f : g.fileList)
                if (f.rel == r) {
                    d.body = L"작업 폴더의 파일입니다.";
                    if (ExtOf(r) == L"tex") {
                        std::wstring t = BufferText(r), head;
                        int lines = 0;
                        for (size_t a = 0; a < t.size() && lines < 4;) {
                            size_t b = t.find(L'\n', a);
                            if (b == std::wstring::npos) b = t.size();
                            std::wstring l = Trim(t.substr(a, b - a));
                            if (!l.empty()) {
                                head += (lines ? L"\n" : L"") + l;
                                lines++;
                            }
                            a = b + 1;
                        }
                        d.example = head;
                    }
                    d.note = L"경로: " + r;
                    return true;
                }
        d.body = L"작업 폴더에서 이 파일을 찾을 수 없습니다(컴파일 대상 폴더 기준 경로).";
        d.note = L"찾은 경로: " + rel;
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ compile

static DWORD WINAPI CompileThread(LPVOID p) {
    CompileJob* job = (CompileJob*)p;
    job->r = RunProcess(job->latexmk, job->args, job->dir, 180000);
    ReadFileBytes(job->log, job->logBytes);
    job->pdfExists = FileExists(job->pdf);
    if (!PostMessageW(job->hwnd, WM_APP_COMPILED, 0, (LPARAM)job)) delete job;
    return 0;
}

static void Compile() {
    KillTimer(g.hwnd, TIMER_AUTO);
    // The active tab may have just become a full document (or gained a % !TEX root line).
    SetCompileTarget(ResolveTarget(g.current));
    if (g.mainRel.empty()) {
        SetStatus(L"컴파일할 문서가 없습니다 — \\documentclass가 들어 있는 .tex 파일을 여세요");
        return;
    }
    if (g.latexmk.empty()) {
        MessageBoxW(g.hwnd, L"latexmk를 찾을 수 없습니다. TeX Live 또는 MiKTeX를 설치하고 PATH에 등록하세요.", kAppName,
                    MB_ICONERROR);
        return;
    }
    if (g.compiling) {
        g.pendingCompile = true;
        return;
    }
    if (!SaveAll()) return;
    static const wchar_t* flags[] = {L"-xelatex", L"-lualatex", L"-pdf"};
    CompileJob* job = new CompileJob();
    job->hwnd = g.hwnd;
    job->latexmk = g.latexmk;
    job->dir = DirName(AbsOf(g.mainRel));
    job->args = std::wstring(flags[g.engine]) +
                L" -interaction=nonstopmode -file-line-error -synctex=1 -outdir=.build " +
                QuoteArg(BaseName(g.mainRel));
    job->log = MainLog();
    job->pdf = MainPdf();
    job->target = g.mainRel;
    g.compiling = true;
    g.pdf.SetBusy(true);
    SetWindowTextW(g.btnCompile, L"컴파일 중…");
    SetStatus(L"컴파일 중… (" + g.mainRel + L")");
    HANDLE th = CreateThread(nullptr, 0, CompileThread, job, 0, nullptr);
    if (th) CloseHandle(th);
    else {
        delete job;
        g.compiling = false;
        g.pdf.SetBusy(false);
    }
}

static void OnCompiled(CompileJob* job) {
    g.compiling = false;
    g.pdf.SetBusy(false);
    SetWindowTextW(g.btnCompile, L"▶ 컴파일");

    std::vector<Issue> issues = ParseLatexLog(Utf8ToWide(job->logBytes), DirName(job->target));
    bool ok = job->r.started && !job->r.timedOut && job->r.exitCode == 0;
    int errs = 0, warns = 0, boxes = 0;
    for (auto& i : issues) {
        if (i.type == IssueType::Error) errs++;
        else if (i.type == IssueType::Warning) warns++;
        else boxes++;
    }
    if (!ok && errs == 0) {
        Issue it;
        it.type = IssueType::Error;
        it.message = !job->r.started  ? L"latexmk를 실행하지 못했습니다."
                     : job->r.timedOut ? L"컴파일 시간이 초과되었습니다 (180초)."
                                       : L"latexmk가 실패했습니다. 빌드 → 로그 보기로 전체 로그를 확인하세요.";
        std::wstring out = Utf8ToWide(job->r.output);
        if (out.size() > 300) out = out.substr(out.size() - 300);
        it.detail = Trim(out);
        issues.insert(issues.begin(), it);
        errs++;
    }
    std::stable_sort(issues.begin(), issues.end(),
                     [](const Issue& a, const Issue& b) { return (int)a.type < (int)b.type; });
    // If the user switched to another document while this one compiled, keep showing theirs.
    bool stillTarget = job->target == g.mainRel;
    if (stillTarget) {
        g.issueList = issues;
        RefreshIssueList();
        ApplyIssueMarksToEditor();
        if (job->pdfExists) g.pdf.Load(job->pdf);
    }

    double secs = job->r.ms / 1000.0;
    std::wstring msg = BaseName(job->target) + L": ";
    if (errs) msg += Format(L"오류 %d개 · 경고 %d · 조판 알림 %d · %.1f초", errs, warns, boxes, secs);
    else msg += Format(L"완료 · 경고 %d · 조판 알림 %d · %.1f초", warns, boxes, secs);
    SetStatus(msg);
    if (stillTarget && errs && !g.showIssues) {
        g.showIssues = true;
        SendMessageW(g.hwnd, WM_SIZE, 0, 0);
    }
    delete job;
    if (g.pendingCompile) {
        g.pendingCompile = false;
        Compile();
    }
}

// ------------------------------------------------------------------ SyncTeX

static std::vector<std::map<std::wstring, std::wstring>> ParseSynctex(const std::string& out) {
    std::vector<std::map<std::wstring, std::wstring>> recs;
    std::wstring w = Utf8ToWide(out);
    size_t pos = 0;
    while (pos < w.size()) {
        size_t e = w.find(L'\n', pos);
        if (e == std::wstring::npos) e = w.size();
        std::wstring line = w.substr(pos, e - pos);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        size_t c = line.find(L':');
        if (c != std::wstring::npos && c > 0) {
            std::wstring k = line.substr(0, c), v = line.substr(c + 1);
            bool keyOk = std::all_of(k.begin(), k.end(), [](wchar_t ch) { return iswalpha(ch); });
            if (keyOk) {
                if (k == L"Output") recs.emplace_back();
                else if (!recs.empty()) recs.back()[k] = v;
            }
        }
        pos = e + 1;
    }
    return recs;
}

static void SyncToPdf() {
    if (g.synctex.empty() || g.current.empty() || ExtOf(g.current) != L"tex" || !FileExists(MainPdf())) {
        SetStatus(L"PDF 위치 찾기: 먼저 컴파일하세요");
        return;
    }
    int line, col;
    g.editor.GetCaret(line, col);
    std::wstring args = L"view -i " + QuoteArg(Format(L"%d:%d:", line, col) + AbsOf(g.current)) + L" -o " +
                        QuoteArg(MainPdf());
    ProcResult r = RunProcess(g.synctex, args, DirName(AbsOf(g.mainRel)), 8000);
    for (auto& rec : ParseSynctex(r.output)) {
        if (!rec.count(L"Page")) continue;
        g.pdf.ShowSyncMark(_wtoi(rec[L"Page"].c_str()), _wtof(rec[L"h"].c_str()), _wtof(rec[L"v"].c_str()),
                           _wtof(rec[L"W"].c_str()), _wtof(rec[L"H"].c_str()));
        return;
    }
    SetStatus(L"이 위치는 PDF에서 찾지 못했습니다 (저장 후 다시 컴파일해 보세요)");
}

static void SyncFromPdf(int page, double x, double y) {
    if (g.synctex.empty() || g.mainRel.empty()) return;
    std::wstring args = L"edit -o " + QuoteArg(Format(L"%d:%.2f:%.2f:", page, x, y) + MainPdf());
    std::wstring mainDir = DirName(AbsOf(g.mainRel));
    ProcResult r = RunProcess(g.synctex, args, mainDir, 8000);
    for (auto& rec : ParseSynctex(r.output)) {
        if (!rec.count(L"Input")) continue;
        std::wstring input = ReplaceAll(rec[L"Input"], L"/", L"\\");
        if (!(input.size() > 1 && input[1] == L':') && !StartsWith(input, L"\\\\")) input = JoinPath(mainDir, input);
        std::wstring rel = RelativeTo(FullPath(input), g.workspace);
        if (!rel.empty() && g.buffers.count(rel)) {
            OpenFile(rel, _wtoi(rec[L"Line"].c_str()));
            return;
        }
    }
    SetStatus(L"이 위치에 해당하는 원고를 찾지 못했습니다");
}

// ------------------------------------------------------------------ dialogs

static std::wstring PickFolder(const std::wstring& start) {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog,
                                (void**)&dlg)))
        return result;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"작업 폴더 열기");
    IShellItem* folder = nullptr;
    if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_IShellItem, (void**)&folder))) {
        dlg->SetFolder(folder);
        folder->Release();
    }
    if (SUCCEEDED(dlg->Show(g.hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                result = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return result;
}

static std::vector<std::wstring> PickImages() {
    std::vector<std::wstring> out;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog,
                                (void**)&dlg)))
        return out;
    COMDLG_FILTERSPEC spec[] = {{L"그림 (png, jpg, pdf, eps)", L"*.png;*.jpg;*.jpeg;*.pdf;*.eps"},
                                {L"모든 파일", L"*.*"}};
    dlg->SetFileTypes(2, spec);
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"그림 추가 (images 폴더로 복사됩니다)");
    if (SUCCEEDED(dlg->Show(g.hwnd))) {
        IShellItemArray* arr = nullptr;
        if (SUCCEEDED(dlg->GetResults(&arr))) {
            DWORD n = 0;
            arr->GetCount(&n);
            for (DWORD i = 0; i < n; i++) {
                IShellItem* item = nullptr;
                if (SUCCEEDED(arr->GetItemAt(i, &item))) {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                        out.push_back(path);
                        CoTaskMemFree(path);
                    }
                    item->Release();
                }
            }
            arr->Release();
        }
    }
    dlg->Release();
    return out;
}

// Copies files into the workspace, replacing files of the same name.
// folder: workspace-relative folder to copy into (a drop on the file tree). Without one, a file whose
// name already exists once in the workspace replaces that file; others go to images\ or the root.
static void ImportFiles(const std::vector<std::wstring>& paths, const std::wstring* folder = nullptr) {
    int added = 0, replaced = 0;
    std::vector<std::wstring> failed;
    bool image = false;
    for (auto& src : paths) {
        std::wstring ext = ExtOf(src);
        if (!IsAssetExt(ext) && !IsTextExt(ext)) continue;
        if (IsInside(FullPath(src), g.workspace)) continue;  // already here
        std::wstring dest;
        if (folder) {
            dest = JoinPath(folder->empty() ? g.workspace : AbsOf(*folder), BaseName(src));
        } else {
            std::wstring match;
            int n = 0;
            for (auto& f : g.fileList)
                if (Lower(BaseName(f.rel)) == Lower(BaseName(src))) {
                    match = f.rel;
                    n++;
                }
            if (n == 1) dest = AbsOf(match);
            else dest = JoinPath(IsAssetExt(ext) ? JoinPath(g.workspace, L"images") : g.workspace, BaseName(src));
        }
        bool existed = FileExists(dest);
        EnsureDir(DirName(dest));
        if (existed) {  // a read-only copy would refuse to be replaced
            DWORD a = GetFileAttributesW(dest.c_str());
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY))
                SetFileAttributesW(dest.c_str(), a & ~FILE_ATTRIBUTE_READONLY);
        }
        if (!CopyFileW(src.c_str(), dest.c_str(), FALSE)) {
            failed.push_back(BaseName(src));
            continue;
        }
        if (existed) replaced++;
        else added++;
        image = image || IsAssetExt(ext);
    }
    CheckDiskChanges();  // shows the new files and reloads open ones that were replaced
    std::wstring msg;
    if (added && replaced) msg = Format(L"파일 %d개를 추가하고 %d개를 덮어썼습니다.", added, replaced);
    else if (added) msg = Format(L"파일 %d개를 추가했습니다.", added);
    else if (replaced) msg = Format(L"파일 %d개를 덮어썼습니다.", replaced);
    if (added && image) msg += L" 파일 목록에서 그림을 더블클릭하면 \\includegraphics가 들어갑니다.";
    if (!failed.empty()) {
        std::wstring names;
        for (auto& f : failed) names += (names.empty() ? L"" : L", ") + f;
        if (!msg.empty()) msg += L" ";
        msg += L"복사하지 못한 파일: " + names + L" (다른 프로그램이 쓰고 있는지 확인하세요)";
    }
    if (!msg.empty()) SetStatus(msg);
}

static void NewFile() {
    IFileSaveDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileSaveDialog,
                                (void**)&dlg)))
        return;
    COMDLG_FILTERSPEC spec[] = {{L"LaTeX 원고 (*.tex)", L"*.tex"}, {L"BibTeX (*.bib)", L"*.bib"},
                                {L"패키지/클래스 (*.sty, *.cls)", L"*.sty;*.cls"}};
    dlg->SetFileTypes(3, spec);
    dlg->SetDefaultExtension(L"tex");
    dlg->SetTitle(L"새 파일 (작업 폴더 안에 만드세요)");
    dlg->SetFileName(L"chapter.tex");
    IShellItem* folder = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(g.workspace.c_str(), nullptr, IID_IShellItem, (void**)&folder))) {
        dlg->SetFolder(folder);
        folder->Release();
    }
    std::wstring path;
    if (SUCCEEDED(dlg->Show(g.hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                path = p;
                CoTaskMemFree(p);
            }
            item->Release();
        }
    }
    dlg->Release();
    if (path.empty()) return;
    path = FullPath(path);
    if (!IsInside(path, g.workspace)) {
        MessageBoxW(g.hwnd, L"작업 폴더 안에 있는 파일만 만들 수 있습니다.", kAppName, MB_ICONWARNING);
        return;
    }
    std::wstring rel = RelativeTo(path, g.workspace);
    // Relative path from directory `fromDir` to `target` (both workspace-relative, '/' separated).
    auto relPath = [](const std::wstring& fromDir, const std::wstring& target) {
        auto split = [](const std::wstring& s) {
            std::vector<std::wstring> v;
            size_t a = 0;
            while (a < s.size()) {
                size_t b = s.find(L'/', a);
                if (b == std::wstring::npos) b = s.size();
                if (b > a) v.push_back(s.substr(a, b - a));
                a = b + 1;
            }
            return v;
        };
        std::vector<std::wstring> f = split(fromDir), t = split(target);
        size_t k = 0;
        while (k < f.size() && k + 1 < t.size() && f[k] == t[k]) k++;
        std::wstring r;
        for (size_t i = k; i < f.size(); i++) r += L"../";
        for (size_t i = k; i < t.size(); i++) r += t[i] + (i + 1 < t.size() ? L"/" : L"");
        return r;
    };
    // A file that does not exist yet, or exists but is empty, gets a template.
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    bool exists = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad) != 0;
    bool empty = !exists || (fad.nFileSizeLow == 0 && fad.nFileSizeHigh == 0);
    bool chapter = false;
    int caretLine = 0;
    if (empty && ExtOf(rel) == L"tex") {
        // Standalone document or chapter of the current target?
        if (!g.mainRel.empty() && rel != g.mainRel) {
            std::wstring mainName = BaseName(g.mainRel);
            std::wstring chapterText = L"장(chapter) 파일\n" + mainName + L"에 \\input으로 넣을 파일입니다. "
                                       L"이 파일을 보면서 컴파일해도 " + mainName + L"이(가) 컴파일됩니다.";
            TASKDIALOG_BUTTON buttons[] = {
                {1001, L"새 문서\n\\documentclass가 들어간 완전한 문서를 만듭니다. 이 문서가 컴파일 대상이 됩니다."},
                {1002, chapterText.c_str()},
            };
            TASKDIALOGCONFIG tc = {};
            tc.cbSize = sizeof(tc);
            tc.hwndParent = g.hwnd;
            tc.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
            tc.pszWindowTitle = kAppName;
            tc.pszMainInstruction = L"어떤 파일을 만들까요?";
            std::wstring content = rel;
            tc.pszContent = content.c_str();
            tc.cButtons = 2;
            tc.pButtons = buttons;
            tc.nDefaultButton = 1001;
            int choice = 0;
            if (FAILED(TaskDialogIndirect(&tc, &choice, nullptr, nullptr)) || choice == IDCANCEL) return;
            chapter = choice == 1002;
        }
        std::wstring body;
        if (chapter) {
            body = L"% !TEX root = " + relPath(DirName(rel), g.mainRel) + L"\n\n\\section{}\n\n";
            caretLine = 3;
        } else {
            body = L"\\documentclass[11pt,a4paper]{article}\n"
                   L"\\usepackage[hangul]{kotex}\n"
                   L"\\usepackage[a4paper, margin=25mm]{geometry}\n"
                   L"\n"
                   L"\\title{제목}\n"
                   L"\\author{}\n"
                   L"\\date{\\today}\n"
                   L"\n"
                   L"\\begin{document}\n"
                   L"\\maketitle\n"
                   L"\n"
                   L"\n"
                   L"\n"
                   L"\\end{document}\n";
            caretLine = 12;
        }
        EnsureDir(DirName(path));
        SaveTextFile(path, body, false, false);
        // The file may already be loaded (it existed, empty): refresh that copy too.
        auto bit = g.buffers.find(rel);
        if (bit != g.buffers.end()) {
            bit->second.text = body;
            bit->second.dirty = false;
            g.tabs.SetDirty(rel, false);
            if (rel == g.current) {
                g.editor.SetText(body);
                g.editor.MarkSaved();
            } else {
                ReleaseDoc(rel);
            }
        }
    } else if (!exists) {
        EnsureDir(DirName(path));
        SaveTextFile(path, L"", false, false);
    }
    LoadFiles();
    OpenFile(rel, caretLine, true);
    SetCompileTarget(ResolveTarget(rel));
    if (chapter) {
        std::wstring r = relPath(MainDirRel(), rel);
        if (EndsWith(r, L".tex")) r.resize(r.size() - 4);
        SetStatus(L"장 파일을 만들었습니다. " + BaseName(g.mainRel) + L"에 \\input{" + r + L"} 를 넣으세요.");
    } else if (ExtOf(rel) == L"tex") {
        SetStatus(L"새 문서를 만들었습니다. 이제 이 문서가 컴파일 대상입니다.");
    }
}

// ---- find / replace (modeless dialog from app.rc) ----

static std::wstring DlgText(int id) {
    HWND h = GetDlgItem(g.findDlg, id);
    int n = GetWindowTextLengthW(h);
    std::wstring s(n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize(n);
    return s;
}
static bool DlgChecked(int id) { return IsDlgButtonChecked(g.findDlg, id) == BST_CHECKED; }
static void DlgStatus(const std::wstring& s) { SetDlgItemTextW(g.findDlg, IDC_FIND_STATUS, s.c_str()); }

static void DoFind(bool down) {
    std::wstring what = DlgText(IDC_FIND_WHAT);
    if (what.empty()) return;
    bool found = g.editor.Find(what, down, DlgChecked(IDC_MATCHCASE), DlgChecked(IDC_WHOLEWORD), DlgChecked(IDC_REGEX));
    std::wstring msg = found ? L"" : L"찾을 수 없습니다: " + what;
    DlgStatus(msg);
    if (!found) {
        MessageBeep(MB_OK);
        SetStatus(msg);
    }
}

static INT_PTR CALLBACK FindDlgProc(HWND h, UINT msg, WPARAM wp, LPARAM) {
    switch (msg) {
    case WM_INITDIALOG:
        SendMessageW(GetDlgItem(h, IDC_FIND_STATUS), WM_SETFONT, (WPARAM)SendMessageW(h, WM_GETFONT, 0, 0), FALSE);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_FINDNEXT: DoFind(true); return TRUE;
        case IDC_FINDPREV: DoFind(false); return TRUE;
        case IDC_REPLACE: {
            std::wstring what = DlgText(IDC_FIND_WHAT);
            bool found = g.editor.ReplaceCurrent(what, DlgText(IDC_REPLACE_WITH), DlgChecked(IDC_MATCHCASE),
                                                 DlgChecked(IDC_WHOLEWORD), DlgChecked(IDC_REGEX));
            DlgStatus(found ? L"" : L"더 이상 찾을 수 없습니다");
            return TRUE;
        }
        case IDC_REPLACEALL: {
            int n = g.editor.ReplaceAll(DlgText(IDC_FIND_WHAT), DlgText(IDC_REPLACE_WITH), DlgChecked(IDC_MATCHCASE),
                                        DlgChecked(IDC_WHOLEWORD), DlgChecked(IDC_REGEX));
            DlgStatus(Format(L"%d곳을 바꿨습니다", n));
            SetStatus(Format(L"%d곳을 바꿨습니다", n));
            return TRUE;
        }
        case IDCANCEL:
            ShowWindow(h, SW_HIDE);
            g.editor.Focus();
            return TRUE;
        }
        break;
    case WM_CLOSE:
        ShowWindow(h, SW_HIDE);
        g.editor.Focus();
        return TRUE;
    }
    return FALSE;
}

static void ShowFind(bool replace) {
    if (!g.findDlg) {
        g.findDlg = CreateDialogW(g.inst, MAKEINTRESOURCEW(IDD_FIND), g.hwnd, FindDlgProc);
        if (!g.findDlg) return;
        RECT wr, dr;
        GetWindowRect(g.editor.Hwnd(), &wr);
        GetWindowRect(g.findDlg, &dr);
        SetWindowPos(g.findDlg, nullptr, wr.right - (dr.right - dr.left) - S(24), wr.top + S(12), 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER);
    }
    std::wstring sel = g.editor.SelectedText();
    if (!sel.empty() && sel.find(L'\n') == std::wstring::npos && sel.size() < 200)
        SetDlgItemTextW(g.findDlg, IDC_FIND_WHAT, sel.c_str());
    DlgStatus(L"");
    ShowWindow(g.findDlg, SW_SHOW);
    HWND field = GetDlgItem(g.findDlg, replace ? IDC_REPLACE_WITH : IDC_FIND_WHAT);
    SetFocus(field);
    SendMessageW(field, EM_SETSEL, 0, -1);
}

static void FindAgain(bool down) {
    if (!g.findDlg || DlgText(IDC_FIND_WHAT).empty()) {
        ShowFind(false);
        return;
    }
    DoFind(down);
}

// ------------------------------------------------------------------ UI construction

// Owner-drawn buttons track hover themselves so they can show a hover colour.
static LRESULT CALLBACK ButtonHoverProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE && g.hotButton != h) {
        HWND old = g.hotButton;
        g.hotButton = h;
        if (old) InvalidateRect(old, nullptr, FALSE);
        InvalidateRect(h, nullptr, FALSE);
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, h, 0};
        TrackMouseEvent(&tme);
    } else if (msg == WM_MOUSELEAVE && g.hotButton == h) {
        g.hotButton = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    }
    return DefSubclassProc(h, msg, wp, lp);
}

static HWND MakeButton(const wchar_t* text, int id, DWORD extra = 0) {
    HWND h = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | extra, 0, 0, 10, 10,
                             g.hwnd, (HMENU)(INT_PTR)id, g.inst, nullptr);
    SetWindowSubclass(h, ButtonHoverProc, 1, 0);
    return h;
}

static bool OnSidebar(HWND h) { return h == g.lblFiles || h == g.lblOutline || h == g.btnNewFile; }
static bool OnPdfBar(HWND h) {
    return h == g.lblZoom || h == g.btnZoomOut || h == g.btnZoomIn || h == g.btnFit || h == g.btnSync || h == g.btnOpenPdf;
}
static COLORREF BackgroundOf(HWND h) {
    return OnSidebar(h) ? theme::Sidebar : OnPdfBar(h) ? theme::Strip : theme::Chrome;
}

static void FillRound(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    Gdiplus::Graphics gr(dc);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath path;
    Gdiplus::REAL x = r.left + 0.5f, y = r.top + 0.5f, w = (Gdiplus::REAL)(r.right - r.left - 1),
                  hgt = (Gdiplus::REAL)(r.bottom - r.top - 1), d = (Gdiplus::REAL)(radius * 2);
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + hgt - d, d, d, 0, 90);
    path.AddArc(x, y + hgt - d, d, d, 90, 90);
    path.CloseFigure();
    Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
    gr.FillPath(&brush, &path);
    if (border != fill) {
        Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(border), GetGValue(border), GetBValue(border)), 1.0f);
        gr.DrawPath(&pen, &path);
    }
}

static void DrawButton(const DRAWITEMSTRUCT* d) {
    HWND h = d->hwndItem;
    RECT r = d->rcItem;
    bool primary = d->CtlID == IDC_COMPILE;
    bool pressed = d->itemState & ODS_SELECTED;
    bool disabled = d->itemState & ODS_DISABLED;
    bool hot = g.hotButton == h && !disabled;
    HBRUSH bg = CreateSolidBrush(BackgroundOf(h));
    FillRect(d->hDC, &r, bg);
    DeleteObject(bg);
    COLORREF fill, border, text;
    if (primary) {
        fill = pressed ? theme::AccentDark : hot ? RGB(0x22, 0x7B, 0xC8) : theme::Accent;
        border = fill;
        text = RGB(0xFF, 0xFF, 0xFF);
    } else {
        fill = pressed ? theme::AccentSoft : hot ? theme::AccentHover : theme::Surface;
        border = hot || pressed ? theme::BorderStrong : theme::Border;
        text = disabled ? theme::Faint : theme::Text;
    }
    FillRound(d->hDC, r, S(5), fill, border);
    wchar_t label[128] = L"";
    GetWindowTextW(h, label, 128);
    HFONT font = d->CtlID == IDC_BOLD ? g.boldFont : d->CtlID == IDC_ITALIC ? g.italicFont : g.uiFont;
    if (primary) font = g.boldFont;
    HGDIOBJ old = SelectObject(d->hDC, font);
    SetBkMode(d->hDC, TRANSPARENT);
    SetTextColor(d->hDC, text);
    if (pressed) OffsetRect(&r, 0, 1);
    DrawTextW(d->hDC, label, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(d->hDC, old);
}

// Outline entries: indentation encodes the heading level (3 spaces per level).
static void DrawOutlineItem(const DRAWITEMSTRUCT* d) {
    if (d->itemID == (UINT)-1) return;
    RECT r = d->rcItem;
    bool sel = d->itemState & ODS_SELECTED;
    HBRUSH bg = CreateSolidBrush(sel ? theme::AccentSoft : theme::Sidebar);
    FillRect(d->hDC, &r, bg);
    DeleteObject(bg);
    int len = (int)SendMessageW(d->hwndItem, LB_GETTEXTLEN, d->itemID, 0);
    std::wstring s(len + 1, L'\0');
    SendMessageW(d->hwndItem, LB_GETTEXT, d->itemID, (LPARAM)&s[0]);
    s.resize(len);
    size_t sp = s.find_first_not_of(L' ');
    int level = sp == std::wstring::npos ? 0 : (int)sp / 3;
    std::wstring text = sp == std::wstring::npos ? s : s.substr(sp);
    bool placeholder = g.outlineLines.empty();
    int x = r.left + S(14) + level * S(14);
    if (!placeholder) {
        // level marker: accent bar for chapters/sections, small dot below that
        int cy = (r.top + r.bottom) / 2;
        HBRUSH mb = CreateSolidBrush(level <= 1 ? theme::Accent : theme::Faint);
        RECT mr = level <= 1 ? RECT{x, cy - S(6), x + S(3), cy + S(6)} : RECT{x, cy - S(2), x + S(4), cy + S(2)};
        FillRect(d->hDC, &mr, mb);
        DeleteObject(mb);
        x += S(10);
    }
    RECT tr = {x, r.top, r.right - S(6), r.bottom};
    HGDIOBJ old = SelectObject(d->hDC, level <= 1 && !placeholder ? g.uiFont : g.uiFont);
    SetBkMode(d->hDC, TRANSPARENT);
    SetTextColor(d->hDC, placeholder ? theme::Faint : level <= 1 ? theme::Text : theme::Muted);
    DrawTextW(d->hDC, text.c_str(), -1, &tr, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(d->hDC, old);
}
static HWND MakeLabel(const wchar_t* text, int id, DWORD extra = 0) {
    return CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_NOPREFIX | extra, 0, 0, 10, 10, g.hwnd,
                           (HMENU)(INT_PTR)id, g.inst, nullptr);
}

static void ApplyFonts() {
    if (g.uiFont) DeleteObject(g.uiFont);
    NONCLIENTMETRICSW ncm = {sizeof(ncm)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, g.dpi);
    LOGFONTW lf = ncm.lfMessageFont;
    if (lf.lfHeight > -MulDiv(9, g.dpi, 72)) lf.lfHeight = -MulDiv(9, g.dpi, 72);  // at least 9pt
    g.uiFont = CreateFontIndirectW(&lf);
    for (HFONT* f : {&g.headerFont, &g.boldFont, &g.italicFont})
        if (*f) DeleteObject(*f);
    LOGFONTW b = lf;
    b.lfWeight = FW_SEMIBOLD;
    g.boldFont = CreateFontIndirectW(&b);
    LOGFONTW it = lf;
    it.lfItalic = TRUE;
    wcscpy(it.lfFaceName, L"Georgia");
    g.italicFont = CreateFontIndirectW(&it);
    LOGFONTW hd = lf;
    hd.lfWeight = FW_BOLD;
    hd.lfHeight = lf.lfHeight * 9 / 10;
    g.headerFont = CreateFontIndirectW(&hd);
    EnumChildWindows(g.hwnd, [](HWND h, LPARAM f) -> BOOL {
        if (GetParent(h) == g.hwnd && h != g.editor.Hwnd() && h != g.pdf.Hwnd()) SendMessageW(h, WM_SETFONT, f, TRUE);
        return TRUE;
    }, (LPARAM)g.uiFont);
    SendMessageW(g.lblFiles, WM_SETFONT, (WPARAM)g.headerFont, TRUE);
    SendMessageW(g.lblOutline, WM_SETFONT, (WPARAM)g.headerFont, TRUE);
    g.tabs.SetFont(g.uiFont);

    // file tree: DPI-sized icons and roomy rows
    if (g.treeImages) ImageList_Destroy(g.treeImages);
    g.treeImages = BuildIconList(S(16));
    TreeView_SetImageList(g.files, g.treeImages, TVSIL_NORMAL);
    g.tabs.SetImageList(g.treeImages, IconFor);
    TreeView_SetItemHeight(g.files, S(26));
    TreeView_SetIndent(g.files, S(12));
    SendMessageW(g.outline, LB_SETITEMHEIGHT, 0, S(26));
}

static void CopyPathToClipboard(const std::wstring& rel) {
    std::wstring path = AbsOf(rel);
    if (!OpenClipboard(g.hwnd)) return;
    EmptyClipboard();
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (path.size() + 1) * sizeof(wchar_t));
    if (mem) {
        memcpy(GlobalLock(mem), path.c_str(), (path.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(mem);
        SetClipboardData(CF_UNICODETEXT, mem);
    }
    CloseClipboard();
    SetStatus(L"경로를 복사했습니다: " + path);
}

static void RevealInExplorer(const std::wstring& rel) {
    ShellExecuteW(g.hwnd, L"open", L"explorer.exe", (L"/select," + QuoteArg(AbsOf(rel))).c_str(), nullptr, SW_SHOW);
}

static void TabContextMenu(std::wstring rel, POINT pt) {
    enum { CM_CLOSE = 1, CM_OTHERS, CM_RIGHT, CM_SAVED, CM_ALL, CM_MAIN, CM_COPY, CM_REVEAL };
    int idx = g.tabs.Find(rel);
    bool isRoot = false;
    for (auto& f : g.fileList)
        if (f.rel == rel) isRoot = f.root;
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, CM_CLOSE, L"닫기\tCtrl+W");
    AppendMenuW(m, MF_STRING | (g.tabs.Count() > 1 ? 0 : MF_GRAYED), CM_OTHERS, L"다른 탭 모두 닫기");
    AppendMenuW(m, MF_STRING | (idx + 1 < g.tabs.Count() ? 0 : MF_GRAYED), CM_RIGHT, L"오른쪽 탭 닫기");
    AppendMenuW(m, MF_STRING, CM_SAVED, L"저장된 탭 닫기");
    AppendMenuW(m, MF_STRING, CM_ALL, L"모두 닫기");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (isRoot && rel != g.mainRel ? 0 : MF_GRAYED), CM_MAIN, L"컴파일 대상으로 설정");
    AppendMenuW(m, MF_STRING, CM_COPY, L"경로 복사");
    AppendMenuW(m, MF_STRING, CM_REVEAL, L"파일 탐색기에서 보기");
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g.hwnd, nullptr);
    DestroyMenu(m);
    std::vector<std::wstring> list;
    switch (cmd) {
    case CM_CLOSE: CloseTab(rel); break;
    case CM_OTHERS:
        for (int i = 0; i < g.tabs.Count(); i++)
            if (g.tabs.At(i).rel != rel) list.push_back(g.tabs.At(i).rel);
        CloseTabs(list);
        break;
    case CM_RIGHT:
        for (int i = idx + 1; i < g.tabs.Count(); i++) list.push_back(g.tabs.At(i).rel);
        CloseTabs(list);
        break;
    case CM_SAVED:
        for (int i = 0; i < g.tabs.Count(); i++)
            if (!g.tabs.At(i).dirty) list.push_back(g.tabs.At(i).rel);
        CloseTabs(list);
        break;
    case CM_ALL:
        for (int i = 0; i < g.tabs.Count(); i++) list.push_back(g.tabs.At(i).rel);
        CloseTabs(list);
        break;
    case CM_MAIN:
        SetCompileTarget(rel);
        SetStatus(L"컴파일 대상: " + rel);
        break;
    case CM_COPY: CopyPathToClipboard(rel); break;
    case CM_REVEAL: RevealInExplorer(rel); break;
    }
}

static void InsertGraphics(const std::wstring& assetRel) {
    if (g.current.empty()) return;
    std::wstring rel = assetRel, md = MainDirRel();
    if (!md.empty() && StartsWith(rel, md + L"/")) rel = rel.substr(md.size() + 1);
    g.editor.InsertTemplate(L"\\includegraphics[width=0.8\\linewidth]{" + rel + L"}‸");
}

static void TreeContextMenu(int fileIndex, POINT pt) {
    enum { CM_OPEN = 1, CM_PIN, CM_TARGET, CM_INSERT, CM_COPY, CM_REVEAL, CM_NEW };
    HMENU m = CreatePopupMenu();
    std::wstring rel;
    if (fileIndex >= 0 && fileIndex < (int)g.fileList.size()) {
        const FileEntry& f = g.fileList[fileIndex];
        rel = f.rel;
        if (f.text) {
            AppendMenuW(m, MF_STRING, CM_OPEN, L"열기 (미리보기)");
            AppendMenuW(m, MF_STRING, CM_PIN, L"탭으로 열기");
            AppendMenuW(m, MF_STRING | (f.root && f.rel != g.mainRel ? 0 : MF_GRAYED), CM_TARGET, L"컴파일 대상으로 설정");
        } else {
            AppendMenuW(m, MF_STRING | (g.current.empty() ? MF_GRAYED : 0), CM_INSERT, L"\\includegraphics로 넣기");
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, CM_COPY, L"경로 복사");
        AppendMenuW(m, MF_STRING, CM_REVEAL, L"파일 탐색기에서 보기");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(m, MF_STRING, CM_NEW, L"새 파일...\tCtrl+N");
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g.hwnd, nullptr);
    DestroyMenu(m);
    switch (cmd) {
    case CM_OPEN: OpenFile(rel); break;
    case CM_PIN: OpenFile(rel, 0, true); break;
    case CM_TARGET: OpenFile(rel, 0, true); SetCompileTarget(rel); break;
    case CM_INSERT: InsertGraphics(rel); break;
    case CM_COPY: CopyPathToClipboard(rel); break;
    case CM_REVEAL: RevealInExplorer(rel); break;
    case CM_NEW: NewFile(); break;
    }
}

static void BuildMenu() {
    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, ID_FILE_NEW, L"새 파일...\tCtrl+N");
    AppendMenuW(file, MF_STRING, ID_FILE_OPENFOLDER, L"작업 폴더 열기...\tCtrl+O");
    AppendMenuW(file, MF_STRING, ID_FILE_SAVE, L"모두 저장\tCtrl+S");
    AppendMenuW(file, MF_STRING, ID_FILE_CLOSETAB, L"탭 닫기\tCtrl+W");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, ID_FILE_ADDIMAGE, L"그림 추가...");
    AppendMenuW(file, MF_STRING, ID_FILE_REFRESH, L"파일 목록 새로 고침");
    AppendMenuW(file, MF_STRING, ID_FILE_EXPLORER, L"탐색기에서 작업 폴더 열기");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, ID_FILE_EXIT, L"끝내기\tAlt+F4");

    HMENU edit = CreatePopupMenu();
    AppendMenuW(edit, MF_STRING, ID_EDIT_UNDO, L"실행 취소\tCtrl+Z");
    AppendMenuW(edit, MF_STRING, ID_EDIT_REDO, L"다시 실행\tCtrl+Y");
    AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(edit, MF_STRING, ID_EDIT_CUT, L"잘라내기\tCtrl+X");
    AppendMenuW(edit, MF_STRING, ID_EDIT_COPY, L"복사\tCtrl+C");
    AppendMenuW(edit, MF_STRING, ID_EDIT_PASTE, L"붙여넣기\tCtrl+V");
    AppendMenuW(edit, MF_STRING, ID_EDIT_SELALL, L"모두 선택\tCtrl+A");
    AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(edit, MF_STRING, ID_EDIT_FIND, L"찾기...\tCtrl+F");
    AppendMenuW(edit, MF_STRING, ID_EDIT_FINDNEXT, L"다음 찾기\tF3");
    AppendMenuW(edit, MF_STRING, ID_EDIT_FINDPREV, L"이전 찾기\tShift+F3");
    AppendMenuW(edit, MF_STRING, ID_EDIT_REPLACE, L"바꾸기...\tCtrl+H");
    AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(edit, MF_STRING, ID_EDIT_COMMENT, L"주석 토글\tCtrl+/");
    AppendMenuW(edit, MF_STRING, ID_EDIT_COMPLETE, L"자동 완성\tCtrl+Space");
    AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(edit, MF_STRING, ID_EDIT_FOLDALL, L"모두 접기\tAlt+0");
    AppendMenuW(edit, MF_STRING, ID_EDIT_UNFOLDALL, L"모두 펼치기\tAlt+Shift+0");

    g.snippetMenu = CreatePopupMenu();
    AppendMenuW(g.snippetMenu, MF_STRING, ID_FMT_BOLD, L"굵게\tCtrl+B");
    AppendMenuW(g.snippetMenu, MF_STRING, ID_FMT_ITALIC, L"강조\tCtrl+I");
    AppendMenuW(g.snippetMenu, MF_STRING, ID_FMT_MATH, L"인라인 수식\tCtrl+M");
    AppendMenuW(g.snippetMenu, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < sizeof(kSnippets) / sizeof(kSnippets[0]); i++)
        AppendMenuW(g.snippetMenu, MF_STRING, ID_SNIP_BASE + (UINT)i, kSnippets[i].label);

    HMENU build = CreatePopupMenu();
    AppendMenuW(build, MF_STRING, ID_BUILD_COMPILE, L"컴파일\tCtrl+Enter / F5");
    AppendMenuW(build, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(build, MF_STRING, ID_BUILD_XE, L"XeLaTeX");
    AppendMenuW(build, MF_STRING, ID_BUILD_LUA, L"LuaLaTeX");
    AppendMenuW(build, MF_STRING, ID_BUILD_PDF, L"pdfLaTeX");
    AppendMenuW(build, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(build, MF_STRING, ID_BUILD_AUTO, L"입력 멈추면 자동 컴파일");
    AppendMenuW(build, MF_STRING, ID_BUILD_LOG, L"로그 파일 열기");
    AppendMenuW(build, MF_STRING, ID_BUILD_CLEAN, L"빌드 폴더(.build) 정리");

    HMENU view = CreatePopupMenu();
    AppendMenuW(view, MF_STRING, ID_TAB_NEXT, L"다음 탭\tCtrl+Tab");
    AppendMenuW(view, MF_STRING, ID_TAB_PREV, L"이전 탭\tCtrl+Shift+Tab");
    AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(view, MF_STRING, ID_VIEW_SYNC, L"커서 위치를 PDF에서 보기\tCtrl+J");
    AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(view, MF_STRING, ID_VIEW_ZOOMIN, L"PDF 확대\tCtrl+=");
    AppendMenuW(view, MF_STRING, ID_VIEW_ZOOMOUT, L"PDF 축소\tCtrl+-");
    AppendMenuW(view, MF_STRING, ID_VIEW_FIT, L"PDF 폭에 맞춤\tCtrl+0");
    AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(view, MF_STRING, ID_VIEW_ISSUES, L"문제 패널\tF8");
    AppendMenuW(view, MF_STRING, ID_VIEW_ANNOT, L"오류 메시지를 줄 아래에 표시");
    AppendMenuW(view, MF_STRING, ID_VIEW_OPENPDF, L"PDF를 기본 뷰어로 열기");

    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, ID_HELP_KEYS, L"단축키");
    AppendMenuW(help, MF_STRING, ID_HELP_ABOUT, L"정보");

    g.menu = CreateMenu();
    AppendMenuW(g.menu, MF_POPUP, (UINT_PTR)file, L"파일(&F)");
    AppendMenuW(g.menu, MF_POPUP, (UINT_PTR)edit, L"편집(&E)");
    AppendMenuW(g.menu, MF_POPUP, (UINT_PTR)g.snippetMenu, L"삽입(&I)");
    AppendMenuW(g.menu, MF_POPUP, (UINT_PTR)build, L"빌드(&B)");
    AppendMenuW(g.menu, MF_POPUP, (UINT_PTR)view, L"보기(&V)");
    AppendMenuW(g.menu, MF_POPUP, (UINT_PTR)help, L"도움말(&H)");
    SetMenu(g.hwnd, g.menu);

    ACCEL acc[] = {
        {FCONTROL | FVIRTKEY, 'S', ID_FILE_SAVE},
        {FCONTROL | FVIRTKEY, 'W', ID_FILE_CLOSETAB},
        {FCONTROL | FVIRTKEY, VK_F4, ID_FILE_CLOSETAB},
        {FCONTROL | FVIRTKEY, VK_TAB, ID_TAB_NEXT},
        {FCONTROL | FSHIFT | FVIRTKEY, VK_TAB, ID_TAB_PREV},
        {FCONTROL | FVIRTKEY, VK_NEXT, ID_TAB_NEXT},
        {FCONTROL | FVIRTKEY, VK_PRIOR, ID_TAB_PREV},
        {FCONTROL | FVIRTKEY, 'N', ID_FILE_NEW},
        {FCONTROL | FVIRTKEY, 'O', ID_FILE_OPENFOLDER},
        {FCONTROL | FVIRTKEY, VK_RETURN, ID_BUILD_COMPILE},
        {FVIRTKEY, VK_F5, ID_BUILD_COMPILE},
        {FCONTROL | FVIRTKEY, 'J', ID_VIEW_SYNC},
        {FCONTROL | FVIRTKEY, 'B', ID_FMT_BOLD},
        {FCONTROL | FVIRTKEY, 'I', ID_FMT_ITALIC},
        {FCONTROL | FVIRTKEY, 'M', ID_FMT_MATH},
        {FCONTROL | FVIRTKEY, VK_OEM_2, ID_EDIT_COMMENT},
        {FCONTROL | FVIRTKEY, VK_DIVIDE, ID_EDIT_COMMENT},
        {FCONTROL | FVIRTKEY, 'F', ID_EDIT_FIND},
        {FCONTROL | FVIRTKEY, 'H', ID_EDIT_REPLACE},
        {FVIRTKEY, VK_F3, ID_EDIT_FINDNEXT},
        {FSHIFT | FVIRTKEY, VK_F3, ID_EDIT_FINDPREV},
        {FCONTROL | FVIRTKEY, VK_SPACE, ID_EDIT_COMPLETE},
        {FVIRTKEY, VK_F8, ID_VIEW_ISSUES},
        {FCONTROL | FVIRTKEY, VK_OEM_PLUS, ID_VIEW_ZOOMIN},
        {FCONTROL | FVIRTKEY, VK_OEM_MINUS, ID_VIEW_ZOOMOUT},
        {FCONTROL | FVIRTKEY, '0', ID_VIEW_FIT},
        {FALT | FVIRTKEY, '0', ID_EDIT_FOLDALL},
        {FALT | FSHIFT | FVIRTKEY, '0', ID_EDIT_UNFOLDALL},
    };
    g.accel = CreateAcceleratorTableW(acc, sizeof(acc) / sizeof(acc[0]));
}

static void UpdateMenuChecks() {
    CheckMenuRadioItem(g.menu, ID_BUILD_XE, ID_BUILD_PDF, ID_BUILD_XE + g.engine, MF_BYCOMMAND);
    CheckMenuItem(g.menu, ID_BUILD_AUTO, g.autoCompile ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g.menu, ID_VIEW_ISSUES, g.showIssues ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g.menu, ID_VIEW_ANNOT, g.editor.AnnotationsVisible() ? MF_CHECKED : MF_UNCHECKED);
    SendMessageW(g.cbEngine, CB_SETCURSEL, g.engine, 0);
    SendMessageW(g.chkAuto, BM_SETCHECK, g.autoCompile ? BST_CHECKED : BST_UNCHECKED, 0);
}

static void UpdateZoomLabel() {
    // 100% = actual size: one PDF point is dpi/72 device pixels.
    std::wstring t = Format(L"%d%%", (int)(g.pdf.Scale() * 72.0 / g.dpi * 100 + 0.5));
    if (g.pdf.IsFit()) t = L"맞춤 " + t;
    SetWindowTextW(g.lblZoom, t.c_str());
}

static void CreateControls() {
    g.brChrome = CreateSolidBrush(theme::Chrome);
    g.brSidebar = CreateSolidBrush(theme::Sidebar);
    g.brStrip = CreateSolidBrush(theme::Strip);
    g.btnCompile = MakeButton(L"▶  컴파일", IDC_COMPILE);
    g.lblEngine = MakeLabel(L"엔진", IDC_LBL_ENGINE, SS_CENTERIMAGE);
    g.cbEngine = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0, 10,
                                 10, g.hwnd, (HMENU)IDC_ENGINE, g.inst, nullptr);
    SendMessageW(g.cbEngine, CB_ADDSTRING, 0, (LPARAM)L"XeLaTeX");
    SendMessageW(g.cbEngine, CB_ADDSTRING, 0, (LPARAM)L"LuaLaTeX");
    SendMessageW(g.cbEngine, CB_ADDSTRING, 0, (LPARAM)L"pdfLaTeX");
    // current compile target, drawn in WM_DRAWITEM; click for a list of compilable documents
    g.lblMain = MakeLabel(L"", IDC_LBL_MAIN, SS_OWNERDRAW | SS_NOTIFY);
    g.chkAuto = CreateWindowExW(0, L"BUTTON", L"자동 컴파일", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0,
                                10, 10, g.hwnd, (HMENU)IDC_AUTO, g.inst, nullptr);
    g.btnBold = MakeButton(L"B", IDC_BOLD);
    g.btnItalic = MakeButton(L"I", IDC_ITALIC);
    g.btnMath = MakeButton(L"∑", IDC_MATH);
    g.btnInsert = MakeButton(L"삽입 ▾", IDC_INSERT);

    g.lblFiles = MakeLabel(L"파일", IDC_LBL_FILES, SS_CENTERIMAGE);
    g.btnNewFile = MakeButton(L"+", IDC_NEWFILE);
    g.files = CreateWindowExW(0, WC_TREEVIEWW, L"",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_LINESATROOT |
                                  TVS_SHOWSELALWAYS | TVS_FULLROWSELECT | TVS_TRACKSELECT | TVS_NOHSCROLL,
                              0, 0, 10, 10, g.hwnd, (HMENU)IDC_FILES, g.inst, nullptr);
    SetWindowTheme(g.files, L"Explorer", nullptr);  // modern chevrons and soft blue selection
    SendMessageW(g.files, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);  // no dotted focus box
    TreeView_SetExtendedStyle(g.files, TVS_EX_DOUBLEBUFFER | TVS_EX_FADEINOUTEXPANDOS,
                              TVS_EX_DOUBLEBUFFER | TVS_EX_FADEINOUTEXPANDOS);
    TreeView_SetBkColor(g.files, theme::Sidebar);
    TreeView_SetTextColor(g.files, theme::Text);
    g.lblOutline = MakeLabel(L"개요", IDC_LBL_OUTLINE, SS_CENTERIMAGE);
    g.outline = CreateWindowExW(0, L"LISTBOX", L"",
                                WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                                    LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                0, 0, 10, 10, g.hwnd, (HMENU)IDC_OUTLINE, g.inst, nullptr);

    g.tabs.Create(g.hwnd, IDC_TABS);
    g.editor.Create(g.hwnd, IDC_EDITOR);
    g.issues = CreateWindowExW(0, WC_LISTVIEWW, L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                                   LVS_NOSORTHEADER,
                               0, 0, 10, 10, g.hwnd, (HMENU)IDC_ISSUES, g.inst, nullptr);
    ListView_SetExtendedListViewStyle(g.issues, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    SetWindowTheme(g.issues, L"Explorer", nullptr);
    ListView_SetBkColor(g.issues, theme::EditorBg);
    ListView_SetTextBkColor(g.issues, theme::EditorBg);
    ListView_SetTextColor(g.issues, theme::Text);
    LVCOLUMNW col = {};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = (LPWSTR)L"종류";
    col.cx = S(52);
    ListView_InsertColumn(g.issues, 0, &col);
    col.pszText = (LPWSTR)L"위치";
    col.cx = S(120);
    ListView_InsertColumn(g.issues, 1, &col);
    col.pszText = (LPWSTR)L"메시지";
    col.cx = S(600);
    ListView_InsertColumn(g.issues, 2, &col);

    g.btnZoomOut = MakeButton(L"−", IDC_ZOOMOUT);
    g.lblZoom = MakeLabel(L"", IDC_LBL_ZOOM, SS_CENTER | SS_CENTERIMAGE);
    g.btnZoomIn = MakeButton(L"+", IDC_ZOOMIN);
    g.btnFit = MakeButton(L"폭 맞춤", IDC_FIT);
    g.btnSync = MakeButton(L"← 원고 / PDF →", IDC_SYNC);
    g.btnOpenPdf = MakeButton(L"PDF 열기", IDC_OPENPDF);

    g.pdf.Create(g.hwnd, IDC_PDF);
    g.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, g.hwnd,
                               (HMENU)IDC_STATUS, g.inst, nullptr);
    SetWindowTheme(g.status, L"", L"");  // unthemed so the background colour applies
    SendMessageW(g.status, SB_SETBKCOLOR, 0, theme::Strip);

    ApplyFonts();
}

// Layout moves every child through one DeferWindowPos batch, so a resize never shows
// half-moved controls (the cause of trails while dragging the splitter).
static HDWP g_dwp = nullptr;
static void MoveChild(HWND h, int x, int y, int w, int hgt, BOOL) {
    // Panes whose size changes are fully repainted (SWP_NOCOPYBITS: no stale copy of the old contents).
    // Buttons and labels only move, so their pixels are copied instead of redrawn (redrawing the GDI+
    // rounded buttons on every drag step was the most expensive part of a splitter drag).
    bool pane = h == g.editor.Hwnd() || h == g.pdf.Hwnd() || h == g.tabs.Hwnd() || h == g.issues || h == g.files ||
                h == g.outline;
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | (pane ? SWP_NOCOPYBITS : 0);
    if (g_dwp)
        g_dwp = DeferWindowPos(g_dwp, h, nullptr, x, y, w, hgt, flags);
    else MoveWindow(h, x, y, w, hgt, TRUE);
}

static void LayoutChildren();

static void Layout() {
    if (!g.status) return;
    g_dwp = BeginDeferWindowPos(32);
    LayoutChildren();
    if (g_dwp) EndDeferWindowPos(g_dwp);
    g_dwp = nullptr;
}

static void LayoutChildren() {
    RECT rc;
    GetClientRect(g.hwnd, &rc);
    SendMessageW(g.status, WM_SIZE, 0, 0);
    RECT sr;
    GetWindowRect(g.status, &sr);
    int statusH = sr.bottom - sr.top;
    int parts[] = {std::max(100, (int)rc.right - S(300)), std::max(150, (int)rc.right - S(150)), -1};
    SendMessageW(g.status, SB_SETPARTS, 3, (LPARAM)parts);

    int pad = S(6), btnH = S(30), top = S(8);
    int toolbarH = btnH + 2 * top;
    g.toolbarH = toolbarH;
    g.toolbarSeps.clear();
    int x = S(10);
    auto place = [&](HWND h, int w, int height = 0) {
        // combo boxes size their own edit field; centre them vertically
        int y = height ? top + (btnH - S(24)) / 2 : top;
        MoveChild(h, x, y, w, height ? height : btnH, TRUE);
        x += w + pad;
    };
    auto sep = [&]() {
        x += S(6);
        g.toolbarSeps.push_back(x);
        x += S(6) + 1;
    };
    place(g.btnCompile, S(100));
    place(g.lblMain, S(220));
    place(g.chkAuto, S(104));
    sep();
    place(g.lblEngine, S(30));
    place(g.cbEngine, S(104), S(200));
    sep();
    place(g.btnBold, S(32));
    place(g.btnItalic, S(32));
    place(g.btnMath, S(32));
    place(g.btnInsert, S(76));

    int y0 = toolbarH, y1 = rc.bottom - statusH;
    int sideW = S(g.sideW96);
    int pdfW = std::max(S(240), std::min(S(g.pdfW96), (int)rc.right - sideW - S(320)));
    int splitW = S(6);
    int pdfX = rc.right - pdfW;
    int editX = sideW, editW = std::max(0, pdfX - splitW - sideW);
    g.splitter = {pdfX - splitW, y0, pdfX, y1};
    g.sideRect = {0, y0, sideW, y1};

    int issuesH = g.showIssues ? S(150) : 0;
    int tabH = g.tabs.PreferredHeight();
    g.pdfBarRect = {pdfX, y0, (LONG)rc.right, y0 + tabH};

    // sidebar: headers line up with the tab strip
    int headH = tabH, innerW = sideW - 1, padL = S(14);
    int avail = y1 - y0;
    int filesH = std::max(S(80), avail * 50 / 100 - headH);
    MoveChild(g.lblFiles, padL, y0, innerW - padL - S(34), headH, TRUE);
    MoveChild(g.btnNewFile, innerW - S(32), y0 + (headH - S(24)) / 2, S(24), S(24), TRUE);
    MoveChild(g.files, S(4), y0 + headH, innerW - S(4), filesH, TRUE);
    int oy = y0 + headH + filesH;
    MoveChild(g.lblOutline, padL, oy, innerW - padL, headH, TRUE);
    MoveChild(g.outline, 0, oy + headH, innerW, std::max(0, y1 - oy - headH), TRUE);
    MoveChild(g.tabs.Hwnd(), editX, y0, editW, tabH, TRUE);
    MoveChild(g.editor.Hwnd(), editX, y0 + tabH, editW, std::max(0, avail - issuesH - tabH), TRUE);
    ShowWindow(g.issues, g.showIssues ? SW_SHOW : SW_HIDE);
    if (g.showIssues) {
        MoveChild(g.issues, editX, y1 - issuesH, editW, issuesH, TRUE);
        int rest = editW - S(52) - S(120) - GetSystemMetrics(SM_CXVSCROLL) - S(6);
        ListView_SetColumnWidth(g.issues, 0, S(52));
        ListView_SetColumnWidth(g.issues, 1, S(120));
        ListView_SetColumnWidth(g.issues, 2, std::max(S(200), rest));
    }

    int pbH = S(26), pbY = y0 + (tabH - pbH) / 2;  // PDF toolbar lines up with the tab strip
    x = pdfX + S(4);
    auto placePdf = [&](HWND h, int w) {
        MoveChild(h, x, pbY, w, pbH, TRUE);
        x += w + S(4);
    };
    placePdf(g.btnZoomOut, S(28));
    placePdf(g.lblZoom, S(78));
    placePdf(g.btnZoomIn, S(28));
    placePdf(g.btnFit, S(64));
    int right = rc.right - S(4);
    MoveChild(g.btnOpenPdf, right - S(72), pbY, S(72), pbH, TRUE);
    MoveChild(g.btnSync, right - S(72) - S(4) - S(120), pbY, S(120), pbH, TRUE);
    int pdfTop = y0 + tabH;
    MoveChild(g.pdf.Hwnd(), pdfX, pdfTop, pdfW, std::max(0, y1 - pdfTop), TRUE);
    InvalidateRect(g.hwnd, &g.splitter, TRUE);
}

// ------------------------------------------------------------------ commands

static void OnCommand(int id, int code, HWND ctl) {
    if (id >= ID_SNIP_BASE && id < ID_SNIP_BASE + (int)(sizeof(kSnippets) / sizeof(kSnippets[0]))) {
        g.editor.InsertTemplate(kSnippets[id - ID_SNIP_BASE].tpl);
        return;
    }
    switch (id) {
    case IDC_COMPILE:
    case ID_BUILD_COMPILE: Compile(); break;
    case IDC_ENGINE:
        if (code == CBN_SELCHANGE) {
            g.engine = (int)SendMessageW(g.cbEngine, CB_GETCURSEL, 0, 0);
            UpdateMenuChecks();
            g.editor.Focus();
        }
        break;
    case ID_BUILD_XE:
    case ID_BUILD_LUA:
    case ID_BUILD_PDF:
        g.engine = id - ID_BUILD_XE;
        UpdateMenuChecks();
        break;
    case IDC_LBL_MAIN:
        if (code == STN_CLICKED) {
            // Clicking the target label lists the compilable documents; picking one opens it.
            HMENU m = CreatePopupMenu();
            std::vector<std::wstring> roots;
            for (auto& f : g.fileList)
                if (f.root) {
                    roots.push_back(f.rel);
                    AppendMenuW(m, MF_STRING | (f.rel == g.mainRel ? MF_CHECKED : 0), roots.size(), f.rel.c_str());
                }
            if (roots.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"(\\documentclass가 있는 문서가 없습니다)");
            RECT r;
            GetWindowRect(g.lblMain, &r);
            int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, g.hwnd, nullptr);
            DestroyMenu(m);
            if (cmd > 0 && cmd <= (int)roots.size()) OpenFile(roots[cmd - 1], 0, true);
        }
        break;
    case IDC_AUTO:
        g.autoCompile = SendMessageW(g.chkAuto, BM_GETCHECK, 0, 0) == BST_CHECKED;
        UpdateMenuChecks();
        break;
    case ID_BUILD_AUTO:
        g.autoCompile = !g.autoCompile;
        UpdateMenuChecks();
        break;
    case ID_BUILD_LOG:
        if (FileExists(MainLog())) ShellExecuteW(g.hwnd, L"open", L"notepad.exe", QuoteArg(MainLog()).c_str(), nullptr, SW_SHOW);
        else SetStatus(L"로그 파일이 아직 없습니다");
        break;
    case ID_BUILD_CLEAN:
        if (!g.mainRel.empty()) {
            g.pdf.Clear();
            DeleteTree(MainBuildDir());
            g.issueList.clear();
            RefreshIssueList();
            ApplyIssueMarksToEditor();
            SetStatus(L".build 폴더를 정리했습니다");
        }
        break;
    case IDC_BOLD:
    case ID_FMT_BOLD: g.editor.Wrap(L"\\textbf{", L"}"); break;
    case IDC_ITALIC:
    case ID_FMT_ITALIC: g.editor.Wrap(L"\\emph{", L"}"); break;
    case IDC_MATH:
    case ID_FMT_MATH: g.editor.Wrap(L"$", L"$"); break;
    case IDC_INSERT: {
        RECT r;
        GetWindowRect(g.btnInsert, &r);
        TrackPopupMenu(g.snippetMenu, TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, g.hwnd, nullptr);
        break;
    }
    case ID_EDIT_UNDO: g.editor.Undo(); break;
    case ID_EDIT_REDO: g.editor.Redo(); break;
    case ID_EDIT_CUT: g.editor.Cut(); break;
    case ID_EDIT_COPY: g.editor.Copy(); break;
    case ID_EDIT_PASTE: g.editor.Paste(); break;
    case ID_EDIT_SELALL: g.editor.SelectAll(); break;
    case ID_EDIT_FIND: ShowFind(false); break;
    case ID_EDIT_REPLACE: ShowFind(true); break;
    case ID_EDIT_FINDNEXT: FindAgain(true); break;
    case ID_EDIT_FINDPREV: FindAgain(false); break;
    case ID_EDIT_COMMENT: g.editor.ToggleComment(); break;
    case ID_EDIT_COMPLETE: g.editor.ShowCompletion(true); break;
    case ID_FILE_NEW: NewFile(); break;
    case ID_FILE_OPENFOLDER: {
        if (!ConfirmDiscard()) break;
        std::wstring dir = PickFolder(g.workspace);
        if (!dir.empty()) OpenWorkspace(dir, L"main.tex");
        break;
    }
    case ID_FILE_SAVE:
        if (SaveAll()) {
            SetStatus(L"모두 저장했습니다");
            if (g.autoCompile) Compile();
        }
        break;
    case ID_FILE_ADDIMAGE: ImportFiles(PickImages()); break;
    case ID_FILE_REFRESH: LoadFiles(); break;
    case ID_FILE_EXPLORER: ShellExecuteW(g.hwnd, L"open", g.workspace.c_str(), nullptr, nullptr, SW_SHOW); break;
    case ID_FILE_EXIT: SendMessageW(g.hwnd, WM_CLOSE, 0, 0); break;
    case ID_FILE_CLOSETAB:
        if (!g.current.empty()) CloseTab(g.current);
        break;
    case ID_TAB_NEXT: CycleTab(1); break;
    case ID_TAB_PREV: CycleTab(-1); break;
    case IDC_SYNC:
    case ID_VIEW_SYNC: SyncToPdf(); break;
    case IDC_ZOOMIN:
    case ID_VIEW_ZOOMIN: g.pdf.ZoomIn(); UpdateZoomLabel(); break;
    case IDC_ZOOMOUT:
    case ID_VIEW_ZOOMOUT: g.pdf.ZoomOut(); UpdateZoomLabel(); break;
    case IDC_FIT:
    case ID_VIEW_FIT: g.pdf.ZoomFit(); UpdateZoomLabel(); break;
    case ID_EDIT_FOLDALL: g.editor.FoldAll(false); break;
    case ID_EDIT_UNFOLDALL: g.editor.FoldAll(true); break;
    case ID_VIEW_ANNOT:
        g.editor.SetAnnotationsVisible(!g.editor.AnnotationsVisible());
        UpdateMenuChecks();
        break;
    case ID_VIEW_ISSUES:
        g.showIssues = !g.showIssues;
        UpdateMenuChecks();
        Layout();
        break;
    case IDC_OPENPDF:
    case ID_VIEW_OPENPDF:
        if (!g.mainRel.empty() && FileExists(MainPdf())) ShellExecuteW(g.hwnd, L"open", MainPdf().c_str(), nullptr, nullptr, SW_SHOW);
        else SetStatus(L"PDF가 아직 없습니다 — 먼저 컴파일하세요");
        break;
    case IDC_NEWFILE: NewFile(); break;
    case IDC_OUTLINE:
        if (code == LBN_SELCHANGE) {
            int i = (int)SendMessageW(g.outline, LB_GETCURSEL, 0, 0);
            if (i >= 0 && i < (int)g.outlineLines.size()) g.editor.JumpToLine(g.outlineLines[i]);
        }
        break;
    case ID_HELP_KEYS:
        MessageBoxW(g.hwnd,
                    L"Ctrl+Enter / F5\t저장 후 컴파일\n"
                    L"Ctrl+S\t\t모두 저장\n"
                    L"Ctrl+J\t\t커서 위치를 PDF에서 보기\n"
                    L"PDF 더블클릭\t해당 원고 위치로 이동\n"
                    L"Ctrl+B / I / M\t굵게 / 강조 / 인라인 수식\n"
                    L"Ctrl+/\t\t주석 토글\n"
                    L"Ctrl+Space\t자동 완성 (\\명령, \\begin, \\ref, \\cite)\n"
                    L"Tab / Shift+Tab\t들여쓰기 / 내어쓰기\n"
                    L"Ctrl+F, F3, Ctrl+H\t찾기, 다음 찾기, 바꾸기\n"
                    L"Ctrl+휠, Ctrl+= / -\tPDF 확대 / 축소\n"
                    L"Ctrl+0\t\tPDF 폭 맞춤\n"
                    L"Ctrl+W\t\t탭 닫기\n"
                    L"Ctrl+Tab / Ctrl+Shift+Tab\t다음 / 이전 탭\n"
                    L"파일 목록 클릭\t미리보기 탭 (두 번 클릭하면 고정)\n"
                    L"Alt+0 / Alt+Shift+0\t모두 접기 / 펼치기\n"
                    L"Alt+드래그\t사각형(세로) 선택\n"
                    L"Ctrl+클릭\t여러 곳에 커서 추가\n"
                    L"Ctrl+D\t\t현재 줄 복제\n"
                    L"Ctrl+휠 (원고)\t글자 크기 조절\n"
                    L"F8\t\t문제 패널 보이기/숨기기",
                    L"단축키", MB_OK | MB_ICONINFORMATION);
        break;
    case ID_HELP_ABOUT:
        MessageBoxW(g.hwnd,
                    (std::wstring(L"TeX 조판기 1.0\n\n네이티브 Windows LaTeX 편집기 (C++ / Win32)\n\n") +
                     L"latexmk:\t" + (g.latexmk.empty() ? L"(없음)" : g.latexmk) + L"\nsynctex:\t" +
                     (g.synctex.empty() ? L"(없음)" : g.synctex) + L"\nGhostscript:\t" + (g.gs.empty() ? L"(없음)" : g.gs) +
                     L"\n작업 폴더:\t" + g.workspace)
                        .c_str(),
                    L"정보", MB_OK | MB_ICONINFORMATION);
        break;
    }
    (void)ctl;
}

static int TreeFileIndex(HTREEITEM item) {
    if (!item) return -1;
    TVITEMW it = {};
    it.mask = TVIF_PARAM;
    it.hItem = item;
    if (!TreeView_GetItem(g.files, &it)) return -1;
    return (int)it.lParam;  // >= 0 file index, < 0 folder
}

static LRESULT OnTreeNotify(NMHDR* hdr) {
    switch (hdr->code) {
    case TVN_SELCHANGEDW: {
        if (g.treeBusy) return 0;
        NMTREEVIEWW* nm = (NMTREEVIEWW*)hdr;
        int i = (int)nm->itemNew.lParam;
        if (i >= 0 && i < (int)g.fileList.size() && g.fileList[i].text) OpenFile(g.fileList[i].rel);  // preview tab
        return 0;
    }
    case NM_DBLCLK: {
        int i = TreeFileIndex(TreeView_GetSelection(g.files));
        if (i < 0 || i >= (int)g.fileList.size()) return 0;  // folders toggle by themselves
        if (g.fileList[i].text) OpenFile(g.fileList[i].rel, 0, true);  // pinned tab
        else InsertGraphics(g.fileList[i].rel);
        return 1;
    }
    case NM_RCLICK: {
        POINT pt;
        GetCursorPos(&pt);
        TVHITTESTINFO hit = {};
        hit.pt = pt;
        ScreenToClient(g.files, &hit.pt);
        HTREEITEM item = TreeView_HitTest(g.files, &hit);
        int i = TreeFileIndex(item);
        TreeContextMenu(i, pt);
        return 1;
    }
    case TVN_ITEMEXPANDEDW: {
        NMTREEVIEWW* nm = (NMTREEVIEWW*)hdr;
        int i = (int)nm->itemNew.lParam;
        if (i < 0) {
            const std::wstring& path = g.folderPaths[-1 - i];
            bool collapsed = (nm->action & TVE_COLLAPSE) != 0;
            if (collapsed) g.collapsedFolders.insert(path);
            else g.collapsedFolders.erase(path);
            // update the icon now, even while the folder is the selected item
            TVITEMW it = {};
            it.mask = TVIF_IMAGE | TVIF_SELECTEDIMAGE;
            it.hItem = nm->itemNew.hItem;
            it.iImage = it.iSelectedImage = collapsed ? ICON_FOLDER : ICON_FOLDER_OPEN;
            TreeView_SetItem(g.files, &it);
        }
        return 0;
    }
    case NM_CUSTOMDRAW: {
        NMTVCUSTOMDRAW* cd = (NMTVCUSTOMDRAW*)hdr;
        if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
            int i = (int)cd->nmcd.lItemlParam;
            if (i >= 0 && i < (int)g.fileList.size()) {
                const FileEntry& f = g.fileList[i];
                if (f.rel == g.mainRel) cd->clrText = theme::AccentDark;   // compile target
                else if (!f.text) cd->clrText = theme::Muted;              // images etc.
            }
            return CDRF_NEWFONT;
        }
        return CDRF_DODEFAULT;
    }
    }
    return 0;
}

static LRESULT OnNotify(NMHDR* hdr) {
    if (hdr->hwndFrom == g.files) return OnTreeNotify(hdr);
    if (hdr->hwndFrom != g.issues) return 0;
    if (hdr->code == NM_CUSTOMDRAW) {
        NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)hdr;
        switch (cd->nmcd.dwDrawStage) {
        case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT: return CDRF_NOTIFYSUBITEMDRAW;
        case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
            size_t i = (size_t)cd->nmcd.lItemlParam;
            COLORREF c = theme::Text;
            if (cd->iSubItem == 0 && i < g.issueList.size()) {
                IssueType t = g.issueList[i].type;
                c = t == IssueType::Error ? theme::Error : t == IssueType::Warning ? theme::Warn : theme::Info;
            } else if (cd->iSubItem == 1) {
                c = theme::Muted;
            }
            cd->clrText = c;
            return CDRF_NEWFONT;
        }
        }
        return CDRF_DODEFAULT;
    }
    if (hdr->code == NM_CLICK || hdr->code == NM_DBLCLK || hdr->code == LVN_ITEMACTIVATE) {
        int sel = ListView_GetNextItem(g.issues, -1, LVNI_SELECTED);
        if (sel < 0) return 0;
        LVITEMW item = {};
        item.mask = LVIF_PARAM;
        item.iItem = sel;
        ListView_GetItem(g.issues, &item);
        size_t i = (size_t)item.lParam;
        if (i >= g.issueList.size()) return 0;
        const Issue& it = g.issueList[i];
        std::wstring target = !it.file.empty() && g.buffers.count(it.file) ? it.file : (it.file.empty() ? g.mainRel : L"");
        if (!target.empty() && g.buffers.count(target)) OpenFile(target, it.line);
    }
    return 0;
}

// ------------------------------------------------------------------ window procedure

static LRESULT CALLBACK MainProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g.hwnd = h;
        g.dpi = (int)GetDpiForWindow(h);
        {
            // Windows 11: tint the title bar to match the toolbar.
            COLORREF caption = theme::Chrome, text = theme::Text, border = theme::Border;
            DwmSetWindowAttribute(h, 35 /*DWMWA_CAPTION_COLOR*/, &caption, sizeof(caption));
            DwmSetWindowAttribute(h, 36 /*DWMWA_TEXT_COLOR*/, &text, sizeof(text));
            DwmSetWindowAttribute(h, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof(border));
        }
        BuildMenu();
        CreateControls();
        {
            MENUINFO mi = {sizeof(mi)};
            mi.fMask = MIM_BACKGROUND;
            mi.hbrBack = g.brChrome;
            SetMenuInfo(g.menu, &mi);
            DrawMenuBar(h);
        }
        g.editor.onModifiedChanged = [](bool modified) {
            auto it = g.buffers.find(g.current);
            if (it == g.buffers.end() || it->second.dirty == modified) return;
            it->second.dirty = modified;
            g.tabs.SetDirty(g.current, modified);
            RefreshFileListBox();
            UpdateTitle();
        };
        g.editor.onChange = [] {
            g.tabs.Pin(g.tabs.Find(g.current));  // editing a preview tab keeps it open
            SetTimer(g.hwnd, TIMER_OUTLINE, 500, nullptr);
            if (g.autoCompile) SetTimer(g.hwnd, TIMER_AUTO, 1500, nullptr);
        };
        g.editor.onCaretMove = [] {
            int line, col;
            g.editor.GetCaret(line, col);
            std::wstring t = Format(L"줄 %d, 열 %d", line, col);
            SetStatusPart(1, t);
        };
        g.editor.getArgumentItems = ArgumentItems;
        g.editor.getDocumentSymbols = CollectDocSymbols;
        g.editor.getProjectDetail = ProjectDetail;
        g.pdf.onDoubleClick = SyncFromPdf;
        g.pdf.onPageChanged = [](int cur, int total) {
            std::wstring t = total ? Format(L"%d / %d쪽", cur, total) : L"";
            SetStatusPart(2, t);
            UpdateZoomLabel();
        };
        g.pdf.onStatus = [](const std::wstring& m, bool) { SetStatus(m); };
        g.tabs.onActivate = [](std::wstring rel) { OpenFile(rel); };
        g.tabs.onClose = [](std::wstring rel) { CloseTab(rel); };
        g.tabs.onContextMenu = TabContextMenu;
        DragAcceptFiles(h, TRUE);
        return 0;
    }
    case WM_SIZE:
        Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp;
        mm->ptMinTrackSize = {S(860), S(520)};
        return 0;
    }
    case WM_DPICHANGED: {
        g.dpi = HIWORD(wp);
        RECT* r = (RECT*)lp;
        ApplyFonts();
        g.editor.OnDpiChanged();
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        Layout();
        return 0;
    }
    case WM_COMMAND:
        OnCommand(LOWORD(wp), HIWORD(wp), (HWND)lp);
        return 0;
    case WM_NOTIFY:
        return OnNotify((NMHDR*)lp);
    case WM_TIMER:
        if (wp == TIMER_AUTO) {
            KillTimer(h, TIMER_AUTO);
            Compile();
        } else if (wp == TIMER_OUTLINE) {
            KillTimer(h, TIMER_OUTLINE);
            RefreshOutline();
            // Typing \documentclass (or a % !TEX root line) retargets compilation right away.
            SetCompileTarget(ResolveTarget(g.current));
        } else if (wp == TIMER_FONTS) {
            KillTimer(h, TIMER_FONTS);
            if (g.fontsLoading) g.fontsRescan = true;
            else StartFontScan();
        } else if (wp == TIMER_DISK) {
            KillTimer(h, TIMER_DISK);
            CheckDiskChanges();
        }
        return 0;
    case WM_APP_DISK:
        // changes come in bursts (a copy writes a file in pieces): look once things settle
        SetTimer(h, TIMER_DISK, 300, nullptr);
        return 0;
    case WM_ACTIVATEAPP:
        if (wp) SetTimer(h, TIMER_DISK, 100, nullptr);  // back from Explorer etc.: in case the watcher missed it
        break;
    case WM_FONTCHANGE:
        // A font was installed or removed: refresh the completion list shortly after (installs come in bursts).
        SetTimer(h, TIMER_FONTS, 1500, nullptr);
        return 0;
    case WM_APP_FONTS: {
        auto* list = (std::vector<std::wstring>*)lp;
        g.fonts.swap(*list);
        delete list;
        g.fontsLoading = false;
        if (g.fontsRescan) {
            g.fontsRescan = false;
            StartFontScan();
        }
        return 0;
    }
    case WM_APP_COMPILED:
        OnCompiled((CompileJob*)lp);
        return 0;
    case WM_SETCURSOR: {
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(h, &pt);
        if ((HWND)wp == h && PtInRect(&g.splitter, pt)) {
            SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
            return TRUE;
        }
        break;
    }
    case WM_LBUTTONDOWN: {
        POINT pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
        if (PtInRect(&g.splitter, pt)) {
            g.dragging = true;
            SetCapture(h);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (g.dragging) {
            RECT rc;
            GetClientRect(h, &rc);
            int x = (short)LOWORD(lp);
            int w = rc.right - x - S(3);
            int newW = std::max(240, MulDiv(w, 96, g.dpi));
            if (newW == g.pdfW96) return 0;
            g.pdfW96 = newW;
            Layout();
            // Paint what the move invalidated right away instead of after the mouse stops: Windows defers
            // WM_PAINT behind input, which left stale pixels behind while dragging. Only the resized
            // panes and the uncovered background need it; moved buttons already have their pixels.
            for (HWND w : {h, g.tabs.Hwnd(), g.editor.Hwnd(), g.editor.Sci(), g.issues, g.pdf.Hwnd(), g.status})
                UpdateWindow(w);
        }
        return 0;
    case WM_LBUTTONUP:
        if (g.dragging) {
            g.dragging = false;
            ReleaseCapture();
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        auto fill = [dc](RECT r, COLORREF c) {
            HBRUSH b = CreateSolidBrush(c);
            FillRect(dc, &r, b);
            DeleteObject(b);
        };
        FillRect(dc, &ps.rcPaint, g.brChrome);
        // toolbar: bottom hairline and group separators
        fill({0, g.toolbarH - 1, rc.right, g.toolbarH}, theme::Border);
        for (int x : g.toolbarSeps) fill({x, S(14), x + 1, g.toolbarH - S(14)}, theme::Border);
        // sidebar with a right hairline
        RECT side = g.sideRect;
        FillRect(dc, &side, g.brSidebar);
        fill({side.right - 1, side.top, side.right, side.bottom}, theme::Border);
        // PDF toolbar strip (continues the tab strip)
        FillRect(dc, &g.pdfBarRect, g.brStrip);
        fill({g.pdfBarRect.left, g.pdfBarRect.bottom - 1, g.pdfBarRect.right, g.pdfBarRect.bottom}, theme::Border);
        // splitter: a thin line, accent while dragging
        RECT sp = g.splitter;
        FillRect(dc, &sp, g.brChrome);
        int cx = (sp.left + sp.right) / 2;
        fill({cx, sp.top, cx + 1, sp.bottom}, g.dragging ? theme::Accent : theme::Border);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC dc = (HDC)wp;
        HWND ctl = (HWND)lp;
        SetBkMode(dc, TRANSPARENT);
        bool header = ctl == g.lblFiles || ctl == g.lblOutline;
        SetTextColor(dc, header || ctl == g.lblEngine || ctl == g.lblMain || ctl == g.lblZoom ? theme::Muted : theme::Text);
        COLORREF bg = BackgroundOf(ctl);
        SetBkColor(dc, bg);
        return (LRESULT)(bg == theme::Sidebar ? g.brSidebar : bg == theme::Strip ? g.brStrip : g.brChrome);
    }
    case WM_CTLCOLORLISTBOX:
        if ((HWND)lp == g.outline) {
            SetBkColor((HDC)wp, theme::Sidebar);
            return (LRESULT)g.brSidebar;
        }
        break;
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* m = (MEASUREITEMSTRUCT*)lp;
        if (m->CtlID == IDC_OUTLINE) {
            m->itemHeight = S(26);
            return TRUE;
        }
        break;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)lp;
        if (d->CtlType == ODT_BUTTON) DrawButton(d);
        else if (d->CtlID == IDC_OUTLINE) DrawOutlineItem(d);
        else if (d->CtlID == IDC_LBL_MAIN) DrawTargetLabel(d);
        return TRUE;
    }
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        std::vector<std::wstring> paths;
        for (UINT i = 0; i < n; i++) {
            wchar_t buf[MAX_PATH * 2];
            if (DragQueryFileW(drop, i, buf, MAX_PATH * 2)) paths.push_back(buf);
        }
        // dropped on a folder or file in the file tree: copy into that folder
        // (screen position of the drop, checked to be over the tree itself and not a window covering it)
        DWORD mp = GetMessagePos();
        POINT pt = {(short)LOWORD(mp), (short)HIWORD(mp)};
        bool onTree = false;
        std::wstring folder;
        if (g.files && WindowFromPoint(pt) == g.files) {
            ScreenToClient(g.files, &pt);
            TVHITTESTINFO hti = {};
            hti.pt = pt;
            HTREEITEM item = TreeView_HitTest(g.files, &hti);
            if (item && (hti.flags & (TVHT_ONITEM | TVHT_ONITEMINDENT | TVHT_ONITEMRIGHT))) {
                TVITEMW tvi = {};
                tvi.mask = TVIF_PARAM;
                tvi.hItem = item;
                if (TreeView_GetItem(g.files, &tvi)) {
                    LPARAM p = tvi.lParam;
                    if (p >= 0 && (size_t)p < g.fileList.size()) {
                        folder = DirName(g.fileList[p].rel);
                        onTree = true;
                    } else if (p < 0 && (size_t)(-1 - p) < g.folderPaths.size()) {
                        folder = g.folderPaths[-1 - p];
                        onTree = true;
                    }
                }
            }
        }
        DragFinish(drop);
        if (paths.size() == 1 && DirExists(paths[0])) {
            if (ConfirmDiscard()) OpenWorkspace(paths[0], L"main.tex");
        } else {
            ImportFiles(paths, onTree ? &folder : nullptr);
        }
        return 0;
    }
    case WM_CLOSE:
        if (!ConfirmDiscard()) return 0;
        DestroyWindow(h);
        return 0;
    case WM_DESTROY: {
        WINDOWPLACEMENT wpl = {sizeof(wpl)};
        GetWindowPlacement(h, &wpl);
        RECT r = wpl.rcNormalPosition;
        IniSet(L"x", std::to_wstring(r.left));
        IniSet(L"y", std::to_wstring(r.top));
        IniSet(L"w", std::to_wstring(r.right - r.left));
        IniSet(L"h", std::to_wstring(r.bottom - r.top));
        IniSet(L"maximized", wpl.showCmd == SW_SHOWMAXIMIZED ? L"1" : L"0");
        IniSet(L"engine", std::to_wstring(g.engine));
        IniSet(L"auto", g.autoCompile ? L"1" : L"0");
        IniSet(L"pdfWidth", std::to_wstring(g.pdfW96));
        IniSet(L"issues", g.showIssues ? L"1" : L"0");
        IniSet(L"annotations", g.editor.AnnotationsVisible() ? L"1" : L"0");
        IniSet(L"main", g.mainRel);
        SaveTabState();
        IniSet(L"workspace", g.workspace);
        g.pdf.Clear();  // release GDI+ bitmaps and temp files before GDI+ shuts down
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// ------------------------------------------------------------------ startup

static void LocateTools() {
    g.latexmk = FindOnPath(L"latexmk.exe");
    g.synctex = FindOnPath(L"synctex.exe");
    std::vector<std::wstring> candidates;
    if (!g.latexmk.empty()) {
        std::wstring root = DirName(DirName(DirName(g.latexmk)));  // ...\texlive\2026
        candidates.push_back(JoinPath(root, L"tlpkg\\tlgs\\bin\\gswin64c.exe"));
        candidates.push_back(JoinPath(root, L"tlpkg\\tlgs\\bin\\gswin32c.exe"));
    }
    for (auto& c : candidates) {
        if (!FileExists(c)) continue;
        g.gs = c;
        // TeX Live's private Ghostscript ships its init files outside the DLL; point it there
        // (this is what TeX Live's own rungs wrapper does). Inherited by the gs child process.
        std::wstring tlgs = DirName(DirName(c));
        std::wstring lib = JoinPath(tlgs, L"Resource\\Init") + L";" + JoinPath(tlgs, L"lib") + L";" +
                           JoinPath(tlgs, L"kanji") + L";" + JoinPath(tlgs, L"Resource\\Font");
        SetEnvironmentVariableW(L"GS_LIB", lib.c_str());
        break;
    }
    if (g.gs.empty()) g.gs = FindOnPath(L"gswin64c.exe");
    if (g.gs.empty()) g.gs = FindOnPath(L"gswin32c.exe");
    if (g.gs.empty()) g.gs = FindOnPath(L"mgs.exe");  // MiKTeX
    g.pdf.SetGhostscript(g.gs);

    // Let XeTeX and fc-list see per-user installed fonts too (before anything is launched).
    std::wstring texRoot = g.latexmk.empty() ? std::wstring() : DirName(DirName(DirName(g.latexmk)));
    if (!texRoot.empty()) SetupFontConfig(texRoot);

    // Load the installed package/class lists and the font list for completion in the background.
    TexDbJob* job = new TexDbJob();
    if (!texRoot.empty()) {
        std::wstring lsR = JoinPath(texRoot, L"texmf-dist\\ls-R");
        if (FileExists(lsR)) job->lsR = lsR;
    }
    HANDLE th = CreateThread(nullptr, 0, LoadTexDbThread, job, 0, nullptr);
    if (th) CloseHandle(th);
    else delete job;
    g.fcList = FindOnPath(L"fc-list.exe");
    StartFontScan();
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    g.inst = inst;
    OleInitialize(nullptr);
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gsi, nullptr);

    // Unwrapped TeX log lines make error parsing reliable (inherited by latexmk).
    SetEnvironmentVariableW(L"max_print_line", L"10000");
    SetEnvironmentVariableW(L"error_line", L"254");
    SetEnvironmentVariableW(L"half_error_line", L"238");

    wchar_t appdata[MAX_PATH];
    SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appdata);
    std::wstring settingsDir = JoinPath(appdata, L"TeXJopan");
    EnsureDir(settingsDir);
    g.settingsPath = JoinPath(settingsDir, L"settings.ini");
    g.engine = std::max(0, std::min(2, IniGetInt(L"engine", 0)));
    g.autoCompile = IniGetInt(L"auto", 0) != 0;
    g.pdfW96 = IniGetInt(L"pdfWidth", 560);
    g.showIssues = IniGetInt(L"issues", 1) != 0;

    PdfView::Register(inst);
    TabBar::Register(inst);
    Editor::Register(inst);

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = MainProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    // Pick the exact sizes from app.ico for the taskbar (large) and the title bar (small).
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                 GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hbrBackground = CreateSolidBrush(theme::Chrome);
    wc.lpszClassName = kMainClass;
    RegisterClassExW(&wc);

    // First run: 90% of the primary work area (physical pixels, since we are per-monitor DPI aware).
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int sysDpi = (int)GetDpiForSystem();
    int defW = std::min((int)(work.right - work.left) * 9 / 10, MulDiv(1500, sysDpi, 96));
    int defH = std::min((int)(work.bottom - work.top) * 9 / 10, MulDiv(920, sysDpi, 96));
    int x = IniGetInt(L"x", work.left + (work.right - work.left - defW) / 2);
    int y = IniGetInt(L"y", work.top + (work.bottom - work.top - defH) / 2);
    int w = IniGetInt(L"w", defW), hgt = IniGetInt(L"h", defH);
    HWND hwnd = CreateWindowExW(0, kMainClass, kAppName, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, w, hgt, nullptr,
                                nullptr, inst, nullptr);
    if (!hwnd) return 1;

    LocateTools();
    UpdateMenuChecks();

    // Workspace: command line (folder or .tex file) > last used > ./workspace next to the exe.
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring ws, preferMain;
    if (argc > 1) {
        std::wstring a = FullPath(argv[1]);
        if (DirExists(a)) ws = a;
        else if (FileExists(a) && ExtOf(a) == L"tex") {
            ws = DirName(a);
            preferMain = BaseName(a);
        }
    }
    LocalFree(argv);
    if (ws.empty()) {
        std::wstring last = IniGet(L"workspace", L"");
        if (!last.empty() && DirExists(last)) ws = last;
    }
    if (ws.empty()) {
        for (auto cand : {JoinPath(ExeDir(), L"workspace"), JoinPath(DirName(ExeDir()), L"workspace")})
            if (DirExists(cand)) { ws = cand; break; }
    }
    if (ws.empty()) {
        wchar_t docs[MAX_PATH];
        SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs);
        ws = JoinPath(docs, L"TeXJopan");
        EnsureDir(ws);
    }

    g.editor.SetAnnotationsVisible(IniGetInt(L"annotations", 1) != 0);
    UpdateMenuChecks();
    ShowWindow(hwnd, IniGetInt(L"maximized", 0) ? SW_SHOWMAXIMIZED : show);
    UpdateWindow(hwnd);
    OpenWorkspace(ws, preferMain);
    if (g.latexmk.empty())
        SetStatus(L"latexmk를 찾지 못했습니다 — TeX Live 또는 MiKTeX를 설치하세요");
    else if (g.gs.empty())
        SetStatus(L"Ghostscript를 찾지 못해 PDF 미리보기를 쓸 수 없습니다 (컴파일은 가능)");

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) {
        bool inFind = g.findDlg && (m.hwnd == g.findDlg || IsChild(g.findDlg, m.hwnd));
        if (inFind) {
            // F3 / Shift+F3 keep working while the find dialog has focus.
            if (m.message == WM_KEYDOWN && m.wParam == VK_F3 && TranslateAcceleratorW(hwnd, g.accel, &m)) continue;
            if (IsDialogMessageW(g.findDlg, &m)) continue;
        }
        if (TranslateAcceleratorW(hwnd, g.accel, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    Gdiplus::GdiplusShutdown(gdiToken);
    OleUninitialize();
    return (int)m.wParam;
}
