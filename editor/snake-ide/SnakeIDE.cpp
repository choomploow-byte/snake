#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "version/VersionGenerated.h"

#define SNAKE_WIDEN2(value) L##value
#define SNAKE_WIDEN(value) SNAKE_WIDEN2(value)

#define ID_FILE_NEW 1001
#define ID_FILE_OPEN 1002
#define ID_FILE_SAVE 1003
#define ID_FILE_SAVE_AS 1004
#define ID_FILE_EXIT 1005
#define ID_RUN_RUN 2001
#define ID_RUN_CHECK 2002
#define ID_RUN_FORMAT 2003
#define ID_HELP_DOCS 3001
#define ID_HELP_ABOUT 3002

namespace {

HWND g_editor = nullptr;
HWND g_output = nullptr;
std::filesystem::path g_currentFile;
std::filesystem::path g_exeDir;
HFONT g_monoFont = nullptr;

std::wstring widen(const std::string& value) {
    if (value.empty()) return L"";
    int needed = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, result.data(), needed);
    if (!result.empty() && result.back() == L'\0') result.pop_back();
    return result;
}

std::string narrow(const std::wstring& value) {
    if (value.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, result.data(), needed, nullptr, nullptr);
    if (!result.empty() && result.back() == '\0') result.pop_back();
    return result;
}

std::filesystem::path modulePath() {
    std::wstring buffer(MAX_PATH, L'\0');
    DWORD size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    while (size == buffer.size()) {
        buffer.resize(buffer.size() * 2);
        size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    }
    buffer.resize(size);
    return std::filesystem::path(buffer);
}

std::string getWindowTextUtf8(HWND hwnd) {
    int length = GetWindowTextLengthW(hwnd);
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(hwnd, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return narrow(text);
}

void setWindowTextUtf8(HWND hwnd, const std::string& text) {
    SetWindowTextW(hwnd, widen(text).c_str());
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void writeFile(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

std::filesystem::path chooseFile(HWND owner, bool save) {
    wchar_t fileName[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Snake Files (*.snk)\0*.snk\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileName;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    ofn.lpstrDefExt = L"snk";
    BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    return ok ? std::filesystem::path(fileName) : std::filesystem::path{};
}

void updateTitle(HWND hwnd) {
    std::wstring title = L"Snake IDE";
    if (!g_currentFile.empty()) {
        title += L" - ";
        title += g_currentFile.filename().wstring();
    }
    SetWindowTextW(hwnd, title.c_str());
}

bool saveCurrent(HWND hwnd, bool saveAs) {
    if (g_currentFile.empty() || saveAs) {
        auto selected = chooseFile(hwnd, true);
        if (selected.empty()) return false;
        g_currentFile = selected;
    }
    writeFile(g_currentFile, getWindowTextUtf8(g_editor));
    updateTitle(hwnd);
    return true;
}

void openFile(HWND hwnd, const std::filesystem::path& path) {
    if (path.empty()) return;
    g_currentFile = path;
    setWindowTextUtf8(g_editor, readFile(path));
    setWindowTextUtf8(g_output, "Opened " + path.string() + "\r\n");
    updateTitle(hwnd);
}

std::string quote(const std::filesystem::path& path) {
    return "\"" + path.string() + "\"";
}

std::wstring quoteWide(const std::filesystem::path& path) {
    return std::wstring(L"\"") + path.wstring() + L"\"";
}

std::string runAndCapture(const std::wstring& commandLine, const std::filesystem::path& workingDir) {
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    CreatePipe(&readPipe, &writePipe, &security, 0);
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION process{};
    std::wstring mutableCommand = commandLine;
    BOOL ok = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                             nullptr, workingDir.empty() ? nullptr : workingDir.wstring().c_str(), &startup, &process);
    CloseHandle(writePipe);
    if (!ok) {
        CloseHandle(readPipe);
        return "Could not start SNK.exe.\r\n";
    }

    std::string output;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
        output.append(buffer, buffer + read);
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    CloseHandle(readPipe);
    output += "\r\n[exit code " + std::to_string(exitCode) + "]\r\n";
    return output;
}

void runSnk(HWND hwnd, const std::string& command) {
    if (!saveCurrent(hwnd, false)) return;
    const auto snk = g_exeDir / "SNK.exe";
    std::wstring cmd = quoteWide(snk) + L" " + widen(command) + L" " + quoteWide(g_currentFile);
    setWindowTextUtf8(g_output, "Running: " + narrow(cmd) + "\r\n\r\n");
    const std::string output = runAndCapture(cmd, g_currentFile.parent_path());
    setWindowTextUtf8(g_output, output);
    if (command == "format") {
        openFile(hwnd, g_currentFile);
    }
}

void createMenus(HWND hwnd) {
    HMENU menu = CreateMenu();
    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, ID_FILE_NEW, L"New");
    AppendMenuW(file, MF_STRING, ID_FILE_OPEN, L"Open...");
    AppendMenuW(file, MF_STRING, ID_FILE_SAVE, L"Save");
    AppendMenuW(file, MF_STRING, ID_FILE_SAVE_AS, L"Save As...");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, ID_FILE_EXIT, L"Exit");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"File");

    HMENU run = CreatePopupMenu();
    AppendMenuW(run, MF_STRING, ID_RUN_RUN, L"Run");
    AppendMenuW(run, MF_STRING, ID_RUN_CHECK, L"Check");
    AppendMenuW(run, MF_STRING, ID_RUN_FORMAT, L"Format");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(run), L"Run");

    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, ID_HELP_DOCS, L"Documentation");
    AppendMenuW(help, MF_STRING, ID_HELP_ABOUT, L"About");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help), L"Help");

    SetMenu(hwnd, menu);
}

