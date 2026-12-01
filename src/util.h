#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <vector>
#include <utility>

// ---- strings ----
std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);
std::wstring Lower(std::wstring s);
std::wstring Trim(const std::wstring& s);
bool StartsWith(const std::wstring& s, const std::wstring& prefix);
bool EndsWith(const std::wstring& s, const std::wstring& suffix);
std::wstring ReplaceAll(std::wstring s, const std::wstring& from, const std::wstring& to);
std::wstring Format(const wchar_t* fmt, ...);

// ---- paths (workspace-relative paths use '/' separators) ----
std::wstring JoinPath(const std::wstring& a, const std::wstring& b);
std::wstring DirName(const std::wstring& p);          // works for '/' and '\\'
std::wstring BaseName(const std::wstring& p);
std::wstring ExtOf(const std::wstring& p);            // lowercase, without dot
std::wstring FullPath(const std::wstring& p);
std::wstring ToNative(const std::wstring& rel);       // '/' -> '\\'
std::wstring ToRel(const std::wstring& native);       // '\\' -> '/'
std::wstring NormJoinRel(const std::wstring& dir, const std::wstring& p); // resolves ./ and ../
bool IsInside(const std::wstring& fullPath, const std::wstring& root);
std::wstring RelativeTo(const std::wstring& fullPath, const std::wstring& root);
bool FileExists(const std::wstring& p);
bool DirExists(const std::wstring& p);
bool EnsureDir(const std::wstring& p);
void DeleteTree(const std::wstring& dir);
std::wstring ExeDir();
std::wstring FindOnPath(const wchar_t* exeName);
std::wstring QuoteArg(const std::wstring& a);

// ---- files ----
bool ReadFileBytes(const std::wstring& path, std::string& out);
bool WriteFileBytes(const std::wstring& path, const std::string& data);

// Decoded text file: UTF-8 (BOM optional), line endings normalized to '\n'.
struct TextFile {
    std::wstring text;
    bool bom = false;
    bool crlf = false;
};
bool LoadTextFile(const std::wstring& path, TextFile& out);
bool SaveTextFile(const std::wstring& path, const std::wstring& textLF, bool bom, bool crlf);
