#pragma once
#include <string>
#include <vector>

// Korean reference text for LaTeX commands, environments, packages, classes and bibliography styles,
// shown in the completion "details" panel and on hover.
struct DocEntry {
    std::wstring usage;    // e.g. \frac{분자}{분모}
    std::wstring glyph;    // rendered symbol for math symbols (≤, α ...), else empty
    std::wstring desc;     // what it does
    std::wstring example;  // a short example
    std::wstring package;  // package it needs, empty for the LaTeX kernel
};

bool LookupCommand(const std::wstring& name, DocEntry& out);      // name without the backslash
bool LookupEnvironment(const std::wstring& name, DocEntry& out);
bool LookupPackage(const std::wstring& name, DocEntry& out);
bool LookupClass(const std::wstring& name, DocEntry& out);
bool LookupBibStyle(const std::wstring& name, DocEntry& out);
// Values of a few commands with a fixed set of arguments (\pagestyle{plain}, \pagenumbering{roman} ...).
bool LookupArgumentValue(const std::wstring& command, const std::wstring& value, DocEntry& out);
// Commands whose {argument} is a font name (\setmainfont, \hangulfontspec, \newfontfamily\cs ...).
bool IsFontCommand(const std::wstring& name);
// Those whose font comes after another argument: \newfontfamily\titlefont{font}, \babelfont{rm}{font}.
bool IsFontFamilyDef(const std::wstring& name);
// Fixed values a command takes (\pagestyle: plain, empty ...; \babelfont: rm, sf, tt).
std::vector<std::wstring> ArgumentValues(const std::wstring& command);