void layout(HWND hwnd) {
    RECT rect{};
    GetClientRect(hwnd, &rect);
    int width = rect.right - rect.left;
    int height = rect.bottom - rect.top;
    int outputHeight = std::max(130, height / 4);
    MoveWindow(g_editor, 0, 0, width, height - outputHeight, TRUE);
    MoveWindow(g_output, 0, height - outputHeight, width, outputHeight, TRUE);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CREATE: {
        createMenus(hwnd);
        g_monoFont = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH, L"Cascadia Mono");
        g_editor = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
                                   ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN,
                                   0, 0, 100, 100, hwnd, nullptr, nullptr, nullptr);
        g_output = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                   ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                                   0, 0, 100, 100, hwnd, nullptr, nullptr, nullptr);
        SendMessageW(g_editor, WM_SETFONT, reinterpret_cast<WPARAM>(g_monoFont), TRUE);
        SendMessageW(g_output, WM_SETFONT, reinterpret_cast<WPARAM>(g_monoFont), TRUE);
        updateTitle(hwnd);
        return 0;
    }
    case WM_SIZE:
        layout(hwnd);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case ID_FILE_NEW:
            g_currentFile.clear();
            SetWindowTextW(g_editor, L"console.print(\"hello\")\r\n");
            SetWindowTextW(g_output, L"New Snake file\r\n");
            updateTitle(hwnd);
            return 0;
        case ID_FILE_OPEN:
            openFile(hwnd, chooseFile(hwnd, false));
            return 0;
        case ID_FILE_SAVE:
            saveCurrent(hwnd, false);
            return 0;
        case ID_FILE_SAVE_AS:
            saveCurrent(hwnd, true);
            return 0;
        case ID_RUN_RUN:
            runSnk(hwnd, "run");
            return 0;
        case ID_RUN_CHECK:
            runSnk(hwnd, "check");
            return 0;
        case ID_RUN_FORMAT:
            runSnk(hwnd, "format");
            return 0;
        case ID_HELP_DOCS:
            ShellExecuteW(hwnd, L"open", (g_exeDir / "SNK.exe").wstring().c_str(), L"documentation", g_exeDir.wstring().c_str(), SW_SHOWNORMAL);
            return 0;
        case ID_HELP_ABOUT:
            MessageBoxW(hwnd, L"Snake IDE " SNAKE_WIDEN(SNAKE_VERSION_STRING) L"\nUses the installed SNK.exe interpreter.", L"About Snake IDE", MB_OK | MB_ICONINFORMATION);
            return 0;
        case ID_FILE_EXIT:
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
        }
        break;
    case WM_DESTROY:
        if (g_monoFont) DeleteObject(g_monoFont);
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int show) {
    g_exeDir = modulePath().parent_path();

    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"SnakeIDEWindow";
    wc.hCursor = LoadCursor(nullptr, IDC_IBEAM);
    wc.hIcon = LoadIcon(instance, MAKEINTRESOURCE(101));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(0, L"SnakeIDEWindow", L"Snake IDE", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1100, 760,
                                nullptr, nullptr, instance, nullptr);
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1) {
        for (int i = 1; i < argc; ++i) {
            std::wstring arg = argv[i];
            if (!arg.starts_with(L"--")) {
                openFile(hwnd, std::filesystem::path(arg));
                break;
            }
        }
        LocalFree(argv);
    } else {
        SetWindowTextW(g_editor, L"console.print(\"hello\")\r\n");
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    (void)commandLine;
    return static_cast<int>(msg.wParam);
}
