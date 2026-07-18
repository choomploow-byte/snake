#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "version/VersionGenerated.h"

#define IDR_SNAKE_PAYLOAD 201

#define IDC_INSTALL_DIR 1001
#define IDC_BROWSE 1002
#define IDC_PATH 1003
#define IDC_ASSOC 1004
#define IDC_VSCODE 1005
#define IDC_DESKTOP 1006
#define IDC_IDE 1007
#define IDC_DOCS 1008
#define IDC_STATUS 1009
#define IDC_BACK 1010
#define IDC_NEXT 1011
#define IDC_CANCEL 1012

namespace {

enum class Page { Welcome, Options, Progress, Complete };

struct Options {
    std::filesystem::path installDir;
    bool addPath = true;
    bool associate = true;
    bool installVsCode = true;
    bool desktopShortcut = true;
    bool installIde = true;
    bool installDocs = true;
};

HINSTANCE g_instance = nullptr;
HWND g_window = nullptr;
Page g_page = Page::Welcome;
Options g_options;
std::wstring g_status;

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

std::filesystem::path localAppData() {
    PWSTR path = nullptr;
    SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path);
    std::filesystem::path result(path ? path : L"");
    CoTaskMemFree(path);
    return result;
}

std::filesystem::path appData() {
    PWSTR path = nullptr;
    SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &path);
    std::filesystem::path result(path ? path : L"");
    CoTaskMemFree(path);
    return result;
}

std::filesystem::path desktopPath() {
    PWSTR path = nullptr;
    SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &path);
    std::filesystem::path result(path ? path : L"");
    CoTaskMemFree(path);
    return result;
}

std::filesystem::path defaultInstallDir() {
    return localAppData() / "Programs" / "Snake";
}

void setStatus(const std::wstring& text) {
    g_status = text;
    HWND status = GetDlgItem(g_window, IDC_STATUS);
    if (status) SetWindowTextW(status, g_status.c_str());
}

void deleteChildren(HWND hwnd) {
    HWND child = GetWindow(hwnd, GW_CHILD);
    while (child) {
        HWND next = GetWindow(child, GW_HWNDNEXT);
        DestroyWindow(child);
        child = next;
    }
}

HWND label(const wchar_t* text, int x, int y, int w, int h) {
    return CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, w, h, g_window, nullptr, g_instance, nullptr);
}

HWND button(const wchar_t* text, int id, int x, int y, int w, int h) {
    return CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x, y, w, h, g_window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_instance, nullptr);
}

HWND check(const wchar_t* text, int id, bool checked, int x, int y, int w, int h) {
    HWND hwnd = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, x, y, w, h, g_window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_instance, nullptr);
    SendMessageW(hwnd, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
    return hwnd;
}

