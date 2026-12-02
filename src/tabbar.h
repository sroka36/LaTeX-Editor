#pragma once
#include "util.h"
#include <commctrl.h>
#include <functional>

// VS Code-style document tab strip: file-type icon, name (italic while a
// preview tab), dirty dot that turns into a close button on hover, drag to
// reorder, wheel to scroll when the tabs overflow.
class TabBar {
public:
    struct Tab {
        std::wstring rel;      // workspace-relative path ('/' separators)
        bool dirty = false;
        bool preview = false;
    };

    std::function<void(std::wstring rel)> onActivate;
    std::function<void(std::wstring rel)> onClose;
    std::function<void(std::wstring rel, POINT screen)> onContextMenu;

    static bool Register(HINSTANCE inst);
    HWND Create(HWND parent, int id);
    HWND Hwnd() const { return m_hwnd; }
    void SetFont(HFONT font);
    // File-type icons shared with the file tree; iconFor maps a path to an image index.
    void SetImageList(HIMAGELIST images, std::function<int(const std::wstring&)> iconFor);
    int PreferredHeight() const;

    int Count() const { return (int)m_tabs.size(); }
    const Tab& At(int i) const { return m_tabs[i]; }
    int Find(const std::wstring& rel) const;
    int Active() const { return m_active; }
    int PreviewIndex() const;

    // Inserts after the active tab (or at the end) and returns its index.
    int Add(const std::wstring& rel, bool preview);
    void Remove(int i);
    void Clear();
    void SetActive(int i);
    void SetDirty(const std::wstring& rel, bool dirty);
    void Pin(int i);
    void Replace(int i, const std::wstring& rel, bool preview);
    void Invalidate();

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);
    void Layout();
    void Paint(HDC hdc);
    int HitTab(int x, int y) const;
    bool HitClose(int i, int x, int y) const;
    RECT CloseRect(int i) const;
    void EnsureVisible(int i);
    void ClampScroll();
    std::wstring Label(int i) const;
    void UpdateTooltip();

    HWND m_hwnd = nullptr;
    HWND m_tip = nullptr;
    HIMAGELIST m_images = nullptr;
    std::function<int(const std::wstring&)> m_iconFor;
    HFONT m_font = nullptr, m_fontItalic = nullptr, m_iconFont = nullptr, m_smallFont = nullptr;
    int m_dpi = 96;
    std::vector<Tab> m_tabs;
    std::vector<RECT> m_rects;   // content coordinates (before scroll)
    int m_active = -1;
    int m_hover = -1;
    bool m_hoverClose = false;
    int m_pressClose = -1;
    int m_scroll = 0;
    int m_contentW = 0;
    // dragging
    int m_dragIndex = -1;
    POINT m_dragStart = {};
    bool m_dragging = false;
    bool m_tracking = false;
    std::wstring m_tipText;
};
