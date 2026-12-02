#include "tabbar.h"
#include "theme.h"
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>

static const wchar_t* kClass = L"TeXJopanTabBar";

static const COLORREF C_STRIP = theme::Strip;
static const COLORREF C_HOVER = theme::AccentHover;
static const COLORREF C_ACTIVE = theme::EditorBg;   // same as the editor background
static const COLORREF C_ACCENT = theme::Accent;
static const COLORREF C_BORDER = theme::Border;
static const COLORREF C_TEXT = theme::Text;
static const COLORREF C_MUTED = theme::Muted;
static const COLORREF C_CLOSE_BG = theme::AccentSoft;

static COLORREF IconColor(const std::wstring& rel) {
    std::wstring e = ExtOf(rel);
    if (e == L"tex" || e == L"ltx") return theme::IconTex;
    if (e == L"bib" || e == L"bst") return theme::IconBib;
    if (e == L"sty" || e == L"cls" || e == L"dtx") return theme::IconSty;
    if (e == L"md" || e == L"txt") return theme::IconImage;
    return theme::IconOther;
}

bool TabBar::Register(HINSTANCE inst) {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    return RegisterClassExW(&wc) != 0;
}

HWND TabBar::Create(HWND parent, int id) {
    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE);
    m_hwnd = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, inst,
                             this);
    m_tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0,
                            0, m_hwnd, nullptr, inst, nullptr);
    TOOLINFOW ti = {};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = m_hwnd;
    ti.uId = (UINT_PTR)m_hwnd;
    ti.lpszText = LPSTR_TEXTCALLBACKW;
    SendMessageW(m_tip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    return m_hwnd;
}

void TabBar::SetFont(HFONT font) {
    m_dpi = (int)GetDpiForWindow(m_hwnd);
    if (!m_dpi) m_dpi = 96;
    m_font = font;
    LOGFONTW lf;
    GetObjectW(font, sizeof(lf), &lf);
    if (m_fontItalic) DeleteObject(m_fontItalic);
    lf.lfItalic = TRUE;
    m_fontItalic = CreateFontIndirectW(&lf);
    lf.lfItalic = FALSE;
    lf.lfHeight = lf.lfHeight * 85 / 100;
    if (m_smallFont) DeleteObject(m_smallFont);
    m_smallFont = CreateFontIndirectW(&lf);
    if (m_iconFont) DeleteObject(m_iconFont);
    int ih = -MulDiv(11, m_dpi, 72);
    m_iconFont = CreateFontW(ih, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                             L"Segoe Fluent Icons");
    // Windows 10 fallback
    HDC dc = GetDC(m_hwnd);
    HGDIOBJ old = SelectObject(dc, m_iconFont);
    wchar_t face[LF_FACESIZE] = L"";
    GetTextFaceW(dc, LF_FACESIZE, face);
    SelectObject(dc, old);
    ReleaseDC(m_hwnd, dc);
    if (wcscmp(face, L"Segoe Fluent Icons") != 0) {
        DeleteObject(m_iconFont);
        m_iconFont = CreateFontW(ih, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                                 L"Segoe MDL2 Assets");
    }
    SendMessageW(m_tip, WM_SETFONT, (WPARAM)font, FALSE);
    Layout();
}

void TabBar::SetImageList(HIMAGELIST images, std::function<int(const std::wstring&)> iconFor) {
    m_images = images;
    m_iconFor = std::move(iconFor);
    Invalidate();
}

int TabBar::PreferredHeight() const {
    TEXTMETRICW tm = {};
    HDC dc = GetDC(m_hwnd);
    HGDIOBJ old = SelectObject(dc, m_font ? m_font : GetStockObject(DEFAULT_GUI_FONT));
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(m_hwnd, dc);
    return tm.tmHeight + MulDiv(18, m_dpi, 96);
}

// ------------------------------------------------------------------ model

int TabBar::Find(const std::wstring& rel) const {
    for (size_t i = 0; i < m_tabs.size(); i++)
        if (m_tabs[i].rel == rel) return (int)i;
    return -1;
}

int TabBar::PreviewIndex() const {
    for (size_t i = 0; i < m_tabs.size(); i++)
        if (m_tabs[i].preview) return (int)i;
    return -1;
}

int TabBar::Add(const std::wstring& rel, bool preview) {
    int at = m_active >= 0 ? m_active + 1 : (int)m_tabs.size();
    m_tabs.insert(m_tabs.begin() + at, Tab{rel, false, preview});
    if (m_active >= at) m_active++;
    Layout();
    return at;
}

