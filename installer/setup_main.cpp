// PatternStudio PDS v1.0 — Lightweight Self-Contained Windows Installer Stub
// Pure Win32 C++20 (zero external DLL dependencies; extracts appended payload.zip via tar.exe)
// Trailer format (last 24 bytes): [8B magic "PDSINST1"][8B uint64 payloadOffset][8B uint64 payloadSize]
// Supports GUI wizard and silent mode: /S [/D=<installDir>]

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <objbase.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

namespace {

constexpr char kMagic[8] = {'P', 'D', 'S', 'I', 'N', 'S', 'T', '1'};
constexpr wchar_t kAppName[] = L"PatternStudio PDS";
constexpr wchar_t kAppVersion[] = L"1.0.0";
constexpr wchar_t kPublisher[] = L"PatternStudio";
constexpr wchar_t kExeName[] = L"PatternStudio.exe";
constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PatternStudioPDS";

enum CtrlId {
    IDC_PATH_EDIT = 101,
    IDC_BROWSE_BTN = 102,
    IDC_CHK_DESKTOP = 103,
    IDC_CHK_STARTMENU = 104,
    IDC_CHK_LAUNCH = 105,
    IDC_PROGRESS = 106,
    IDC_STATUS = 107,
    IDC_INSTALL_BTN = 108,
    IDC_CANCEL_BTN = 109,
};

struct InstallOptions {
    std::wstring targetDir;
    bool createDesktop = true;
    bool createStartMenu = true;
    bool launchAfter = false;
    bool silent = false;
};

struct UiState {
    HWND hwnd = nullptr;
    HWND pathEdit = nullptr;
    HWND browseBtn = nullptr;
    HWND chkDesktop = nullptr;
    HWND chkStart = nullptr;
    HWND chkLaunch = nullptr;
    HWND progress = nullptr;
    HWND status = nullptr;
    HWND installBtn = nullptr;
    HWND cancelBtn = nullptr;
    HFONT titleFont = nullptr;
    HFONT bodyFont = nullptr;
    HBRUSH bgBrush = nullptr;
    bool installing = false;
    bool done = false;
    InstallOptions opts;
};

constexpr UINT WM_INSTALL_STATUS = WM_APP + 1;
constexpr UINT WM_INSTALL_DONE = WM_APP + 2;

std::wstring defaultInstallDir() {
    wchar_t buf[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf))) {
        return std::wstring(buf) + L"\\PatternStudio PDS";
    }
    return L"C:\\PatternStudio PDS";
}

std::wstring getSelfPath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

bool ensureDirRecursive(const std::wstring& dir) {
    if (dir.empty()) return false;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return true;
    int rc = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return rc == ERROR_SUCCESS || rc == ERROR_ALREADY_EXISTS || rc == ERROR_FILE_EXISTS;
}

std::wstring joinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (a.back() == L'\\' || a.back() == L'/') return a + b;
    return a + L"\\" + b;
}

void setStatus(UiState* st, const wchar_t* text, int pct) {
    if (!st || !st->hwnd) return;
    if (st->progress) SendMessageW(st->progress, PBM_SETPOS, pct, 0);
    if (st->status) SetWindowTextW(st->status, text);
}

