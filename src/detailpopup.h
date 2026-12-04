#pragma once
#include "util.h"

// What the details popup shows for one completion item or hovered command.
struct Detail {
    std::wstring title;       // usage line, e.g. \frac{분자}{분모}
    std::wstring glyph;       // big rendered symbol (≤, α), optional
    std::wstring body;        // description
    std::wstring example;     // code example (may span lines), optional
    std::wstring note;        // muted line: package / file:line, optional
    std::wstring fontFamily;  // show a text sample in this font, optional
    COLORREF swatch = CLR_INVALID;  // colour preview, optional
    bool Empty() const { return title.empty() && body.empty(); }
};

// Borderless, non-activating tooltip-like window drawn in the app theme.
class DetailPopup {
public:
    static bool Register(HINSTANCE inst);
    // anchor (screen coords): with beside=true the completion list's rectangle — the popup goes to its
    // right (or left when there is no room); otherwise a text position — the popup goes below it (or above).
    void Show(HWND owner, const Detail& d, const RECT& anchor, bool beside, const std::wstring& footer);
    void Hide();
    bool Visible() const { return m_hwnd && IsWindowVisible(m_hwnd); }

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    int Layout(HDC dc, bool paint);  // returns content height
    void MakeFonts(int dpi);
    void FreeFonts();

    HWND m_hwnd = nullptr;
    Detail m_d;
    std::wstring m_footer;
    int m_dpi = 0, m_width = 0;
    HFONT m_title = nullptr, m_body = nullptr, m_mono = nullptr, m_small = nullptr, m_glyph = nullptr,
          m_sample = nullptr;
    std::wstring m_sampleFamily;
};
