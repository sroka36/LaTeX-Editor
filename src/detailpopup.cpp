#include "detailpopup.h"
#include "theme.h"
#include <algorithm>

static const wchar_t* kClass = L"TeXJopanDetail";

static bool FontInstalled(const wchar_t* face) {
    HDC dc = GetDC(nullptr);
    LOGFONTW lf = {};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    bool found = false;
    EnumFontFamiliesExW(dc, &lf, [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM p) -> int {
        *(bool*)p = true;
        return 0;
    }, (LPARAM)&found, 0);
    ReleaseDC(nullptr, dc);
    return found;
}

bool DetailPopup::Register(HINSTANCE inst) {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    return RegisterClassExW(&wc) != 0;
}

static HFONT MakeFont(const wchar_t* face, int pt, int dpi, int weight = FW_NORMAL) {
    return CreateFontW(-MulDiv(pt, dpi, 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

void DetailPopup::FreeFonts() {
    for (HFONT* f : {&m_title, &m_body, &m_mono, &m_small, &m_glyph, &m_sample})
        if (*f) {
            DeleteObject(*f);
            *f = nullptr;
        }
    m_sampleFamily.clear();
}

void DetailPopup::MakeFonts(int dpi) {
    if (dpi == m_dpi && m_title) return;
    FreeFonts();
    m_dpi = dpi;
    static const wchar_t* mono = FontInstalled(L"D2Coding") ? L"D2Coding" : L"Consolas";
    m_title = MakeFont(mono, 10, dpi, FW_BOLD);
    m_mono = MakeFont(mono, 9, dpi);
    // Segoe UI (Hangul falls back to Malgun Gothic): Malgun Gothic itself draws '\' as '₩'
    m_body = MakeFont(L"Segoe UI", 9, dpi);
    m_small = MakeFont(L"Segoe UI", 8, dpi);
    m_glyph = MakeFont(L"Cambria Math", 20, dpi);
}

void DetailPopup::Show(HWND owner, const Detail& d, const RECT& anchor, bool beside, const std::wstring& footer) {
    HWND root = GetAncestor(owner, GA_ROOT);
    if (!m_hwnd) {
        m_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, L"", WS_POPUP, 0, 0, 10, 10, root,
                                 nullptr, (HINSTANCE)GetWindowLongPtrW(root, GWLP_HINSTANCE), this);
        if (!m_hwnd) return;
    }
    m_d = d;
    m_footer = footer;
    int dpi = (int)GetDpiForWindow(owner);
    MakeFonts(dpi);
    if (m_sampleFamily != d.fontFamily) {
        if (m_sample) DeleteObject(m_sample);
        m_sample = d.fontFamily.empty() ? nullptr : MakeFont(d.fontFamily.c_str(), 14, dpi);
        m_sampleFamily = d.fontFamily;
    }
    m_width = MulDiv(380, dpi, 96);

    HDC dc = GetDC(m_hwnd);
    int h = Layout(dc, false);
    ReleaseDC(m_hwnd, dc);

    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &mi);
    RECT work = mi.rcWork;
    int gap = MulDiv(4, dpi, 96);
    int x, y;
    if (beside) {
        x = anchor.right + gap;
        if (x + m_width > work.right) x = anchor.left - gap - m_width;
        y = anchor.top;
    } else {
        x = anchor.left;
        y = anchor.bottom + gap;
        if (y + h > work.bottom) y = anchor.top - gap - h;
    }
    x = std::max<int>(work.left, std::min<int>(x, work.right - m_width));
    y = std::max<int>(work.top, std::min<int>(y, work.bottom - h));
    SetWindowPos(m_hwnd, HWND_TOP, x, y, m_width, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void DetailPopup::Hide() {
    if (m_hwnd && IsWindowVisible(m_hwnd)) ShowWindow(m_hwnd, SW_HIDE);
}

// Measures (paint=false) or draws the content; returns the window height.
int DetailPopup::Layout(HDC dc, bool paint) {
    auto S = [this](int v) { return MulDiv(v, m_dpi ? m_dpi : 96, 96); };
    const int pad = S(12);
    const int W = m_width - 2 * pad;
    const UINT fmt = DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS | DT_EDITCONTROL;
    SetBkMode(dc, TRANSPARENT);
    auto text = [&](const std::wstring& s, HFONT f, COLORREF c, int x, int y, int w) {
        SelectObject(dc, f);
        RECT r = {x, y, x + w, y};
        DrawTextW(dc, s.c_str(), (int)s.size(), &r, fmt | DT_CALCRECT);
        int hgt = r.bottom - r.top;
        if (paint) {
            r.right = x + w;
            SetTextColor(dc, c);
            DrawTextW(dc, s.c_str(), (int)s.size(), &r, fmt);
        }
        return hgt;
    };
    auto fill = [&](int x, int y, int w, int h, COLORREF bg, COLORREF border) {
        if (!paint) return;
        HBRUSH b = CreateSolidBrush(border);
        RECT r = {x, y, x + w, y + h};
        FillRect(dc, &r, b);
        DeleteObject(b);
        b = CreateSolidBrush(bg);
        InflateRect(&r, -1, -1);
        FillRect(dc, &r, b);
        DeleteObject(b);
    };

    int y = pad;
    if (!m_d.glyph.empty()) {
        int box = S(44);
        fill(pad, y, box, box, theme::AccentHover, theme::Border);
        if (paint) {
            SelectObject(dc, m_glyph);
            SetTextColor(dc, theme::Text);
            RECT r = {pad, y, pad + box, y + box};
            DrawTextW(dc, m_d.glyph.c_str(), (int)m_d.glyph.size(), &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        int tx = pad + box + S(10);
        // measure first, then draw vertically centred next to the glyph
        bool was = paint;
        paint = false;
        int th = text(m_d.title, m_title, theme::AccentDark, tx, y, pad + W - tx);
        paint = was;
        text(m_d.title, m_title, theme::AccentDark, tx, y + std::max(0, (box - th) / 2), pad + W - tx);
        y += std::max(box, th) + S(8);
    } else if (!m_d.title.empty()) {
        y += text(m_d.title, m_title, theme::AccentDark, pad, y, W) + S(6);
    }
    if (!m_d.body.empty()) y += text(m_d.body, m_body, theme::Text, pad, y, W) + S(8);
    if (m_sample) {
        std::wstring sample = L"가나다라마바사 한글 ABC abc 0123";
        y += text(sample, m_sample, theme::Text, pad, y, W) + S(8);
    }
    if (m_d.swatch != CLR_INVALID) {
        int h = S(22);
        fill(pad, y, W, h, m_d.swatch, theme::BorderStrong);
        y += h + S(8);
    }
    if (!m_d.example.empty()) {
        int ip = S(8);
        bool was = paint;
        paint = false;
        int eh = text(m_d.example, m_mono, theme::Text, pad + ip, 0, W - 2 * ip);
        paint = was;
        fill(pad, y, W, eh + 2 * S(6), theme::Chrome, theme::Border);
        text(m_d.example, m_mono, theme::SynVerbatim, pad + ip, y + S(6), W - 2 * ip);
        y += eh + 2 * S(6) + S(8);
    }
    if (!m_d.note.empty()) y += text(m_d.note, m_small, theme::Muted, pad, y, W) + S(6);
    if (!m_footer.empty()) {
        y += S(2);
        if (paint) {
            RECT line = {pad, y, pad + W, y + 1};
            HBRUSH b = CreateSolidBrush(theme::Border);
            FillRect(dc, &line, b);
            DeleteObject(b);
        }
        y += S(6);
        y += text(m_footer, m_small, theme::Faint, pad, y, W) + S(6);
    }
    return y - S(6) + pad;
}

LRESULT CALLBACK DetailPopup::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    DetailPopup* self;
    if (msg == WM_NCCREATE) {
        self = (DetailPopup*)((CREATESTRUCTW*)lp)->lpCreateParams;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    } else {
        self = (DetailPopup*)GetWindowLongPtrW(h, GWLP_USERDATA);
    }
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_NCHITTEST:
        return HTTRANSPARENT;  // never steals clicks or the mouse from the editor
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ oldBmp = SelectObject(mem, bmp);
        HGDIOBJ oldFont = GetCurrentObject(mem, OBJ_FONT);
        HBRUSH border = CreateSolidBrush(theme::BorderStrong), bg = CreateSolidBrush(theme::Surface);
        FillRect(mem, &rc, border);
        RECT in = rc;
        InflateRect(&in, -1, -1);
        FillRect(mem, &in, bg);
        DeleteObject(border);
        DeleteObject(bg);
        if (self) self->Layout(mem, true);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldFont);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_NCDESTROY:
        if (self) {
            self->FreeFonts();
            self->m_hwnd = nullptr;
        }
        break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
