#include <windows.h>
#include <shellapi.h>
#include "main_window.h"
#include "storage.h"
#include <string>

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    // 1. Internal single-file PE overlay commit worker mode:
    //    --commit <parentPid> <targetExePath> <payloadFilePath>
    if (argv && argc == 5 && wcscmp(argv[1], L"--commit") == 0) {
        DWORD parentPid = (DWORD)wcstoul(argv[2], nullptr, 10);
        std::wstring targetExe = argv[3];
        std::wstring payloadFile = argv[4];
        LocalFree(argv);
        return SingleFileStorage::runCommitWorker(parentPid, targetExe, payloadFile);
    }

    // Extract optional file path argument (dragged onto exe icon or "Open With")
    std::wstring cliFile;
    if (argv && argc >= 2 && argv[1][0] != L'-') {
        DWORD attr = GetFileAttributesW(argv[1]);
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            cliFile = argv[1];
        }
    }
    if (argv) LocalFree(argv);

    // Clean up any leftover temp commit helpers from previous exit
    SingleFileStorage::cleanupOldTempHelpers();

    // 2. Single-instance check: if already running, wake existing window (and forward CLI book if any!)
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\DReaderPortableSingleInstance");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hExisting = FindWindowW(L"DReader", nullptr);
        if (hExisting) {
            COPYDATASTRUCT cds{};
            cds.dwData = 0x44524452u;
            cds.cbData = (DWORD)((cliFile.size() + 1) * sizeof(wchar_t));
            cds.lpData = const_cast<wchar_t*>(cliFile.c_str());
            SendMessageW(hExisting, WM_COPYDATA, 0, (LPARAM)&cds);
        }
        CloseHandle(hMutex);
        return 0;
    }

    // 3. Create main stealth floating reader window & run Win32 message loop
    MainWindow win;
    if (!win.create(hInst, cliFile)) {
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (hMutex) CloseHandle(hMutex);
    return (int)msg.wParam;
}
