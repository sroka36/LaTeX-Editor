#pragma once
#include "util.h"
#include <functional>

// A scrollable PDF page viewer. Pages are rasterized by Ghostscript
// (bundled with TeX Live) in a background thread and drawn with GDI+.
class PdfView {
public:
    std::function<void(int page, double xPt, double yPt)> onDoubleClick;  // SyncTeX inverse search
    std::function<void(int cur, int total)> onPageChanged;
    std::function<void(const std::wstring& msg, bool error)> onStatus;

    static bool Register(HINSTANCE inst);
    HWND Create(HWND parent, int id);
    HWND Hwnd() const { return m_hwnd; }

    void SetGhostscript(const std::wstring& exe) { m_gs = exe; }
    void Load(const std::wstring& pdfPath);  // (re)render the PDF, keeping the scroll position
    void Clear();
    void SetBusy(bool busy);

    void ZoomIn();
    void ZoomOut();
    void ZoomFit();
    bool IsFit() const { return m_fit; }
    double Scale() const { return m_scale; }
    void SetZoom(double scale, bool fit);

    // Highlight a SyncTeX box (PDF points, origin top-left, v = baseline).
    void ShowSyncMark(int page, double h, double v, double w, double hgt);

    ~PdfView();

private:
    struct Page {
        std::wstring png;
        int wpx = 0, hpx = 0;    // rendered bitmap size
        double wPt = 0, hPt = 0; // page size in points
    };
    struct RenderJob;
    struct CacheEntry;

    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static DWORD WINAPI RenderThread(LPVOID);
    LRESULT Handle(UINT, WPARAM, LPARAM);

    void StartRender();
    void OnRenderDone(RenderJob* job);
    void Layout();
    void UpdateScrollBars();
    void ScrollTo(int x, int y);
    void Paint(HDC hdc);
    void* GetBitmap(int index);   // Gdiplus::Bitmap*
    void DropCache();
    double FitScale() const;
    int PageAt(int docY) const;
    void NotifyPage();

    HWND m_hwnd = nullptr;
    std::wstring m_gs;
    std::wstring m_pdf;
    std::wstring m_renderDir;
    std::vector<Page> m_pages;
    std::vector<RECT> m_rects;    // page rectangles in document coordinates (device px)
    int m_docW = 0, m_docH = 0;
    int m_scrollX = 0, m_scrollY = 0;
    double m_scale = 1.0;         // device px per PDF point
    bool m_fit = true;
    int m_renderedDpi = 0;
    unsigned m_generation = 0;
    bool m_rendering = false;
    bool m_rerenderQueued = false;
    bool m_busy = false;
    bool m_live = false;          // being resized: draw with fast scaling until it settles
    int m_lastPage = -1;

    std::vector<CacheEntry*> m_cache;
    unsigned m_cacheTick = 0;

    struct SyncMark { int page = -1; double h = 0, v = 0, w = 0, hgt = 0; DWORD start = 0; } m_mark;
};
