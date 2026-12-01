#include "process.h"
#include <algorithm>

static void DrainPipe(HANDLE rd, std::string& out) {
    char buf[8192];
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) || avail == 0) return;
        DWORD got = 0;
        if (!ReadFile(rd, buf, (DWORD)std::min<DWORD>(avail, sizeof(buf)), &got, nullptr) || got == 0) return;
        out.append(buf, got);
    }
}

ProcResult RunProcess(const std::wstring& exe, const std::wstring& args, const std::wstring& cwd, DWORD timeoutMs) {
    ProcResult r;
    DWORD t0 = GetTickCount();

    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 16)) return r;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = wr;

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
    }

    std::wstring cmd = QuoteArg(exe) + L" " + args;
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(0);
    PROCESS_INFORMATION pi = {};
    BOOL ok = CreateProcessW(exe.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, nullptr,
                             cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(rd);
        if (job) CloseHandle(job);
        return r;
    }
    r.started = true;
    if (job) AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    for (;;) {
        DrainPipe(rd, r.output);
        DWORD w = WaitForSingleObject(pi.hProcess, 40);
        if (w == WAIT_OBJECT_0) break;
        if (GetTickCount() - t0 > timeoutMs) {
            r.timedOut = true;
            if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            break;
        }
    }
    // Collect what is left once the process has exited.
    for (int i = 0; i < 5; i++) { DrainPipe(rd, r.output); Sleep(5); }
    GetExitCodeProcess(pi.hProcess, &r.exitCode);
    if (r.timedOut) r.exitCode = (DWORD)-1;
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
    if (job) CloseHandle(job);   // kills any leftover children
    r.ms = GetTickCount() - t0;
    return r;
}