bool checked(int id) {
    return SendMessageW(GetDlgItem(g_window, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
}

std::wstring editText(int id) {
    HWND edit = GetDlgItem(g_window, id);
    int length = GetWindowTextLengthW(edit);
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(edit, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

std::wstring quoteWide(const std::filesystem::path& path) {
    return std::wstring(L"\"") + path.wstring() + L"\"";
}

void navButtons(bool back, const wchar_t* nextText) {
    button(L"Back", IDC_BACK, 360, 330, 90, 28);
    EnableWindow(GetDlgItem(g_window, IDC_BACK), back);
    button(nextText, IDC_NEXT, 456, 330, 90, 28);
    button(L"Cancel", IDC_CANCEL, 552, 330, 90, 28);
}

void renderPage() {
    deleteChildren(g_window);
    if (g_page == Page::Welcome) {
        label(L"Welcome to the Snake Setup Wizard", 24, 24, 600, 32);
        const std::wstring version = L"Version " + widen(SNAKE_VERSION_STRING) + L" for Windows x64";
        label(version.c_str(), 24, 54, 600, 22);
        label(L"This will install the Snake interpreter, Snake IDE, offline documentation, examples, icons, and editor support for your Windows user account.", 24, 82, 620, 60);
        label(L"After installation, SNK will work in cmd and PowerShell from any directory.", 24, 148, 620, 32);
        navButtons(false, L"Next");
    } else if (g_page == Page::Options) {
        label(L"Choose Installation Options", 24, 20, 500, 28);
        label(L"Install directory:", 24, 62, 120, 22);
        CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_options.installDir.wstring().c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                        144, 58, 390, 24, g_window, reinterpret_cast<HMENU>(IDC_INSTALL_DIR), g_instance, nullptr);
        button(L"Browse", IDC_BROWSE, 542, 57, 82, 26);
        check(L"Add Snake to PATH for cmd and PowerShell", IDC_PATH, g_options.addPath, 48, 102, 360, 24);
        check(L"Associate .snk files with Snake IDE and right-click Snake actions", IDC_ASSOC, g_options.associate, 48, 132, 520, 24);
        check(L"Install Snake IDE", IDC_IDE, g_options.installIde, 48, 162, 220, 24);
        check(L"Install offline documentation", IDC_DOCS, g_options.installDocs, 48, 192, 260, 24);
        check(L"Install VS Code extension if VS Code is available", IDC_VSCODE, g_options.installVsCode, 48, 222, 380, 24);
        check(L"Create desktop shortcut", IDC_DESKTOP, g_options.desktopShortcut, 48, 252, 240, 24);
        navButtons(true, L"Install");
    } else if (g_page == Page::Progress) {
        label(L"Installing Snake", 24, 24, 500, 28);
        CreateWindowW(L"STATIC", g_status.c_str(), WS_CHILD | WS_VISIBLE, 24, 72, 610, 200, g_window, reinterpret_cast<HMENU>(IDC_STATUS), g_instance, nullptr);
        navButtons(false, L"Working...");
        EnableWindow(GetDlgItem(g_window, IDC_NEXT), FALSE);
        EnableWindow(GetDlgItem(g_window, IDC_CANCEL), FALSE);
    } else {
        label(L"Snake installation is complete", 24, 24, 500, 28);
        label(L"Open a new cmd or PowerShell window and run:", 24, 76, 520, 24);
        label(L"SNK --version", 48, 108, 520, 24);
        label(L"SNK run examples\\hello.snk", 48, 138, 520, 24);
        button(L"Launch Snake IDE", 2001, 48, 190, 180, 30);
        button(L"Open Documentation", 2002, 240, 190, 180, 30);
        button(L"Finish", IDC_CANCEL, 552, 330, 90, 28);
    }
}

void extractPayload(const std::filesystem::path& zipPath) {
    HRSRC res = FindResourceW(g_instance, MAKEINTRESOURCEW(IDR_SNAKE_PAYLOAD), RT_RCDATA);
    if (!res) throw std::runtime_error("Installer payload resource is missing.");
    HGLOBAL loaded = LoadResource(g_instance, res);
    DWORD size = SizeofResource(g_instance, res);
    void* data = LockResource(loaded);
    std::ofstream out(zipPath, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char*>(data), size);
}

void runProcess(const std::wstring& command, bool requireSuccess = true) {
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    std::wstring mutableCommand = command;
    if (!CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        throw std::runtime_error("Could not start helper process.");
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (requireSuccess && exitCode != 0) throw std::runtime_error("Helper process failed.");
}

void expandZip(const std::filesystem::path& zip, const std::filesystem::path& destination) {
    std::filesystem::create_directories(destination);
    std::wstring command = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \"Expand-Archive -LiteralPath '";
    command += zip.wstring();
    command += L"' -DestinationPath '";
    command += destination.wstring();
    command += L"' -Force\"";
    runProcess(command);
}

void copyPayload(const std::filesystem::path& stage, const std::filesystem::path& installDir) {
    std::filesystem::create_directories(installDir);
    try {
        for (const auto& entry : std::filesystem::directory_iterator(stage)) {
            std::filesystem::copy(entry.path(), installDir / entry.path().filename(),
                                  std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
        }
    } catch (const std::filesystem::filesystem_error&) {
        throw std::runtime_error(
            "Snake could not replace one or more installed files. Close Snake IDE, SNK, and any older setup "
            "windows, then run the installer again.");
    }
    std::error_code ec;
    const auto installedSetup = installDir / "SnakeSetup.exe";
    if (!std::filesystem::equivalent(modulePath(), installedSetup, ec)) {
        ec.clear();
        std::filesystem::copy_file(modulePath(), installedSetup, std::filesystem::copy_options::overwrite_existing, ec);
    }
}

void setUserEnvironmentPath(const std::filesystem::path& installDir, bool add) {
    HKEY key = nullptr;
    RegCreateKeyExW(HKEY_CURRENT_USER, L"Environment", 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &key, nullptr);
    wchar_t buffer[32767]{};
    DWORD size = sizeof(buffer);
    DWORD type = REG_EXPAND_SZ;
    std::wstring current;
    if (RegQueryValueExW(key, L"Path", nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size) == ERROR_SUCCESS) {
        current = buffer;
    }
    std::wstring install = installDir.wstring();
    std::wstring normalized = L";" + current + L";";
    bool contains = normalized.find(L";" + install + L";") != std::wstring::npos;
    if (add && !contains) {
        if (!current.empty() && current.back() != L';') current += L";";
        current += install;
    } else if (!add && contains) {
        std::wstring result;
        std::size_t start = 0;
        while (start <= current.size()) {
            std::size_t end = current.find(L';', start);
            std::wstring part = current.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
            if (_wcsicmp(part.c_str(), install.c_str()) != 0 && !part.empty()) {
                if (!result.empty()) result += L";";
                result += part;
            }
            if (end == std::wstring::npos) break;
            start = end + 1;
        }
        current = result;
    }
    RegSetValueExW(key, L"Path", 0, REG_EXPAND_SZ, reinterpret_cast<const BYTE*>(current.c_str()), static_cast<DWORD>((current.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, 3000, nullptr);
}

void setDefaultValue(HKEY root, const std::wstring& subkey, const std::wstring& value) {
    HKEY key = nullptr;
    RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
    RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

void associateSnk(const std::filesystem::path& installDir) {
    const auto ide = installDir / "SnakeIDE.exe";
    const auto snk = installDir / "SNK.exe";
    const auto icon = installDir / "assets" / "icons" / "snake.ico";
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\.snk", L"SnakeFile");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile", L"Snake Source File");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\DefaultIcon", quoteWide(icon) + L",0");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\open\\command", quoteWide(ide) + L" \"%1\"");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\RunWithSnake", L"Run with Snake");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\RunWithSnake\\command", quoteWide(snk) + L" run --pause-on-exit \"%1\"");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\DebugWithSnake", L"Debug with Snake");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\DebugWithSnake\\command", quoteWide(ide) + L" --debug \"%1\"");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\CheckWithSnake", L"Check with Snake");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\CheckWithSnake\\command", quoteWide(snk) + L" check --pause-on-exit \"%1\"");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\FormatWithSnake", L"Format with Snake");
    setDefaultValue(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile\\shell\\FormatWithSnake\\command", quoteWide(snk) + L" format \"%1\"");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

bool createShortcut(const std::filesystem::path& linkPath, const std::filesystem::path& target, const std::wstring& args, const std::filesystem::path& icon = {}) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&link)))) return false;
    link->SetPath(target.wstring().c_str());
    if (!args.empty()) link->SetArguments(args.c_str());
    link->SetWorkingDirectory(target.parent_path().wstring().c_str());
    if (!icon.empty()) link->SetIconLocation(icon.wstring().c_str(), 0);
    IPersistFile* file = nullptr;
    bool ok = false;
    if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file)))) {
        std::filesystem::create_directories(linkPath.parent_path());
        ok = SUCCEEDED(file->Save(linkPath.wstring().c_str(), TRUE));
        file->Release();
    }
    link->Release();
    CoUninitialize();
    return ok;
}