bool extractPayloadToZip(const std::wstring& selfPath, const std::wstring& zipPath, std::wstring& err) {
    HANDLE hf = CreateFileW(selfPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) {
        err = L"无法打开安装程序自身读取数据包。";
        return false;
    }

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(hf, &fileSize) || fileSize.QuadPart < 24) {
        CloseHandle(hf);
        err = L"安装程序文件已损坏（体积过小）。";
        return false;
    }

    LARGE_INTEGER seekPos{};
    seekPos.QuadPart = fileSize.QuadPart - 24;
    if (!SetFilePointerEx(hf, seekPos, nullptr, FILE_BEGIN)) {
        CloseHandle(hf);
        err = L"定位安装包尾标失败。";
        return false;
    }

    unsigned char footer[24] = {};
    DWORD readBytes = 0;
    if (!ReadFile(hf, footer, 24, &readBytes, nullptr) || readBytes != 24) {
        CloseHandle(hf);
        err = L"读取安装包尾标失败。";
        return false;
    }

    if (std::memcmp(footer, kMagic, 8) != 0) {
        CloseHandle(hf);
        err = L"安装程序未包含有效的载荷尾标 (PDSINST1)。";
        return false;
    }

    uint64_t payloadOffset = 0;
    uint64_t payloadSize = 0;
    std::memcpy(&payloadOffset, footer + 8, 8);
    std::memcpy(&payloadSize, footer + 16, 8);
    if (payloadOffset + payloadSize + 24 != static_cast<uint64_t>(fileSize.QuadPart) || payloadSize == 0) {
        CloseHandle(hf);
        err = L"安装包载荷偏移或大小校验失败。";
        return false;
    }

    seekPos.QuadPart = static_cast<LONGLONG>(payloadOffset);
    if (!SetFilePointerEx(hf, seekPos, nullptr, FILE_BEGIN)) {
        CloseHandle(hf);
        err = L"定位载荷起始位置失败。";
        return false;
    }

    HANDLE hz = CreateFileW(zipPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hz == INVALID_HANDLE_VALUE) {
        CloseHandle(hf);
        err = L"无法创建临时解压文件。";
        return false;
    }

    std::vector<unsigned char> buf(1024 * 1024);
    uint64_t remaining = payloadSize;
    while (remaining > 0) {
        DWORD toRead = static_cast<DWORD>(remaining < buf.size() ? remaining : buf.size());
        DWORD got = 0;
        if (!ReadFile(hf, buf.data(), toRead, &got, nullptr) || got == 0) {
            CloseHandle(hz);
            CloseHandle(hf);
            DeleteFileW(zipPath.c_str());
            err = L"读取载荷数据中断。";
            return false;
        }
        DWORD written = 0;
        if (!WriteFile(hz, buf.data(), got, &written, nullptr) || written != got) {
            CloseHandle(hz);
            CloseHandle(hf);
            DeleteFileW(zipPath.c_str());
            err = L"写入临时解压文件失败，请检查磁盘空间。";
            return false;
        }
        remaining -= got;
    }

    CloseHandle(hz);
    CloseHandle(hf);
    return true;
}

bool runTarExtract(const std::wstring& zipPath, const std::wstring& targetDir, std::wstring& err) {
    wchar_t sysDir[MAX_PATH] = {};
    GetSystemDirectoryW(sysDir, MAX_PATH);
    std::wstring tarExe = joinPath(sysDir, L"tar.exe");
    std::wstring cmdLine = L"\"" + tarExe + L"\" -xf \"" + zipPath + L"\" -C \"" + targetDir + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');
    if (!CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, targetDir.c_str(), &si, &pi)) {
        err = L"启动解压工具 (tar.exe) 失败。";
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (exitCode != 0) {
        err = L"解压程序文件失败，请确认目标目录有写入权限且程序未在运行。";
        return false;
    }
    return true;
}

bool createShortcut(const std::wstring& lnkPath, const std::wstring& targetExe, const std::wstring& workDir, const std::wstring& desc) {
    IShellLinkW* link = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&link));
    if (FAILED(hr) || !link) return false;
    link->SetPath(targetExe.c_str());
    link->SetWorkingDirectory(workDir.c_str());
    link->SetDescription(desc.c_str());
    link->SetIconLocation(targetExe.c_str(), 0);

    IPersistFile* pf = nullptr;
    hr = link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf));
    bool ok = false;
    if (SUCCEEDED(hr) && pf) {
        ok = SUCCEEDED(pf->Save(lnkPath.c_str(), TRUE));
        pf->Release();
    }
    link->Release();
    return ok;
}