void TabBar::Replace(int i, const std::wstring& rel, bool preview) {
    if (i < 0 || i >= Count()) return;
    m_tabs[i] = Tab{rel, false, preview};
    Layout();
}

void TabBar::Remove(int i) {
    if (i < 0 || i >= Count()) return;
    m_tabs.erase(m_tabs.begin() + i);
    if (m_active == i) m_active = m_tabs.empty() ? -1 : std::min(i, Count() - 1);
    else if (m_active > i) m_active--;
    m_hover = -1;
    Layout();
    if (m_active >= 0) EnsureVisible(m_active);
}

void TabBar::Clear() {
    m_tabs.clear();
    m_active = -1;
    m_hover = -1;
    m_scroll = 0;
    Layout();
}

void TabBar::SetActive(int i) {
    m_active = i;
    if (i >= 0) EnsureVisible(i);
    Invalidate();
}

void TabBar::SetDirty(const std::wstring& rel, bool dirty) {
    int i = Find(rel);
    if (i < 0 || m_tabs[i].dirty == dirty) return;
    m_tabs[i].dirty = dirty;
    Invalidate();
}

void TabBar::Pin(int i) {
    if (i < 0 || i >= Count() || !m_tabs[i].preview) return;
    m_tabs[i].preview = false;
    Layout();
}

void TabBar::Invalidate() { InvalidateRect(m_hwnd, nullptr, FALSE); }

// ------------------------------------------------------------------ layout

std::wstring TabBar::Label(int i) const { return BaseName(m_tabs[i].rel); }

void TabBar::Layout() {
    if (!m_hwnd || !m_font) return;
    HDC dc = GetDC(m_hwnd);
    auto S = [this](int v) { return MulDiv(v, m_dpi, 96); };
    m_rects.clear();
    int x = 0;
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    for (int i = 0; i < Count(); i++) {
        std::wstring label = Label(i);
        SelectObject(dc, m_tabs[i].preview ? m_fontItalic : m_font);
        SIZE sz;
        GetTextExtentPoint32W(dc, label.c_str(), (int)label.size(), &sz);
        int w = S(10) + S(16) + S(6) + sz.cx;
        // Show the folder when two open tabs share a file name.
        std::wstring dir = DirName(m_tabs[i].rel);
        bool dup = false;
        for (int j = 0; j < Count(); j++)
            if (j != i && Label(j) == label) dup = true;
        if (dup && !dir.empty()) {
            SelectObject(dc, m_smallFont);
            SIZE ds;
            GetTextExtentPoint32W(dc, dir.c_str(), (int)dir.size(), &ds);
            w += S(6) + ds.cx;
        }
        w += S(8) + S(20) + S(6);
        w = std::max(S(90), std::min(S(280), w));
        m_rects.push_back({x, 0, x + w, rc.bottom});
        x += w;
    }
    ReleaseDC(m_hwnd, dc);
    m_contentW = x;
    ClampScroll();
    Invalidate();
}

void TabBar::ClampScroll() {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    m_scroll = std::max(0, std::min(m_scroll, m_contentW - (int)rc.right));
}

void TabBar::EnsureVisible(int i) {
    if (i < 0 || i >= (int)m_rects.size()) return;
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    if (m_rects[i].left < m_scroll) m_scroll = m_rects[i].left;
    else if (m_rects[i].right > m_scroll + rc.right) m_scroll = m_rects[i].right - rc.right;
    ClampScroll();
    Invalidate();
}

RECT TabBar::CloseRect(int i) const {
    auto S = [this](int v) { return MulDiv(v, m_dpi, 96); };
    RECT r = m_rects[i];
    int size = S(20);
    int cx = r.right - S(6) - size;
    int cy = (r.top + r.bottom - size) / 2 + S(1);
    return {cx - m_scroll, cy, cx + size - m_scroll, cy + size};
}

int TabBar::HitTab(int x, int y) const {
    (void)y;
    int cx = x + m_scroll;
    for (size_t i = 0; i < m_rects.size(); i++)
        if (cx >= m_rects[i].left && cx < m_rects[i].right) return (int)i;
    return -1;
}

bool TabBar::HitClose(int i, int x, int y) const {
    if (i < 0 || i >= Count()) return false;
    RECT r = CloseRect(i);
    POINT pt = {x, y};
    return PtInRect(&r, pt) != 0;
}

void TabBar::UpdateTooltip() {
    std::wstring text = m_hover >= 0 && m_hover < Count() ? m_tabs[m_hover].rel : L"";
    if (m_hover >= 0 && m_hover < Count() && m_tabs[m_hover].preview) text += L"  (미리보기 — 두 번 클릭하면 고정)";
    if (text != m_tipText) {
        m_tipText = text;
        SendMessageW(m_tip, TTM_POP, 0, 0);
        SendMessageW(m_tip, TTM_ACTIVATE, !text.empty(), 0);
    }
}

