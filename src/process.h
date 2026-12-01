#pragma once
#include "util.h"

struct ProcResult {
    bool started = false;
    bool timedOut = false;
    DWORD exitCode = (DWORD)-1;
    std::string output;   // stdout + stderr, raw bytes
    DWORD ms = 0;
};

// Runs a console program hidden, captures its output and kills the whole
// process tree (via a job object) if it exceeds the timeout.
ProcResult RunProcess(const std::wstring& exe, const std::wstring& args, const std::wstring& cwd, DWORD timeoutMs);
