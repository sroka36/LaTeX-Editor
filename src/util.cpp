#include "util.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <cstdarg>
#include <cwctype>
#include <algorithm>

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) {
        // Not valid UTF-8: fall back to the ANSI code page (e.g. CP949 files).
        n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), &w[0], n);
        return w;
    }
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)std::towlower(c);
    return s;
}

std::wstring Trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && iswspace(s[a])) a++;
    while (b > a && iswspace(s[b - 1])) b--;
    return s.substr(a, b - a);
}

bool StartsWith(const std::wstring& s, const std::wstring& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
bool EndsWith(const std::wstring& s, const std::wstring& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

std::wstring ReplaceAll(std::wstring s, const std::wstring& from, const std::wstring& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::wstring::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::wstring Format(const wchar_t* fmt, ...) {
    wchar_t buf[2048];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(buf, 2047, fmt, ap);
    va_end(ap);
    buf[2047] = 0;
    return buf;
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    wchar_t last = a.back();
    if (last == L'\\' || last == L'/') return a + b;
    return a + L"\\" + b;
}

std::wstring DirName(const std::wstring& p) {
    size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? std::wstring() : p.substr(0, i);
}

std::wstring BaseName(const std::wstring& p) {
    size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? p : p.substr(i + 1);
}

std::wstring ExtOf(const std::wstring& p) {
    std::wstring b = BaseName(p);
    size_t i = b.find_last_of(L'.');
    return i == std::wstring::npos ? std::wstring() : Lower(b.substr(i + 1));
}

std::wstring FullPath(const std::wstring& p) {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetFullPathNameW(p.c_str(), MAX_PATH * 4, buf, nullptr);
    if (n == 0 || n >= MAX_PATH * 4) return p;
    std::wstring r(buf, n);
    while (r.size() > 3 && (r.back() == L'\\' || r.back() == L'/')) r.pop_back();
    return r;
}

std::wstring ToNative(const std::wstring& rel) { return ReplaceAll(rel, L"/", L"\\"); }
std::wstring ToRel(const std::wstring& native) { return ReplaceAll(native, L"\\", L"/"); }

std::wstring NormJoinRel(const std::wstring& dir, const std::wstring& p) {
    std::vector<std::wstring> out;
    auto feed = [&out](const std::wstring& s) {
        size_t start = 0;
        std::wstring t = ReplaceAll(s, L"\\", L"/");
        while (start <= t.size()) {
            size_t e = t.find(L'/', start);
            if (e == std::wstring::npos) e = t.size();
            std::wstring seg = t.substr(start, e - start);
            if (seg.empty() || seg == L".") {
            } else if (seg == L"..") {
                if (!out.empty()) out.pop_back();
            } else {
                out.push_back(seg);
            }
            start = e + 1;
        }
    };
    feed(dir);
    feed(p);
    std::wstring r;
    for (size_t i = 0; i < out.size(); i++) {
        if (i) r += L"/";
        r += out[i];
    }
    return r;
}

bool IsInside(const std::wstring& fullPath, const std::wstring& root) {
    std::wstring f = Lower(fullPath), r = Lower(root);
    if (!r.empty() && r.back() != L'\\') r += L"\\";
    return StartsWith(f, r);
}

std::wstring RelativeTo(const std::wstring& fullPath, const std::wstring& root) {
    if (!IsInside(fullPath, root)) return std::wstring();
    size_t n = root.size();
    if (n && root.back() != L'\\') n++;
    return ToRel(fullPath.substr(n));
}

bool FileExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool EnsureDir(const std::wstring& p) {
    if (DirExists(p)) return true;
    int r = SHCreateDirectoryExW(nullptr, FullPath(p).c_str(), nullptr);
    return r == ERROR_SUCCESS || r == ERROR_ALREADY_EXISTS || r == ERROR_FILE_EXISTS;
}

void DeleteTree(const std::wstring& dir) {
    if (dir.empty() || !DirExists(dir)) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            std::wstring p = JoinPath(dir, name);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) DeleteTree(p);
            else DeleteFileW(p.c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return DirName(std::wstring(buf, n));
}

std::wstring FindOnPath(const wchar_t* exeName) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = SearchPathW(nullptr, exeName, nullptr, MAX_PATH * 2, buf, nullptr);
    if (n == 0 || n >= MAX_PATH * 2) return std::wstring();
    return std::wstring(buf, n);
}

std::wstring QuoteArg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    size_t bs = 0;
    for (wchar_t c : a) {
        if (c == L'\\') { bs++; continue; }
        if (c == L'"') { r.append(bs * 2 + 1, L'\\'); r += L'"'; bs = 0; continue; }
        r.append(bs, L'\\');
        bs = 0;
        r += c;
    }
    r.append(bs * 2, L'\\');
    r += L"\"";
    return r;
}

bool ReadFileBytes(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size) || size.QuadPart > (1LL << 30)) { CloseHandle(h); return false; }
    out.resize((size_t)size.QuadPart);
    DWORD read = 0;
    BOOL ok = out.empty() ? TRUE : ReadFile(h, &out[0], (DWORD)out.size(), &read, nullptr);
    CloseHandle(h);
    if (!ok) return false;
    out.resize(read);
    return true;
}

bool WriteFileBytes(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".tmp~";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = data.empty() ? TRUE : WriteFile(h, data.data(), (DWORD)data.size(), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != data.size()) { DeleteFileW(tmp.c_str()); return false; }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool LoadTextFile(const std::wstring& path, TextFile& out) {
    std::string bytes;
    if (!ReadFileBytes(path, bytes)) return false;
    out.bom = bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB &&
              (unsigned char)bytes[2] == 0xBF;
    if (out.bom) bytes.erase(0, 3);
    std::wstring w = Utf8ToWide(bytes);
    out.crlf = w.find(L"\r\n") != std::wstring::npos;
    std::wstring t;
    t.reserve(w.size());
    for (size_t i = 0; i < w.size(); i++) {
        if (w[i] == L'\r') {
            t += L'\n';
            if (i + 1 < w.size() && w[i + 1] == L'\n') i++;
        } else {
            t += w[i];
        }
    }
    out.text.swap(t);
    return true;
}

bool SaveTextFile(const std::wstring& path, const std::wstring& textLF, bool bom, bool crlf) {
    std::wstring w = crlf ? ReplaceAll(textLF, L"\n", L"\r\n") : textLF;
    std::string bytes = WideToUtf8(w);
    if (bom) bytes.insert(0, "\xEF\xBB\xBF");
    return WriteFileBytes(path, bytes);
}
