// SPDX-License-Identifier: MIT
// A stand-in MassEffect1.exe for testing the setup against a fake game folder (research/33): it only carries the
// real exe's numeric file version (2.0.0.48602, FakeGame.rc). The restart test can request a hidden window
// with the ordinary Windows close behaviour. All other launches exit immediately.

#include <Windows.h>
#include <string_view>

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--test-restart-window") {
        HWND window = CreateWindowExW(0, L"STATIC", argv[2], WS_OVERLAPPED, 0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!window) return 1;
        MSG message{};
        while (IsWindow(window) && GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return 0;
}