void createShortcuts(const std::filesystem::path& installDir, bool desktop) {
    auto start = appData() / "Microsoft" / "Windows" / "Start Menu" / "Programs" / "Snake";
    auto icon = installDir / "assets" / "icons" / "snake.ico";
    createShortcut(start / "Snake IDE.lnk", installDir / "SnakeIDE.exe", L"", icon);
    createShortcut(start / "Snake Documentation.lnk", installDir / "SNK.exe", L"documentation", icon);
    createShortcut(start / "Snake Examples.lnk", std::filesystem::path(L"C:\\Windows\\explorer.exe"), quoteWide(installDir / "examples"), icon);
    createShortcut(start / "Snake Command Prompt.lnk", std::filesystem::path(L"C:\\Windows\\System32\\cmd.exe"), std::wstring(L"/K \"set PATH=") + installDir.wstring() + L";%PATH% && cd /d %USERPROFILE%\"", icon);
    createShortcut(start / "Update Snake.lnk", installDir / "SNK.exe", L"--update newest", icon);
    createShortcut(start / "Uninstall Snake.lnk", installDir / "SnakeSetup.exe", L"--uninstall", icon);
    if (desktop) createShortcut(desktopPath() / "Snake IDE.lnk", installDir / "SnakeIDE.exe", L"", icon);
}

