#include "pdfview.h"
#include "process.h"
#include "theme.h"
#include <algorithm>
#include <cmath>
namespace Gdiplus {
using std::max;
using std::min;
}
#include <objidl.h>
#include <gdiplus.h>

static const wchar_t* kClass = L"TeXJopanPdfView";
static const UINT WM_APP_RENDERED = WM_APP + 41;
static const UINT_PTR TIMER_RERENDER = 1;
static const UINT_PTR TIMER_MARK = 2;
static const size_t kCacheMax = 14;

// Rendered pages are kept as GDI bitmaps: BitBlt/StretchBlt draw them far faster than GDI+ DrawImage.
struct PdfView::CacheEntry {
    int index;
    HBITMAP bmp;
    int w, h;
    unsigned tick;
};

struct PdfView::RenderJob {
    HWND hwnd;
    unsigned gen;
    std::wstring gs, pdf, dir, error;
    int dpi;
    bool ok = false;
    std::vector<Page> pages;
};

static int Dpi(HWND h) {
    UINT d = GetDpiForWindow(h);
    return d ? (int)d : 96;
}

static HFONT UiFont(int dpi) {
    static HFONT font = nullptr;
    static int fontDpi = 0;
    if (font && fontDpi == dpi) return font;
    if (font) DeleteObject(font);
    NONCLIENTMETRICSW ncm = {sizeof(ncm)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi);
    font = CreateFontIndirectW(&ncm.lfMessageFont);
    fontDpi = dpi;
    return font;
}

static bool PngSize(const std::wstring& path, int& w, int& h) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    unsigned char b[24];
    DWORD got = 0;
    BOOL ok = ReadFile(f, b, 24, &got, nullptr);
    CloseHandle(f);
    if (!ok || got < 24 || b[1] != 'P' || b[2] != 'N' || b[3] != 'G') return false;
    w = (b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19];
    h = (b[20] << 24) | (b[21] << 16) | (b[22] << 8) | b[23];
    return w > 0 && h > 0;
}

bool PdfView::Register(HINSTANCE inst) {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    return RegisterClassExW(&wc) != 0;
}

HWND PdfView::Create(HWND parent, int id) {
    m_hwnd = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP, 0, 0, 10,
                             10, parent, (HMENU)(INT_PTR)id, (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE), this);
    return m_hwnd;
}

PdfView::~PdfView() {
    DropCache();
    if (!m_renderDir.empty()) DeleteTree(m_renderDir);
}

LRESULT CALLBACK PdfView::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    PdfView* self = (PdfView*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        self = (PdfView*)((CREATESTRUCTW*)lp)->lpCreateParams;
        self->m_hwnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    }
    if (self) return self->Handle(msg, wp, lp);
    return DefWindowProcW(h, msg, wp, lp);
}

// ------------------------------------------------------------------ rendering

DWORD WINAPI PdfView::RenderThread(LPVOID param) {
    RenderJob* job = (RenderJob*)param;
    EnsureDir(job->dir);
    std::wstring input = JoinPath(job->dir, L"in.pdf");
    // Work on a copy so the next latexmk run can overwrite the PDF freely.
    if (!CopyFileW(job->pdf.c_str(), input.c_str(), FALSE)) {
        job->error = L"PDF 파일을 읽을 수 없습니다";
    } else {
        std::wstring args = L"-q -dSAFER -dBATCH -dNOPAUSE -sDEVICE=png16m -dTextAlphaBits=4 -dGraphicsAlphaBits=4 "
                            L"-dNumRenderingThreads=4 " +
                            Format(L"-r%d ", job->dpi) + QuoteArg(L"-sOutputFile=" + JoinPath(job->dir, L"p-%04d.png")) +
                            L" " + QuoteArg(input);
        ProcResult r = RunProcess(job->gs, args, job->dir, 120000);
        if (!r.started) {
            job->error = L"Ghostscript를 실행할 수 없습니다";
        } else {
            for (int i = 1;; i++) {
                std::wstring png = JoinPath(job->dir, Format(L"p-%04d.png", i));
                Page p;
                if (!PngSize(png, p.wpx, p.hpx)) break;
                p.png = png;
                p.wPt = p.wpx * 72.0 / job->dpi;
                p.hPt = p.hpx * 72.0 / job->dpi;
                job->pages.push_back(p);
            }
            job->ok = !job->pages.empty();
            if (!job->ok) job->error = r.timedOut ? L"PDF 렌더링 시간 초과" : L"PDF를 렌더링하지 못했습니다";
        }
    }
    DeleteFileW(input.c_str());
    if (!PostMessageW(job->hwnd, WM_APP_RENDERED, 0, (LPARAM)job)) {
        DeleteTree(job->dir);
        delete job;
    }
    return 0;
}