// ------------------------------------------------------------------ painting

void TabBar::Paint(HDC hdc) {
    auto S = [this](int v) { return MulDiv(v, m_dpi, 96); };
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, std::max(1L, rc.right), std::max(1L, rc.bottom));
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    auto fill = [mem](RECT r, COLORREF c) {
        HBRUSH b = CreateSolidBrush(c);
        FillRect(mem, &r, b);
        DeleteObject(b);
    };
    fill(rc, C_STRIP);
    fill({0, rc.bottom - 1, rc.right, rc.bottom}, C_BORDER);
    SetBkMode(mem, TRANSPARENT);

    for (int i = 0; i < Count(); i++) {
        RECT r = m_rects[i];
        OffsetRect(&r, -m_scroll, 0);
        if (r.right < 0 || r.left > rc.right) continue;
        const Tab& t = m_tabs[i];
        bool active = i == m_active, hover = i == m_hover;
        fill(r, active ? C_ACTIVE : hover ? C_HOVER : C_STRIP);
        if (active) fill({r.left, r.top, r.right, r.top + S(2)}, C_ACCENT);
        else fill({r.left, r.bottom - 1, r.right, r.bottom}, C_BORDER);
        fill({r.right - 1, r.top + (active ? 0 : S(6)), r.right, r.bottom - (active ? 0 : S(6))}, C_BORDER);

        int x = r.left + S(10);
        // file-type icon (shared with the file tree)
        if (m_images && m_iconFor) {
            int iw = S(16), ih = S(16);
            ImageList_GetIconSize(m_images, &iw, &ih);
            ImageList_Draw(m_images, m_iconFor(t.rel), mem, x, (r.top + r.bottom - ih) / 2 + S(1), ILD_NORMAL);
        } else {
            SelectObject(mem, m_iconFont);
            SetTextColor(mem, IconColor(t.rel));
            RECT ir = {x, r.top, x + S(16), r.bottom};
            DrawTextW(mem, L"", 1, &ir, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        x += S(16) + S(6);

        RECT close = CloseRect(i);
        int textRight = close.left - S(6);
        std::wstring label = Label(i);
        SelectObject(mem, t.preview ? m_fontItalic : m_font);
        SetTextColor(mem, active ? C_TEXT : C_MUTED);
        RECT tr = {x, r.top, textRight, r.bottom};
        RECT calc = tr;
        DrawTextW(mem, label.c_str(), -1, &calc, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
        DrawTextW(mem, label.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        std::wstring dir = DirName(t.rel);
        bool dup = false;
        for (int j = 0; j < Count(); j++)
            if (j != i && Label(j) == label) dup = true;
        if (dup && !dir.empty() && calc.right + S(6) < textRight) {
            SelectObject(mem, m_smallFont);
            SetTextColor(mem, RGB(0x9C, 0x97, 0x8D));
            RECT dr = {calc.right + S(6), r.top, textRight, r.bottom};
            DrawTextW(mem, dir.c_str(), -1, &dr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        }

        // close button / dirty dot
        bool showClose = hover || active;
        if (t.dirty && !hover) {
            int cx = (close.left + close.right) / 2, cy = (close.top + close.bottom) / 2, rad = S(4);
            HBRUSH b = CreateSolidBrush(active ? C_TEXT : C_MUTED);
            HGDIOBJ ob = SelectObject(mem, b);
            HGDIOBJ op = SelectObject(mem, GetStockObject(NULL_PEN));
            Ellipse(mem, cx - rad, cy - rad, cx + rad + 1, cy + rad + 1);
            SelectObject(mem, op);
            SelectObject(mem, ob);
            DeleteObject(b);
        } else if (showClose) {
            if (hover && m_hoverClose) {
                HBRUSH b = CreateSolidBrush(C_CLOSE_BG);
                HGDIOBJ ob = SelectObject(mem, b);
                HGDIOBJ op = SelectObject(mem, GetStockObject(NULL_PEN));
                RoundRect(mem, close.left, close.top, close.right, close.bottom, S(5), S(5));
                SelectObject(mem, op);
                SelectObject(mem, ob);
                DeleteObject(b);
            }
            HPEN pen = CreatePen(PS_SOLID, std::max(1, S(1)), active ? C_TEXT : C_MUTED);
            HGDIOBJ op = SelectObject(mem, pen);
            int cx = (close.left + close.right) / 2, cy = (close.top + close.bottom) / 2, k = S(4);
            MoveToEx(mem, cx - k, cy - k, nullptr);
            LineTo(mem, cx + k + 1, cy + k + 1);
            MoveToEx(mem, cx + k, cy - k, nullptr);
            LineTo(mem, cx - k - 1, cy + k + 1);
            SelectObject(mem, op);
            DeleteObject(pen);
        }
    }
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// ------------------------------------------------------------------ messages

LRESULT CALLBACK TabBar::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    TabBar* self = (TabBar*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        self = (TabBar*)((CREATESTRUCTW*)lp)->lpCreateParams;
        self->m_hwnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    }
    if (self) return self->Handle(msg, wp, lp);
    return DefWindowProcW(h, msg, wp, lp);
}

LRESULT TabBar::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(m_hwnd, &ps);
        Paint(hdc);
        EndPaint(m_hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        ClampScroll();
        Invalidate();
        return 0;
    case WM_MOUSEMOVE: {
        if (!m_tracking) {
            TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, m_hwnd, 0};
            TrackMouseEvent(&tme);
            m_tracking = true;
        }
        if (m_dragIndex >= 0 && (wp & MK_LBUTTON)) {
            if (!m_dragging && std::abs(x - m_dragStart.x) > MulDiv(5, m_dpi, 96)) m_dragging = true;
            if (m_dragging) {
                int cx = x + m_scroll;
                int i = m_dragIndex;
                auto center = [this](int k) { return (m_rects[k].left + m_rects[k].right) / 2; };
                if (i > 0 && cx < center(i - 1)) {
                    std::swap(m_tabs[i], m_tabs[i - 1]);
                    if (m_active == i) m_active = i - 1; else if (m_active == i - 1) m_active = i;
                    m_dragIndex = i - 1;
                    Layout();
                } else if (i + 1 < Count() && cx > center(i + 1)) {
                    std::swap(m_tabs[i], m_tabs[i + 1]);
                    if (m_active == i) m_active = i + 1; else if (m_active == i + 1) m_active = i;
                    m_dragIndex = i + 1;
                    Layout();
                }
                SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
                return 0;
            }
        }
        int hit = HitTab(x, y);
        bool hc = HitClose(hit, x, y);
        if (hit != m_hover || hc != m_hoverClose) {
            m_hover = hit;
            m_hoverClose = hc;
            Invalidate();
            UpdateTooltip();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        m_tracking = false;
        if (m_hover != -1) {
            m_hover = -1;
            m_hoverClose = false;
            Invalidate();
            UpdateTooltip();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        int hit = HitTab(x, y);
        if (hit < 0) return 0;
        if (HitClose(hit, x, y)) {
            m_pressClose = hit;
            SetCapture(m_hwnd);
            return 0;
        }
        m_dragIndex = hit;
        m_dragStart = {x, y};
        m_dragging = false;
        SetCapture(m_hwnd);
        if (onActivate) onActivate(m_tabs[hit].rel);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (GetCapture() == m_hwnd) ReleaseCapture();
        if (m_pressClose >= 0) {
            int i = m_pressClose;
            m_pressClose = -1;
            if (i < Count() && HitClose(i, x, y) && onClose) onClose(m_tabs[i].rel);
        }
        m_dragIndex = -1;
        m_dragging = false;
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        int hit = HitTab(x, y);
        if (hit >= 0 && !HitClose(hit, x, y)) Pin(hit);
        return 0;
    }
    case WM_MBUTTONUP: {
        int hit = HitTab(x, y);
        if (hit >= 0 && onClose) onClose(m_tabs[hit].rel);
        return 0;
    }
    case WM_RBUTTONUP: {
        int hit = HitTab(x, y);
        if (hit >= 0 && onContextMenu) {
            POINT pt = {x, y};
            ClientToScreen(m_hwnd, &pt);
            onContextMenu(m_tabs[hit].rel, pt);
        }
        return 0;
    }
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (msg == WM_MOUSEWHEEL) delta = -delta;
        m_scroll += delta * MulDiv(48, m_dpi, 96) / WHEEL_DELTA;
        ClampScroll();
        Invalidate();
        return 0;
    }
    case WM_NOTIFY: {
        NMHDR* hdr = (NMHDR*)lp;
        if (hdr->code == TTN_GETDISPINFOW) {
            NMTTDISPINFOW* di = (NMTTDISPINFOW*)lp;
            di->lpszText = (LPWSTR)m_tipText.c_str();
        }
        return 0;
    }
    case WM_DESTROY:
        if (m_fontItalic) DeleteObject(m_fontItalic);
        if (m_smallFont) DeleteObject(m_smallFont);
        if (m_iconFont) DeleteObject(m_iconFont);
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}
