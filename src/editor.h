#pragma once
#include "util.h"
#include <functional>
#include <map>

// LaTeX source editor built on Scintilla + Lexilla's LaTeX lexer:
// syntax colouring, folding, line numbers, issue markers / inline annotations,
// completion, snippets, Korean inline IME composition.
class Editor {
public:
    std::function<void()> onChange;        // text changed by the user
    std::function<void()> onCaretMove;
    std::function<void(bool modified)> onModifiedChanged;  // left / returned to the last saved state
    // Completion sources supplied by the application.
    struct DocSymbols {
        std::vector<std::wstring> definedCommands;  // \newcommand etc.: "name" or "name{#}{}" ('#' = caret)
        std::vector<std::wstring> commands;         // other commands used in the project
        std::vector<std::wstring> environments;  // used or defined environments
    };
    // Candidates for the argument of \command{...} (labels, cite keys, packages, files, fonts, ...).
    std::function<std::vector<std::wstring>(const std::wstring& command)> getArgumentItems;
    std::function<DocSymbols()> getDocumentSymbols;

    struct LineIssue {
        int type = 0;  // 0 error, 1 warning
        std::wstring message;
    };

    static bool Register(HINSTANCE inst);
    HWND Create(HWND parent, int id);
    HWND Hwnd() const { return m_hwnd; }
    HWND Sci() const { return m_sci; }

    // One Scintilla document per open tab keeps undo history separate.
    struct ViewState {
        intptr_t anchor = 0, caret = 0, firstLine = 0;
    };
    void* ShowDocument(void* doc, const std::wstring& textIfNew);  // creates the document when doc is null
    void ReleaseDocument(void* doc);
    void ShowEmpty();                                              // read-only blank document
    void MarkSaved();                                              // current document == file on disk
    ViewState GetViewState();
    void SetViewState(const ViewState& v);

    void SetText(const std::wstring& textLF);   // replaces the current document's text, resets undo
    std::wstring GetText();                     // '\n' line endings
    void SetReadOnly(bool ro);
    void Focus() { SetFocus(m_sci); }

    void JumpToLine(int line1, bool flash = true);
    void GetCaret(int& line1, int& col1);
    int LineCount();
    std::wstring SelectedText();

    void InsertTemplate(const std::wstring& tpl);  // "{SEL}" = selection, U+2038 = caret
    void Wrap(const std::wstring& before, const std::wstring& after);
    void ToggleComment();
    void ShowCompletion(bool explicitRequest);
    void FoldAll(bool expand);

    void SetIssues(const std::map<int, LineIssue>& lines);  // key: 1-based line
    void SetAnnotationsVisible(bool on);
    bool AnnotationsVisible() const { return m_annotations; }

    void Undo();
    void Redo();
    void Cut();
    void Copy();
    void Paste();
    void SelectAll();
    bool Find(const std::wstring& what, bool down, bool matchCase, bool wholeWord, bool regex, bool wrap = true);
    bool ReplaceCurrent(const std::wstring& what, const std::wstring& with, bool matchCase, bool wholeWord, bool regex);
    int ReplaceAll(const std::wstring& what, const std::wstring& with, bool matchCase, bool wholeWord, bool regex);

    void OnDpiChanged();

    struct Completion {
        std::wstring display, insert;
        int cursor = -1;   // caret offset (in characters) inside insert, -1 = end
        int kind = 0;      // 0 command, 1 \begin environment, 2 plain word, 3 \end environment
    };

private:

    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);
    void OnNotify(void* scn);
    intptr_t Call(unsigned msg, uintptr_t w = 0, intptr_t l = 0);

    void SetupStyles();
    void SetupDocument();
    void UpdateMargins();
    std::string Range(intptr_t a, intptr_t b);
    void ApplyIssues();
    void SetSearchTarget(intptr_t a, intptr_t b, bool matchCase, bool wholeWord, bool regex);
    void UpdateBraces();
    void AutoIndent();
    void UpdateCompletion(bool explicitRequest);
    void AcceptCompletion(int index);
    void ContextMenu(int x, int y);

    HWND m_hwnd = nullptr;
    HWND m_sci = nullptr;
    void* m_fn = nullptr;
    intptr_t m_ptr = 0;
    std::string m_face;
    bool m_settingText = false;
    bool m_annotations = true;
    std::map<int, LineIssue> m_issues;
    std::vector<Completion> m_items;
    intptr_t m_compFrom = 0;
};
