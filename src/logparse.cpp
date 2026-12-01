#include "logparse.h"
#include <regex>
#include <set>

static std::vector<std::wstring> SplitLines(const std::wstring& s) {
    std::vector<std::wstring> lines;
    size_t start = 0;
    while (start <= s.size()) {
        size_t e = s.find(L'\n', start);
        if (e == std::wstring::npos) e = s.size();
        std::wstring line = s.substr(start, e - start);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        lines.push_back(line);
        start = e + 1;
    }
    return lines;
}

std::vector<Issue> ParseLatexLog(const std::wstring& log, const std::wstring& mainDir) {
    static const std::wregex reFileLine(LR"(^((?:[A-Za-z]:)?[^:]*?\.[A-Za-z]+):(\d+): (.*)$)");
    static const std::wregex reBang(LR"(^! (.*)$)");
    static const std::wregex reLnum(LR"(^l\.(\d+))");
    static const std::wregex reWarn(LR"(^(?:LaTeX|Package|Class)(?: (\S+))? Warning: (.*)$)");
    static const std::wregex reInputLine(LR"(on input line (\d+))");
    static const std::wregex reBox(LR"(^(Overfull|Underfull) \\([hv])box \((.*?)\)(?: in paragraph| in alignment| detected)? at lines? (\d+))");
    static const std::wregex reMissing(LR"(^Missing character: There is no (.+?) in font (.+?)!?$)");
    static const std::wregex rePathToken(LR"(^(\./|[A-Za-z]:/|/)|\.\w{1,4}$)");

    std::vector<std::wstring> lines = SplitLines(log);
    std::vector<Issue> issues;
    std::vector<std::wstring> stack;  // file stack from "(file" ... ")"

    auto wsFile = [&](const std::wstring& p) -> std::wstring {
        if (StartsWith(p, L"./")) return NormJoinRel(mainDir, p);
        return std::wstring();
    };
    auto currentFile = [&]() -> std::wstring {
        for (size_t i = stack.size(); i-- > 0;) {
            std::wstring f = wsFile(stack[i]);
            if (!f.empty() && ExtOf(f) == L"tex") return f;
        }
        return std::wstring();
    };
    auto trackParens = [&](const std::wstring& line) {
        for (size_t i = 0; i < line.size(); i++) {
            wchar_t ch = line[i];
            if (ch == L'(') {
                size_t j = i + 1;
                while (j < line.size() && !iswspace(line[j]) && line[j] != L'(' && line[j] != L')' && line[j] != L'"') j++;
                std::wstring token = line.substr(i + 1, j - i - 1);
                stack.push_back(std::regex_search(token, rePathToken) ? token : std::wstring());
                i = j - 1;
            } else if (ch == L')') {
                if (!stack.empty()) stack.pop_back();
            }
        }
    };

    std::wsmatch m;
    for (size_t i = 0; i < lines.size(); i++) {
        const std::wstring& line = lines[i];

        if (std::regex_match(line, m, reFileLine)) {
            Issue it;
            it.type = IssueType::Error;
            std::wstring f = m[1].str();
            it.file = wsFile(f);
            if (it.file.empty() && !StartsWith(f, L"./")) it.file = f;
            it.line = _wtoi(m[2].str().c_str());
            it.message = m[3].str();
            for (size_t j = i + 1; j < lines.size() && j < i + 8; j++) {
                if (Trim(lines[j]).empty()) break;
                if (!it.detail.empty()) it.detail += L"\n";
                it.detail += lines[j];
                if (std::regex_search(lines[j], reLnum)) {
                    if (j + 1 < lines.size() && !Trim(lines[j + 1]).empty()) it.detail += L"\n" + lines[j + 1];
                    break;
                }
            }
            issues.push_back(it);
            continue;
        }
        if (std::regex_match(line, m, reBang)) {
            Issue it;
            it.type = IssueType::Error;
            it.bang = true;
            it.message = m[1].str();
            it.file = currentFile();
            for (size_t j = i + 1; j < lines.size() && j < i + 12; j++) {
                std::wsmatch lm;
                if (std::regex_search(lines[j], lm, reLnum)) { it.line = _wtoi(lm[1].str().c_str()); break; }
            }
            issues.push_back(it);
            continue;
        }
        if (std::regex_match(line, m, reWarn)) {
            std::wstring pkg = m[1].matched ? m[1].str() : std::wstring();
            std::wstring msg = m[2].str();
            size_t j = i + 1;
            if (!pkg.empty()) {
                std::wstring cont = L"(" + pkg + L")";
                while (j < lines.size() && StartsWith(lines[j], cont)) {
                    msg += L" " + Trim(lines[j].substr(cont.size()));
                    j++;
                }
            } else {
                while (j < lines.size() && j - i < 4 && !Trim(lines[j]).empty() && lines[j][0] != L'(' &&
                       lines[j][0] != L'!' && lines[j].find(L"Warning:") == std::wstring::npos &&
                       !EndsWith(msg, L".")) {
                    msg += L" " + Trim(lines[j]);
                    j++;
                }
            }
            Issue it;
            it.type = IssueType::Warning;
            it.file = currentFile();
            std::wsmatch lm;
            if (std::regex_search(msg, lm, reInputLine)) it.line = _wtoi(lm[1].str().c_str());
            it.message = (pkg.empty() ? L"" : L"[" + pkg + L"] ") + msg;
            issues.push_back(it);
            i = j - 1;
            continue;
        }
        if (std::regex_search(line, m, reBox)) {
            Issue it;
            it.type = IssueType::BadBox;
            it.file = currentFile();
            it.line = _wtoi(m[4].str().c_str());
            it.message = L"\\" + m[2].str() + L"box " + (m[1].str() == L"Overfull" ? L"넘침" : L"모자람") +
                         L" (" + m[3].str() + L")";
            issues.push_back(it);
            continue;
        }
        if (std::regex_match(line, m, reMissing)) {
            Issue it;
            it.type = IssueType::Warning;
            it.file = currentFile();
            it.message = L"글꼴 " + m[2].str() + L"에 \"" + m[1].str() + L"\" 글자가 없습니다";
            issues.push_back(it);
            continue;
        }
        if (std::regex_search(line, reLnum)) continue;
        trackParens(line);
    }

    // Drop follow-on noise ("Emergency stop" etc.) when real errors exist, and dedupe.
    bool hasReal = false;
    int errorCount = 0;
    for (auto& x : issues) {
        if (x.type == IssueType::Error) { errorCount++; if (!x.bang) hasReal = true; }
    }
    std::vector<Issue> out;
    std::set<std::wstring> seen;
    for (auto& x : issues) {
        if (x.bang && errorCount > 1 &&
            (hasReal || StartsWith(x.message, L"Emergency stop") || StartsWith(x.message, L"==> Fatal error")))
            continue;
        std::wstring key = Format(L"%d|%ls|%d|", (int)x.type, x.file.c_str(), x.line) + x.message;
        if (!seen.insert(key).second) continue;
        out.push_back(x);
    }
    return out;
}