void writeUninstallScriptAndReg(const std::wstring& targetDir, const std::wstring& exePath, const std::wstring& desktopLnk, const std::wstring& startMenuLnk) {
    std::wstring uninstPath = joinPath(targetDir, L"Uninstall.cmd");
    std::wstring script =
        L"@echo off\r\n"
        L"chcp 65001 >nul\r\n"
        L"echo 正在卸载 PatternStudio PDS ...\r\n"
        L"if exist \"" + desktopLnk + L"\" del /f /q \"" + desktopLnk + L"\"\r\n"
        L"if exist \"" + startMenuLnk + L"\" del /f /q \"" + startMenuLnk + L"\"\r\n"
        L"reg delete \"HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PatternStudioPDS\" /f >nul 2>&1\r\n"
        L"start \"\" /b cmd /c \"ping 127.0.0.1 -n 2 >nul & rmdir /s /q \"\"" + targetDir + L"\"\"\"\r\n";

    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, script.c_str(), static_cast<int>(script.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Len > 0) {
        std::string utf8(utf8Len, '\0');
        WideCharToMultiByte(CP_UTF8, 0, script.c_str(), static_cast<int>(script.size()), utf8.data(), utf8Len, nullptr, nullptr);
        HANDLE hf = CreateFileW(uninstPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(hf, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
            CloseHandle(hf);
        }
    }

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        auto setStr = [&](const wchar_t* name, const std::wstring& val) {
            RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()),
                           static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
        };
        setStr(L"DisplayName", kAppName);
        setStr(L"DisplayVersion", kAppVersion);
        setStr(L"Publisher", kPublisher);
        setStr(L"InstallLocation", targetDir);
        setStr(L"DisplayIcon", exePath);
        setStr(L"UninstallString", L"cmd.exe /c \"" + uninstPath + L"\"");
        DWORD noModify = 1;
        RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&noModify), sizeof(noModify));
        RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&noModify), sizeof(noModify));
        RegCloseKey(hKey);
    }
}

bool performInstall(const InstallOptions& opts, UiState* st, std::wstring& err) {
    auto report = [&](const wchar_t* msg, int pct) {
        if (st && st->hwnd) {
            SendMessageW(st->hwnd, WM_INSTALL_STATUS, static_cast<WPARAM>(pct), reinterpret_cast<LPARAM>(msg));
        }
    };

    report(L"正在准备安装目录...", 10);
    if (!ensureDirRecursive(opts.targetDir)) {
        err = L"无法创建安装目录：" + opts.targetDir;
        return false;
    }

    wchar_t tempDir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tempDir);
    std::wstring tempZip = joinPath(tempDir, L"pds_setup_payload_" + std::to_wstring(GetCurrentProcessId()) + L".zip");

    report(L"正在提取程序安装包...", 28);
    if (!extractPayloadToZip(getSelfPath(), tempZip, err)) {
        return false;
    }

    report(L"正在解压文件到目标目录...", 58);
    bool extracted = runTarExtract(tempZip, opts.targetDir, err);
    DeleteFileW(tempZip.c_str());
    if (!extracted) return false;

    std::wstring exePath = joinPath(opts.targetDir, kExeName);
    if (GetFileAttributesW(exePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        err = L"解压完成但未找到 PatternStudio.exe。";
        return false;
    }

    report(L"正在创建快捷方式与卸载信息...", 86);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::wstring desktopLnk;
    std::wstring startMenuLnk;

    wchar_t buf[MAX_PATH] = {};
    if (opts.createDesktop && SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, buf))) {
        desktopLnk = joinPath(buf, L"PatternStudio PDS.lnk");
        createShortcut(desktopLnk, exePath, opts.targetDir, L"PatternStudio PDS — 服装纸样快速调整 CAD");
    }
    if (opts.createStartMenu && SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, SHGFP_TYPE_CURRENT, buf))) {
        startMenuLnk = joinPath(buf, L"PatternStudio PDS.lnk");
        createShortcut(startMenuLnk, exePath, opts.targetDir, L"PatternStudio PDS — 服装纸样快速调整 CAD");
    }
    CoUninitialize();

    writeUninstallScriptAndReg(opts.targetDir, exePath, desktopLnk, startMenuLnk);
    report(L"安装完成！", 100);
    return true;
}

DWORD WINAPI installThreadProc(LPVOID param) {
    auto* st = static_cast<UiState*>(param);
    std::wstring err;
    bool ok = performInstall(st->opts, st, err);
    auto* heapErr = new std::wstring(err);
    PostMessageW(st->hwnd, WM_INSTALL_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(heapErr));
    return ok ? 0 : 1;
}