double PdfView::FitScale() const {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    double wPt = 595.28;  // A4 until we know better
    if (!m_pages.empty()) {
        wPt = 0;
        for (auto& p : m_pages) wPt = std::max(wPt, p.wPt);
    }
    int margin = MulDiv(16, Dpi(m_hwnd), 96);
    double s = (rc.right - 2.0 * margin) / wPt;
    return std::max(0.1, std::min(8.0, s));
}

void PdfView::StartRender() {
    if (m_pdf.empty()) return;
    if (m_gs.empty()) {
        if (onStatus) onStatus(L"Ghostscript(gswin64c.exe)를 찾지 못해 PDF를 표시할 수 없습니다", true);
        return;
    }
    if (m_rendering) { m_rerenderQueued = true; return; }
    double target = m_fit ? FitScale() : m_scale;
    int dpi = std::max(30, std::min(600, (int)std::lround(72.0 * target)));
    RenderJob* job = new RenderJob();
    job->hwnd = m_hwnd;
    job->gen = ++m_generation;
    job->gs = m_gs;
    job->pdf = m_pdf;
    job->dpi = dpi;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    job->dir = JoinPath(JoinPath(tmp, L"TeXJopan"), Format(L"r%lu-%u", GetCurrentProcessId(), job->gen));
    m_rendering = true;
    HANDLE th = CreateThread(nullptr, 0, RenderThread, job, 0, nullptr);
    if (th) CloseHandle(th);
    else { m_rendering = false; delete job; }
}

void PdfView::OnRenderDone(RenderJob* job) {
    m_rendering = false;
    if (job->gen != m_generation || m_pdf.empty()) {
        DeleteTree(job->dir);
        delete job;
        if (m_rerenderQueued) { m_rerenderQueued = false; StartRender(); }
        return;
    }
    if (!job->ok) {
        if (onStatus) onStatus(job->error, true);
        DeleteTree(job->dir);
        delete job;
        return;
    }
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    double ratioY = m_docH > rc.bottom ? (double)m_scrollY / m_docH : 0.0;
    double ratioX = m_docW > rc.right ? (double)m_scrollX / m_docW : 0.0;

    DropCache();
    if (!m_renderDir.empty()) DeleteTree(m_renderDir);
    m_renderDir = job->dir;
    m_pages = job->pages;
    m_renderedDpi = job->dpi;
    delete job;

    if (m_fit) m_scale = FitScale();
    Layout();
    ScrollTo((int)(ratioX * m_docW), (int)(ratioY * m_docH));
    InvalidateRect(m_hwnd, nullptr, FALSE);
    m_lastPage = -1;
    NotifyPage();

    int wanted = (int)std::lround(72.0 * m_scale);
    if (m_rerenderQueued || std::abs(wanted - m_renderedDpi) > m_renderedDpi * 0.08) {
        m_rerenderQueued = false;
        StartRender();
    }
}

void PdfView::Load(const std::wstring& pdfPath) {
    m_pdf = pdfPath;
    StartRender();
}

void PdfView::Clear() {
    m_pdf.clear();
    m_generation++;
    DropCache();
    if (!m_renderDir.empty()) DeleteTree(m_renderDir);
    m_renderDir.clear();
    m_pages.clear();
    Layout();
    ScrollTo(0, 0);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    if (onPageChanged) onPageChanged(0, 0);
}

