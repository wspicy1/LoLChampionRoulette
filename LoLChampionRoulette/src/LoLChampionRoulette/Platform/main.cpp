// main.cpp - entry point of LoL Champion Roulette (Win32 + WebView2).

#include "AppWindow.h"
#include "WinUtil.h"

#include <objbase.h>

using namespace lol::win;

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    // One instance only: two copies writing the same save file could lose data.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\LoLChampionRoulette.SingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(kWindowClass, nullptr)) {
            if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        return 0;
    }

    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        MessageBoxW(nullptr, L"COM could not be initialized.", L"LoL Champion Roulette", MB_ICONERROR);
        return 1;
    }

    int exitCode = 0;
    {
        AppWindow window;
        if (!window.Create(instance, showCommand)) {
            MessageBoxW(nullptr, L"The main window could not be created.", L"LoL Champion Roulette", MB_ICONERROR);
            exitCode = 1;
        } else {
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            exitCode = static_cast<int>(msg.wParam);
        }
    }
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return exitCode;
}