InstallOptions parseCommandLine(const std::wstring& cmdLine) {
    InstallOptions opts;
    opts.targetDir = defaultInstallDir();
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return opts;
    for (int i = 1; i < argc; ++i) {
        std::wstring a(argv[i]);
        if (a == L"/S" || a == L"/s" || a == L"--silent") {
            opts.silent = true;
            opts.launchAfter = false;
        } else if (a.rfind(L"/D=", 0) == 0 || a.rfind(L"/d=", 0) == 0) {
            opts.targetDir = a.substr(3);
            while (opts.targetDir.size() >= 2 && opts.targetDir.front() == L'"' && opts.targetDir.back() == L'"') {
                opts.targetDir = opts.targetDir.substr(1, opts.targetDir.size() - 2);
            }
        }
    }
    LocalFree(argv);
    (void)cmdLine;
    return opts;
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<UiState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        st = static_cast<UiState*>(cs->lpCreateParams);
        st->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

        st->bgBrush = CreateSolidBrush(RGB(36, 41, 49));
        st->titleFont = CreateFontW(-20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH, L"Microsoft YaHei UI");
        st->bodyFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                   OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                   DEFAULT_PITCH, L"Microsoft YaHei UI");

        auto mk = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) -> HWND {
            HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd,
                                     reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st->bodyFont), TRUE);
            return c;
        };

        HWND title = mk(L"STATIC", L"PatternStudio PDS v1.0 安装向导", 0, 24, 18, 460, 28, 0);
        SendMessageW(title, WM_SETFONT, reinterpret_cast<WPARAM>(st->titleFont), TRUE);
        mk(L"STATIC", L"2D 服装纸样快速调整 CAD  ·  AutoCAD 护眼深色界面  ·  免管理员权限安装", 0, 24, 50, 470, 20, 0);

        mk(L"STATIC", L"安装目录：", 0, 24, 86, 90, 20, 0);
        st->pathEdit = mk(L"EDIT", st->opts.targetDir.c_str(), ES_AUTOHSCROLL | WS_BORDER, 24, 110, 382, 26, IDC_PATH_EDIT);
        st->browseBtn = mk(L"BUTTON", L"浏览...", BS_PUSHBUTTON, 414, 109, 76, 28, IDC_BROWSE_BTN);

        st->chkDesktop = mk(L"BUTTON", L"创建桌面快捷方式", BS_AUTOCHECKBOX, 24, 150, 200, 22, IDC_CHK_DESKTOP);
        SendMessageW(st->chkDesktop, BM_SETCHECK, BST_CHECKED, 0);
        st->chkStart = mk(L"BUTTON", L"添加到开始菜单", BS_AUTOCHECKBOX, 24, 176, 200, 22, IDC_CHK_STARTMENU);
        SendMessageW(st->chkStart, BM_SETCHECK, BST_CHECKED, 0);
        st->chkLaunch = mk(L"BUTTON", L"安装完成后立即启动 PatternStudio PDS", BS_AUTOCHECKBOX, 24, 202, 300, 22, IDC_CHK_LAUNCH);
        SendMessageW(st->chkLaunch, BM_SETCHECK, BST_CHECKED, 0);

        st->progress = mk(PROGRESS_CLASSW, L"", PBS_SMOOTH, 24, 240, 466, 18, IDC_PROGRESS);
        SendMessageW(st->progress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
        st->status = mk(L"STATIC", L"就绪，点击「立即安装」开始安装。", 0, 24, 266, 466, 20, IDC_STATUS);

        st->installBtn = mk(L"BUTTON", L"立即安装", BS_DEFPUSHBUTTON, 294, 302, 100, 32, IDC_INSTALL_BTN);
        st->cancelBtn = mk(L"BUTTON", L"取消", BS_PUSHBUTTON, 404, 302, 86, 32, IDC_CANCEL_BTN);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdc, RGB(230, 234, 240));
        SetBkColor(hdc, RGB(36, 41, 49));
        return reinterpret_cast<LRESULT>(st ? st->bgBrush : GetStockObject(BLACK_BRUSH));
    }
    case WM_ERASEBKGND: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        if (st && st->bgBrush) FillRect(hdc, &rc, st->bgBrush);
        return 1;
    }
    case WM_INSTALL_STATUS: {
        setStatus(st, reinterpret_cast<const wchar_t*>(lParam), static_cast<int>(wParam));
        return 0;
    }
    case WM_INSTALL_DONE: {
        auto* errPtr = reinterpret_cast<std::wstring*>(lParam);
        std::wstring err = errPtr ? *errPtr : L"";
        delete errPtr;
        st->installing = false;
        if (wParam == 1) {
            st->done = true;
            EnableWindow(st->installBtn, TRUE);
            SetWindowTextW(st->installBtn, L"完成");
            EnableWindow(st->cancelBtn, FALSE);
            setStatus(st, L"安装成功！点击「完成」退出向导。", 100);
            if (st->opts.launchAfter) {
                std::wstring exe = joinPath(st->opts.targetDir, kExeName);
                ShellExecuteW(hwnd, L"open", exe.c_str(), nullptr, st->opts.targetDir.c_str(), SW_SHOWNORMAL);
                PostQuitMessage(0);
            }
        } else {
            EnableWindow(st->installBtn, TRUE);
            EnableWindow(st->browseBtn, TRUE);
            EnableWindow(st->cancelBtn, TRUE);
            setStatus(st, L"安装失败，请检查错误提示。", 0);
            MessageBoxW(hwnd, err.c_str(), L"PatternStudio PDS 安装失败", MB_ICONERROR | MB_OK);
        }
        return 0;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        if (id == IDC_BROWSE_BTN && !st->installing) {
            BROWSEINFOW bi{};
            bi.hwndOwner = hwnd;
            bi.lpszTitle = L"选择 PatternStudio PDS 安装目录";
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t chosen[MAX_PATH] = {};
                if (SHGetPathFromIDListW(pidl, chosen)) {
                    std::wstring d(chosen);
                    if (d.find(L"PatternStudio") == std::wstring::npos) {
                        d = joinPath(d, L"PatternStudio PDS");
                    }
                    SetWindowTextW(st->pathEdit, d.c_str());
                }
                CoTaskMemFree(pidl);
            }
        } else if (id == IDC_INSTALL_BTN) {
            if (st->done) {
                PostQuitMessage(0);
                return 0;
            }
            if (st->installing) return 0;
            wchar_t dirBuf[MAX_PATH * 2] = {};
            GetWindowTextW(st->pathEdit, dirBuf, MAX_PATH * 2);
            st->opts.targetDir = dirBuf;
            if (st->opts.targetDir.empty()) {
                MessageBoxW(hwnd, L"请输入有效的安装目录。", kAppName, MB_ICONWARNING);
                return 0;
            }
            st->opts.createDesktop = (SendMessageW(st->chkDesktop, BM_GETCHECK, 0, 0) == BST_CHECKED);
            st->opts.createStartMenu = (SendMessageW(st->chkStart, BM_GETCHECK, 0, 0) == BST_CHECKED);
            st->opts.launchAfter = (SendMessageW(st->chkLaunch, BM_GETCHECK, 0, 0) == BST_CHECKED);
            st->installing = true;
            EnableWindow(st->installBtn, FALSE);
            EnableWindow(st->browseBtn, FALSE);
            EnableWindow(st->cancelBtn, FALSE);
            EnableWindow(st->pathEdit, FALSE);
            CreateThread(nullptr, 0, installThreadProc, st, 0, nullptr);
        } else if (id == IDC_CANCEL_BTN) {
            if (!st->installing) PostQuitMessage(0);
        }
        return 0;
    }
    case WM_CLOSE:
        if (st && st->installing) return 0;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (st) {
            if (st->titleFont) DeleteObject(st->titleFont);
            if (st->bodyFont) DeleteObject(st->bodyFont);
            if (st->bgBrush) DeleteObject(st->bgBrush);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int nCmdShow) {
    InstallOptions opts = parseCommandLine(cmdLine ? cmdLine : L"");
    if (opts.silent) {
        std::wstring err;
        bool ok = performInstall(opts, nullptr, err);
        return ok ? 0 : 1;
    }

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    UiState state;
    state.opts = opts;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"PatternStudioInstallerClass";
    RegisterClassExW(&wc);

    const int W = 528, H = 386;
    const int sx = (GetSystemMetrics(SM_CXSCREEN) - W) / 2;
    const int sy = (GetSystemMetrics(SM_CYSCREEN) - H) / 2;

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"PatternStudio PDS v1.0 安装向导",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        sx, sy, W, H, nullptr, nullptr, hInst, &state);
    if (!hwnd) return 1;

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