std::filesystem::path findCodeCommand() {
    std::vector<std::filesystem::path> candidates = {
        L"code.cmd",
        localAppData() / "Programs" / "Microsoft VS Code" / "bin" / "code.cmd"
    };
    for (const auto& candidate : candidates) {
        if (candidate.is_absolute() && std::filesystem::exists(candidate)) return candidate;
    }
    return L"code.cmd";
}

void installVsCodeExtension(const std::filesystem::path& installDir) {
    std::filesystem::path vsix;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(installDir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const auto name = entry.path().filename().wstring();
        if (name.starts_with(L"Snake-Language-Support-") && entry.path().extension() == L".vsix") {
            vsix = entry.path();
            break;
        }
    }
    if (vsix.empty() || !std::filesystem::exists(vsix)) return;
    const auto code = findCodeCommand();
    const std::wstring prefix = std::wstring(L"cmd.exe /d /s /c \"\"") + code.wstring() + L"\" ";
    runProcess(prefix + L"--uninstall-extension snake.snake-language\"", false);
    std::wstring command = prefix + L"--install-extension " + quoteWide(vsix) + L" --force\"";
    runProcess(command);
}

void removeBundledVsixFiles(const std::filesystem::path& installDir) {
    std::error_code ec;
    if (!std::filesystem::exists(installDir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(installDir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const auto name = entry.path().filename().wstring();
        if (name.starts_with(L"Snake-Language-Support-") && entry.path().extension() == L".vsix") {
            std::filesystem::remove(entry.path(), ec);
        }
    }
}

void installNow() {
    setStatus(L"Extracting bundled Snake files...");
    auto temp = std::filesystem::temp_directory_path() /
                (std::wstring(L"SnakeSetup-") + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::remove_all(temp);
    std::filesystem::create_directories(temp);
    auto zip = temp / "payload.zip";
    auto stage = temp / "payload";
    extractPayload(zip);
    expandZip(zip, stage);

    setStatus(L"Copying files...");
    removeBundledVsixFiles(g_options.installDir);
    copyPayload(stage, g_options.installDir);

    const auto installedRuntime = g_options.installDir / "SNK.exe";
    if (!std::filesystem::is_regular_file(installedRuntime)) {
        throw std::runtime_error("The installed Snake runtime is missing after payload extraction.");
    }
    setStatus(L"Verifying the installed Snake command...");
    runProcess(quoteWide(installedRuntime) + L" --version");

    std::error_code cleanupError;
    std::filesystem::remove(g_options.installDir / "updater" / "latest-windows-x64.metadata", cleanupError);

    if (!g_options.installIde) {
        std::error_code ec;
        std::filesystem::remove(g_options.installDir / "SnakeIDE.exe", ec);
    }
    if (!g_options.installDocs) {
        std::error_code ec;
        std::filesystem::remove_all(g_options.installDir / "docs", ec);
    }

    if (g_options.addPath) {
        setStatus(L"Adding Snake to your user PATH...");
        setUserEnvironmentPath(g_options.installDir, true);
    }
    if (g_options.associate) {
        setStatus(L"Registering .snk files...");
        associateSnk(g_options.installDir);
    }

    setStatus(L"Creating shortcuts...");
    createShortcuts(g_options.installDir, g_options.desktopShortcut);

    if (g_options.installVsCode) {
        setStatus(L"Installing VS Code extension when VS Code is available...");
        try { installVsCodeExtension(g_options.installDir); } catch (...) {}
    }

    setStatus(L"Installation complete.");
    std::filesystem::remove_all(temp);
}

void uninstallNow() {
    auto installDir = defaultInstallDir();
    setUserEnvironmentPath(installDir, false);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\.snk");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\SnakeFile");
    std::filesystem::remove_all(appData() / "Microsoft" / "Windows" / "Start Menu" / "Programs" / "Snake");
    std::filesystem::remove(desktopPath() / "Snake IDE.lnk");
    std::wstring command = std::wstring(L"cmd.exe /c timeout /t 1 >nul & rmdir /s /q ") + quoteWide(installDir);
    STARTUPINFOW startup{ sizeof(startup) };
    PROCESS_INFORMATION process{};
    CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
    if (process.hProcess) CloseHandle(process.hProcess);
    if (process.hThread) CloseHandle(process.hThread);
}

void collectOptions() {
    g_options.installDir = editText(IDC_INSTALL_DIR);
    g_options.addPath = checked(IDC_PATH);
    g_options.associate = checked(IDC_ASSOC);
    g_options.installVsCode = checked(IDC_VSCODE);
    g_options.desktopShortcut = checked(IDC_DESKTOP);
    g_options.installIde = checked(IDC_IDE);
    g_options.installDocs = checked(IDC_DOCS);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CREATE:
        g_window = hwnd;
        g_options.installDir = defaultInstallDir();
        renderPage();
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case IDC_CANCEL:
            DestroyWindow(hwnd);
            return 0;
        case IDC_BACK:
            if (g_page == Page::Options) g_page = Page::Welcome;
            renderPage();
            return 0;
        case IDC_NEXT:
            if (g_page == Page::Welcome) {
                g_page = Page::Options;
                renderPage();
            } else if (g_page == Page::Options) {
                collectOptions();
                g_page = Page::Progress;
                renderPage();
                try {
                    installNow();
                    g_page = Page::Complete;
                    renderPage();
                } catch (const std::exception& error) {
                    MessageBoxW(hwnd, widen(error.what()).c_str(), L"Snake Setup Failed", MB_OK | MB_ICONERROR);
                    g_page = Page::Options;
                    renderPage();
                }
            }
            return 0;
        case IDC_BROWSE: {
            BROWSEINFOW browse{};
            browse.hwndOwner = hwnd;
            browse.lpszTitle = L"Choose Snake installation folder";
            LPITEMIDLIST item = SHBrowseForFolderW(&browse);
            if (item) {
                wchar_t path[MAX_PATH]{};
                SHGetPathFromIDListW(item, path);
                SetWindowTextW(GetDlgItem(hwnd, IDC_INSTALL_DIR), path);
                CoTaskMemFree(item);
            }
            return 0;
        }
        case 2001:
            ShellExecuteW(hwnd, L"open", (g_options.installDir / "SnakeIDE.exe").wstring().c_str(), nullptr, g_options.installDir.wstring().c_str(), SW_SHOWNORMAL);
            return 0;
        case 2002:
            ShellExecuteW(hwnd, L"open", (g_options.installDir / "SNK.exe").wstring().c_str(), L"documentation", g_options.installDir.wstring().c_str(), SW_SHOWNORMAL);
            return 0;
        default:
            return 0;
        }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    g_instance = instance;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg == L"--uninstall") {
            if (MessageBoxW(nullptr, L"Uninstall Snake for this Windows user?", L"Snake Uninstall", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                uninstallNow();
                MessageBoxW(nullptr, L"Snake was uninstalled. Some files may disappear after this window closes.", L"Snake Uninstall", MB_OK);
            }
            LocalFree(argv);
            return 0;
        }
        if (arg == L"--verify" || arg == L"--verify-payload") {
            const auto temp = std::filesystem::temp_directory_path() /
                              (std::wstring(L"SnakeSetupVerify-") + std::to_wstring(GetCurrentProcessId()) + L".zip");
            try {
                extractPayload(temp);
                const bool valid = std::filesystem::is_regular_file(temp) && std::filesystem::file_size(temp) > 1024;
                std::filesystem::remove(temp);
                LocalFree(argv);
                return valid ? 0 : 1;
            } catch (...) {
                std::error_code ec;
                std::filesystem::remove(temp, ec);
                LocalFree(argv);
                return 1;
            }
        }
        if (arg == L"/silent" || arg == L"--silent") {
            g_options.installDir = defaultInstallDir();
            try {
                installNow();
                return 0;
            } catch (const std::exception& error) {
                std::ofstream log(std::filesystem::temp_directory_path() / "SnakeSetup-error.log", std::ios::app);
                log << error.what() << "\n";
                return 1;
            }
        }
    }
    if (argv) LocalFree(argv);

    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"SnakeSetupWindow";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(instance, MAKEINTRESOURCE(101));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"Snake Setup could not register its window class.", L"Snake Setup Failed", MB_OK | MB_ICONERROR);
        return 1;
    }

    HWND hwnd = CreateWindowExW(0, L"SnakeSetupWindow", L"Snake Setup Wizard", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                CW_USEDEFAULT, CW_USEDEFAULT, 690, 430, nullptr, nullptr, instance, nullptr);
    if (!hwnd) {
        const std::wstring message = L"Snake Setup could not create its window. Windows error " +
                                     std::to_wstring(GetLastError()) + L".";
        MessageBoxW(nullptr, message.c_str(), L"Snake Setup Failed", MB_OK | MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, show == SW_HIDE ? SW_SHOWNORMAL : show);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
