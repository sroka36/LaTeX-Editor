#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// Sky-blue palette shared by every part of the UI.
namespace theme {

// surfaces
constexpr COLORREF Chrome = RGB(0xF4, 0xF9, 0xFD);     // title bar, menu bar, toolbar
constexpr COLORREF Sidebar = RGB(0xEC, 0xF4, 0xFB);    // file tree / outline
constexpr COLORREF Strip = RGB(0xE3, 0xEF, 0xF9);      // tab strip, PDF toolbar, status bar
constexpr COLORREF EditorBg = RGB(0xFC, 0xFE, 0xFF);   // editor + active tab
constexpr COLORREF Surface = RGB(0xFF, 0xFF, 0xFF);    // buttons, lists
constexpr COLORREF PdfBg = RGB(0xD8, 0xE6, 0xF2);      // behind PDF pages
constexpr COLORREF Border = RGB(0xCF, 0xE1, 0xF0);
constexpr COLORREF BorderStrong = RGB(0xB4, 0xD0, 0xE8);

// accent
constexpr COLORREF Accent = RGB(0x2B, 0x8A, 0xD8);
constexpr COLORREF AccentDark = RGB(0x1A, 0x6C, 0xB4);
constexpr COLORREF AccentSoft = RGB(0xD6, 0xEA, 0xFA);   // selection
constexpr COLORREF AccentHover = RGB(0xE7, 0xF2, 0xFD);  // hover

// text
constexpr COLORREF Text = RGB(0x1D, 0x2B, 0x38);
constexpr COLORREF Muted = RGB(0x5B, 0x72, 0x86);
constexpr COLORREF Faint = RGB(0x9A, 0xB0, 0xC2);

// status
constexpr COLORREF Error = RGB(0xD0, 0x45, 0x45);
constexpr COLORREF ErrorBg = RGB(0xFC, 0xEB, 0xEB);
constexpr COLORREF Warn = RGB(0xC2, 0x84, 0x10);
constexpr COLORREF WarnBg = RGB(0xFD, 0xF5, 0xE1);
constexpr COLORREF Info = RGB(0x2B, 0x8A, 0xD8);

// LaTeX syntax
constexpr COLORREF SynCommand = RGB(0x1B, 0x6E, 0xB8);
constexpr COLORREF SynEnv = RGB(0x8A, 0x4C, 0xC4);
constexpr COLORREF SynMath = RGB(0xC0, 0x5A, 0x1C);
constexpr COLORREF SynComment = RGB(0x82, 0x9B, 0xAF);
constexpr COLORREF SynSpecial = RGB(0x0D, 0x8A, 0x8A);
constexpr COLORREF SynOption = RGB(0x5F, 0x80, 0x9A);
constexpr COLORREF SynVerbatim = RGB(0x40, 0x55, 0x68);

// file-type icon colours
constexpr COLORREF IconFolder = RGB(0x4F, 0xA6, 0xE8);
constexpr COLORREF IconTex = RGB(0x2B, 0x8A, 0xD8);
constexpr COLORREF IconBib = RGB(0xD0, 0x8C, 0x1A);
constexpr COLORREF IconSty = RGB(0x8A, 0x4C, 0xC4);
constexpr COLORREF IconImage = RGB(0x13, 0x9C, 0x8C);
constexpr COLORREF IconPdf = RGB(0xD0, 0x45, 0x45);
constexpr COLORREF IconOther = RGB(0x7D, 0x93, 0xA6);

}  // namespace theme