void PdfView::SetBusy(bool busy) {
    m_busy = busy;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

// ------------------------------------------------------------------ layout / scrolling

void PdfView::Layout() {
    int dpi = Dpi(m_hwnd);
    int margin = MulDiv(16, dpi, 96), gap = MulDiv(14, dpi, 96);
    int maxW = 0;
    std::vector<SIZE> sizes;
    for (auto& p : m_pages) {
        SIZE s = {(LONG)std::lround(p.wPt * m_scale), (LONG)std::lround(p.hPt * m_scale)};
        sizes.push_back(s);
        maxW = std::max(maxW, (int)s.cx);
    }
    m_rects.clear();
    int y = margin;
    for (auto& s : sizes) {
        RECT r;
        r.left = margin + (maxW - s.cx) / 2;
        r.top = y;
        r.right = r.left + s.cx;
        r.bottom = y + s.cy;
        m_rects.push_back(r);
        y += s.cy + gap;
    }
    m_docW = maxW + 2 * margin;
    m_docH = m_pages.empty() ? 0 : y - gap + margin;
    UpdateScrollBars();
}

void PdfView::UpdateScrollBars() {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    SCROLLINFO si = {sizeof(si)};
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
    si.nMin = 0;
    si.nMax = std::max(0, m_docH - 1);
    si.nPage = rc.bottom;
    si.nPos = m_scrollY;
    SetScrollInfo(m_hwnd, SB_VERT, &si, TRUE);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMax = m_docW > rc.right ? m_docW - 1 : 0;
    si.nPage = rc.right;
    si.nPos = m_scrollX;
    SetScrollInfo(m_hwnd, SB_HORZ, &si, TRUE);
}

void PdfView::ScrollTo(int x, int y) {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    m_scrollX = std::max(0, std::min(x, m_docW - (int)rc.right));
    m_scrollY = std::max(0, std::min(y, m_docH - (int)rc.bottom));
    UpdateScrollBars();
    InvalidateRect(m_hwnd, nullptr, FALSE);
    NotifyPage();
}

int PdfView::PageAt(int docY) const {
    int cur = m_rects.empty() ? -1 : 0;
    for (size_t i = 0; i < m_rects.size(); i++) {
        if (m_rects[i].top <= docY) cur = (int)i; else break;
    }
    return cur;
}

void PdfView::NotifyPage() {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    int p = PageAt(m_scrollY + rc.bottom / 3);
    if (p != m_lastPage) {
        m_lastPage = p;
        if (onPageChanged) onPageChanged(p + 1, (int)m_pages.size());
    }
}

void PdfView::SetZoom(double scale, bool fit) {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    double ratioY = m_docH > 0 ? (m_scrollY + rc.bottom / 2.0) / m_docH : 0;
    double ratioX = m_docW > 0 ? (m_scrollX + rc.right / 2.0) / m_docW : 0;
    m_fit = fit;
    m_scale = fit ? FitScale() : std::max(0.1, std::min(8.0, scale));
    Layout();
    ScrollTo((int)(ratioX * m_docW - rc.right / 2.0), (int)(ratioY * m_docH - rc.bottom / 2.0));
    SetTimer(m_hwnd, TIMER_RERENDER, 300, nullptr);
    m_lastPage = -1;
    NotifyPage();
}

void PdfView::ZoomIn() { SetZoom(m_scale * 1.2, false); }
void PdfView::ZoomOut() { SetZoom(m_scale / 1.2, false); }
void PdfView::ZoomFit() { SetZoom(0, true); }

void PdfView::ShowSyncMark(int page, double h, double v, double w, double hgt) {
    if (page < 1 || page > (int)m_rects.size()) return;
    m_mark.page = page - 1;
    m_mark.h = h;
    m_mark.v = v;
    m_mark.w = w;
    m_mark.hgt = hgt;
    m_mark.start = GetTickCount();
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    int top = m_rects[page - 1].top + (int)((v - hgt) * m_scale);
    ScrollTo(m_scrollX, top - rc.bottom / 3);
    SetTimer(m_hwnd, TIMER_MARK, 40, nullptr);
}

// ------------------------------------------------------------------ bitmap cache

void PdfView::DropCache() {
    for (auto* e : m_cache) {
        DeleteObject(e->bmp);
        delete e;
    }
    m_cache.clear();
}

void* PdfView::GetBitmap(int index) {
    for (auto* e : m_cache) {
        if (e->index == index) {
            e->tick = ++m_cacheTick;
            return e;
        }
    }
    if (index < 0 || index >= (int)m_pages.size()) return nullptr;
    HBITMAP hbm = nullptr;
    int w = 0, h = 0;
    {
        Gdiplus::Bitmap src(m_pages[index].png.c_str());
        if (src.GetLastStatus() != Gdiplus::Ok) return nullptr;
        w = (int)src.GetWidth();
        h = (int)src.GetHeight();
        if (src.GetHBITMAP(Gdiplus::Color(255, 255, 255, 255), &hbm) != Gdiplus::Ok) return nullptr;
    }  // src released here, so the PNG file is not locked
    if (m_cache.size() >= kCacheMax) {
        auto oldest = std::min_element(m_cache.begin(), m_cache.end(),
                                       [](CacheEntry* a, CacheEntry* b) { return a->tick < b->tick; });
        DeleteObject((*oldest)->bmp);
        delete *oldest;
        m_cache.erase(oldest);
    }
    CacheEntry* e = new CacheEntry{index, hbm, w, h, ++m_cacheTick};
    m_cache.push_back(e);
    return e;
}

// ------------------------------------------------------------------ painting

void PdfView::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    int dpi = Dpi(m_hwnd);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, std::max(1L, rc.right), std::max(1L, rc.bottom));
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(theme::PdfBg);
    FillRect(mem, &rc, bg);
    DeleteObject(bg);

    int offX = m_docW < rc.right ? (rc.right - m_docW) / 2 : 0;
    {
        // pages: soft shadow, then the rendered bitmap (or white while it is not loaded yet)
        HBRUSH shadow = CreateSolidBrush(RGB(0xC4, 0xD4, 0xE2));
        HDC pageDC = CreateCompatibleDC(mem);
        HGDIOBJ pageOld = nullptr;
        for (size_t i = 0; i < m_rects.size(); i++) {
            RECT r = m_rects[i];
            OffsetRect(&r, offX - m_scrollX, -m_scrollY);
            if (r.bottom < 0 || r.top > rc.bottom) continue;
            int sw = MulDiv(2, dpi, 96);
            RECT sr = {r.left + sw, r.top + sw, r.right + sw, r.bottom + sw};
            FillRect(mem, &sr, shadow);
            int w = r.right - r.left, h = r.bottom - r.top;
            CacheEntry* e = (CacheEntry*)GetBitmap((int)i);
            if (!e) {
                FillRect(mem, &r, (HBRUSH)GetStockObject(WHITE_BRUSH));
                continue;
            }
            HGDIOBJ prev = SelectObject(pageDC, e->bmp);
            if (!pageOld) pageOld = prev;
            if (std::abs(e->w - w) <= 1 && std::abs(e->h - h) <= 1) {
                BitBlt(mem, r.left, r.top, w, h, pageDC, 0, 0, SRCCOPY);
            } else {
                // While the pane is being resized, the cheapest scaling keeps every frame fast; once it
                // settles (TIMER_RERENDER) the page is redrawn with smooth halftone scaling.
                SetStretchBltMode(mem, m_live ? COLORONCOLOR : HALFTONE);
                SetBrushOrgEx(mem, 0, 0, nullptr);
                StretchBlt(mem, r.left, r.top, w, h, pageDC, 0, 0, e->w, e->h, SRCCOPY);
            }
        }
        if (pageOld) SelectObject(pageDC, pageOld);
        DeleteDC(pageDC);
        DeleteObject(shadow);
    }
    if (m_mark.page >= 0 && m_mark.page < (int)m_rects.size()) {  // GDI+ only while a mark is showing
        Gdiplus::Graphics g(mem);
        // SyncTeX highlight
        {
            DWORD el = GetTickCount() - m_mark.start;
            if (el < 2400) {
                double a = el < 1400 ? 1.0 : 1.0 - (el - 1400) / 1000.0;
                RECT pr = m_rects[m_mark.page];
                OffsetRect(&pr, offX - m_scrollX, -m_scrollY);
                double hgt = std::max(m_mark.hgt * m_scale, MulDiv(14, dpi, 96) * 1.0);
                double left = m_mark.w > 1 ? m_mark.h * m_scale : MulDiv(12, dpi, 96);
                double width = m_mark.w > 1 ? m_mark.w * m_scale : (pr.right - pr.left) - 2.0 * MulDiv(12, dpi, 96);
                double top = m_mark.v * m_scale - hgt;
                Gdiplus::SolidBrush fill(Gdiplus::Color((BYTE)(a * 95), 240, 180, 40));
                Gdiplus::Pen pen(Gdiplus::Color((BYTE)(a * 200), 215, 140, 0), (Gdiplus::REAL)MulDiv(2, dpi, 96));
                Gdiplus::RectF box((Gdiplus::REAL)(pr.left + left), (Gdiplus::REAL)(pr.top + top),
                                   (Gdiplus::REAL)width, (Gdiplus::REAL)hgt);
                g.FillRectangle(&fill, box);
                g.DrawRectangle(&pen, box);
            }
        }
    }

    HFONT oldFont = (HFONT)SelectObject(mem, UiFont(dpi));
    SetBkMode(mem, TRANSPARENT);
    if (m_pages.empty()) {
        SetTextColor(mem, theme::Muted);
        RECT tr = rc;
        const wchar_t* text = m_rendering ? L"PDF를 그리는 중…"
                                          : L"컴파일하면 PDF가 여기에 표시됩니다.\n\nPDF를 더블클릭하면 해당 원고 위치로,\n원고에서 Ctrl+J를 누르면 PDF 위치로 이동합니다.";
        RECT calc = tr;
        DrawTextW(mem, text, -1, &calc, DT_CENTER | DT_WORDBREAK | DT_CALCRECT);
        tr.top = (rc.bottom - (calc.bottom - calc.top)) / 2;
        DrawTextW(mem, text, -1, &tr, DT_CENTER | DT_WORDBREAK);
    }
    if (m_busy || m_rendering) {
        const wchar_t* badge = m_busy ? L"  컴파일 중…  " : L"  렌더링 중…  ";
        SIZE sz;
        GetTextExtentPoint32W(mem, badge, (int)wcslen(badge), &sz);
        int pad = MulDiv(6, dpi, 96);
        RECT br = {rc.right - sz.cx - 3 * pad, pad, rc.right - pad, pad + sz.cy + pad};
        HBRUSH b = CreateSolidBrush(theme::Accent);
        FillRect(mem, &br, b);
        DeleteObject(b);
        SetTextColor(mem, RGB(255, 255, 255));
        DrawTextW(mem, badge, -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    SelectObject(mem, oldFont);

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// ------------------------------------------------------------------ messages

LRESULT PdfView::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    static POINT dragStart;
    static int dragScrollX, dragScrollY;
    static bool dragging = false;

    switch (msg) {
    case WM_APP_RENDERED:
        OnRenderDone((RenderJob*)lp);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(m_hwnd, &ps);
        Paint(hdc);
        EndPaint(m_hwnd, &ps);
        return 0;
    }
    case WM_SIZE: {
        if (!m_pages.empty()) {
            m_live = true;  // fast scaling until the size stops changing
            SetTimer(m_hwnd, TIMER_RERENDER, 300, nullptr);
        }
        if (m_fit && !m_pages.empty()) {
            RECT rc;
            GetClientRect(m_hwnd, &rc);
            double ratioY = m_docH > 0 ? (double)m_scrollY / m_docH : 0;
            m_scale = FitScale();
            Layout();
            ScrollTo(0, (int)(ratioY * m_docH));
        } else {
            Layout();
            ScrollTo(m_scrollX, m_scrollY);
        }
        return 0;
    }
    case WM_TIMER:
        if (wp == TIMER_RERENDER) {
            KillTimer(m_hwnd, TIMER_RERENDER);
            if (m_live) {
                m_live = false;
                InvalidateRect(m_hwnd, nullptr, FALSE);  // settle: redraw with high-quality scaling
            }
            int wanted = (int)std::lround(72.0 * m_scale);
            if (!m_pages.empty() && std::abs(wanted - m_renderedDpi) > m_renderedDpi * 0.08) StartRender();
            if (onPageChanged) { m_lastPage = -1; NotifyPage(); }
        } else if (wp == TIMER_MARK) {
            InvalidateRect(m_hwnd, nullptr, FALSE);
            if (GetTickCount() - m_mark.start > 2500) {
                KillTimer(m_hwnd, TIMER_MARK);
                m_mark.page = -1;
            }
        }
        return 0;
    case WM_VSCROLL:
    case WM_HSCROLL: {
        bool vert = msg == WM_VSCROLL;
        RECT rc;
        GetClientRect(m_hwnd, &rc);
        SCROLLINFO si = {sizeof(si), SIF_ALL};
        GetScrollInfo(m_hwnd, vert ? SB_VERT : SB_HORZ, &si);
        int pos = vert ? m_scrollY : m_scrollX;
        int line = MulDiv(48, Dpi(m_hwnd), 96);
        int page = (vert ? rc.bottom : rc.right) * 9 / 10;
        switch (LOWORD(wp)) {
        case SB_LINEUP: pos -= line; break;
        case SB_LINEDOWN: pos += line; break;
        case SB_PAGEUP: pos -= page; break;
        case SB_PAGEDOWN: pos += page; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: pos = si.nTrackPos; break;
        case SB_TOP: pos = 0; break;
        case SB_BOTTOM: pos = 1 << 30; break;
        }
        if (vert) ScrollTo(m_scrollX, pos); else ScrollTo(pos, m_scrollY);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
            if (!m_pages.empty()) SetZoom(m_scale * (delta > 0 ? 1.1 : 1 / 1.1), false);
        } else {
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            int step = MulDiv(40, Dpi(m_hwnd), 96) * (int)std::max(1u, lines) / 3;
            ScrollTo(m_scrollX, m_scrollY - delta * step / WHEEL_DELTA);
        }
        return 0;
    }
    case WM_MOUSEHWHEEL:
        ScrollTo(m_scrollX + GET_WHEEL_DELTA_WPARAM(wp) * MulDiv(40, Dpi(m_hwnd), 96) / WHEEL_DELTA, m_scrollY);
        return 0;
    case WM_KEYDOWN: {
        RECT rc;
        GetClientRect(m_hwnd, &rc);
        int line = MulDiv(48, Dpi(m_hwnd), 96);
        switch (wp) {
        case VK_UP: ScrollTo(m_scrollX, m_scrollY - line); return 0;
        case VK_DOWN: ScrollTo(m_scrollX, m_scrollY + line); return 0;
        case VK_LEFT: ScrollTo(m_scrollX - line, m_scrollY); return 0;
        case VK_RIGHT: ScrollTo(m_scrollX + line, m_scrollY); return 0;
        case VK_PRIOR: ScrollTo(m_scrollX, m_scrollY - rc.bottom * 9 / 10); return 0;
        case VK_NEXT:
        case VK_SPACE: ScrollTo(m_scrollX, m_scrollY + rc.bottom * 9 / 10); return 0;
        case VK_HOME: ScrollTo(0, 0); return 0;
        case VK_END: ScrollTo(0, 1 << 30); return 0;
        }
        break;
    }
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;
    case WM_LBUTTONDOWN:
        SetFocus(m_hwnd);
        dragging = true;
        dragStart = {(short)LOWORD(lp), (short)HIWORD(lp)};
        dragScrollX = m_scrollX;
        dragScrollY = m_scrollY;
        SetCapture(m_hwnd);
        return 0;
    case WM_MOUSEMOVE:
        if (dragging && (wp & MK_LBUTTON)) {
            int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
            SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
            ScrollTo(dragScrollX - (x - dragStart.x), dragScrollY - (y - dragStart.y));
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (dragging) {
            dragging = false;
            if (msg == WM_LBUTTONUP) ReleaseCapture();
        }
        return 0;
    case WM_LBUTTONDBLCLK: {
        RECT rc;
        GetClientRect(m_hwnd, &rc);
        int offX = m_docW < rc.right ? (rc.right - m_docW) / 2 : 0;
        int x = (short)LOWORD(lp) - offX + m_scrollX, y = (short)HIWORD(lp) + m_scrollY;
        for (size_t i = 0; i < m_rects.size(); i++) {
            const RECT& r = m_rects[i];
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
                if (onDoubleClick) onDoubleClick((int)i + 1, (x - r.left) / m_scale, (y - r.top) / m_scale);
                break;
            }
        }
        return 0;
    }
    case WM_DPICHANGED_AFTERPARENT:
        if (m_fit) m_scale = FitScale();
        Layout();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}
