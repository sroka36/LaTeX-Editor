#pragma once
#include "util.h"

enum class IssueType { Error = 0, Warning = 1, BadBox = 2 };

struct Issue {
    IssueType type = IssueType::Warning;
    std::wstring file;     // workspace-relative ('/' separators) or empty
    int line = 0;          // 1-based, 0 = unknown
    std::wstring message;
    std::wstring detail;
    bool bang = false;     // "! ..." style error without file:line
};

// mainDirRel: directory of the main file relative to the workspace ("" for root).
std::vector<Issue> ParseLatexLog(const std::wstring& log, const std::wstring& mainDirRel);
