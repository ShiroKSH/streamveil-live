#include "guard.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>

#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "Check failed at %d\n", __LINE__); return 1; } } while (0)

int main(int argc, char **argv)
{
    using namespace streamveil;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc == 3 && !strcmp(argv[1], "--check")) {
        bool detected = messenger_pid(DWORD(strtoul(argv[2], nullptr, 10)));
        puts(detected ? "Recognized client" : "Unknown client");
        return detected ? 0 : 1;
    }
    CHECK(messenger_name(L"Telegram.exe"));
    CHECK(messenger_name(L"AYUGRAM.EXE"));
    CHECK(messenger_name(L"64Gram.exe"));
    CHECK(!messenger_name(L"telegram-notes.exe"));
    CHECK(!messenger_name(L"chrome.exe"));
    CHECK(switch_keys(true, true, false) && switch_keys(true, false, true));
    CHECK(!switch_keys(false, true, false) && !switch_keys(true, false, false));
    CHECK(switcher_class(L"MultitaskingViewFrame"));
    CHECK(!switcher_class(L"Chrome_WidgetWin_1"));
    Curtain c;
    CHECK(!c.update(true, false, 1));
    CHECK(c.update(true, true, 10));
    CHECK(c.update(true, false, 509));
    CHECK(!c.update(true, false, 510));
    CHECK(c.update(true, true, 511));
    CHECK(!c.update(false, true, 512));
    CHECK(!c.update(true, false, 513));
    CHECK(c.update(true, true, 600, 160));
    CHECK(c.update(true, false, 759, 160));
    CHECK(!c.update(true, false, 760, 160));
    WindowGuard guard;
    guard.begin({true, false, 0});
    guard.capture_window("demo:class:AyuGram.exe");
    CHECK(guard.action() == GuardAction::Block);
    guard.begin({false, false, 0});
    guard.capture_window("Telegram.exe:demo:AyuGram.exe");
    CHECK(guard.action() == GuardAction::Live);
    guard.begin({true, false, GetCurrentProcessId()});
    guard.capture_window("demo:class:window_test.exe");
    CHECK(guard.action() == GuardAction::Block);
    guard.begin({true, true, 0});
    guard.capture_window("AyuGram.exe:demo:chrome.exe");
    CHECK(guard.action() == GuardAction::Live);
    if (argc == 2 && !strcmp(argv[1], "--preview")) {
        // A shell preview outside the captured display must not interrupt playback.
        WNDCLASSW cls{};
        cls.lpfnWndProc = DefWindowProcW;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"TaskListThumbnailWnd";
        CHECK(RegisterClassW(&cls));
        HWND preview = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            cls.lpszClassName, L"", WS_POPUP, GetSystemMetrics(SM_XVIRTUALSCREEN)-120,
            GetSystemMetrics(SM_YVIRTUALSCREEN)-120, 64, 64, nullptr, nullptr, cls.hInstance, nullptr);
        CHECK(preview);
        guard.begin({false, true, 0});
        guard.capture_desktop("");
        CHECK(guard.action() == GuardAction::Live);
        ShowWindow(preview, SW_SHOWNOACTIVATE);
        guard.begin({false, true, 0});
        guard.capture_desktop("");
        CHECK(guard.action() == GuardAction::Live);
        CHECK(SetWindowPos(preview, HWND_TOPMOST, 8, 8, 16, 16, SWP_NOACTIVATE | SWP_SHOWWINDOW));
        guard.begin({true, true, 0});
        guard.capture_window("game:class:game.exe");
        CHECK(guard.action() == GuardAction::Live);
        WindowGuard selected;
        selected.begin({true, false, GetCurrentProcessId()});
        selected.capture_desktop("");
        CHECK(selected.action() == GuardAction::Block);
        selected.begin({true, true, GetCurrentProcessId()});
        selected.capture_window("game:class:game.exe");
        CHECK(selected.action() == GuardAction::Live);
        HWND cover = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
            L"STATIC", L"", WS_POPUP, 2, 2, 36, 36, nullptr, nullptr, cls.hInstance, nullptr);
        CHECK(cover);
        CHECK(SetWindowPos(cover, HWND_TOPMOST, 2, 2, 36, 36, SWP_NOACTIVATE | SWP_SHOWWINDOW));
        guard.begin({false, true, 0});
        guard.capture_desktop("");
        CHECK(guard.action() == GuardAction::Live);
        CHECK(DestroyWindow(cover));
        guard.begin({false, true, 0});
        guard.capture_desktop("");
        CHECK(guard.action() == GuardAction::Hold);
        guard.begin({true, true, 0});
        guard.capture_desktop("");
        guard.capture_window("demo:class:AyuGram.exe");
        CHECK(guard.action() == GuardAction::Block);
        CHECK(DestroyWindow(preview));
        guard.begin({false, true, 0});
        guard.capture_desktop("");
        CHECK(guard.action() == GuardAction::Hold);
        guard.begin({false, true, 0});
        CHECK(guard.action() == GuardAction::Live);
        guard.begin({false, false, 0});
        guard.capture_desktop("");
        CHECK(guard.action() == GuardAction::Live);
        CHECK(UnregisterClassW(cls.lpszClassName, cls.hInstance));
        puts("System preview detected, held and cleared");
    }
    if ((argc == 2 || argc == 3) && !strcmp(argv[1], "--bench")) {
        const char *monitor = argc == 3 ? argv[2] : "";
        WindowGuard clients, previews, displays;
        clients.begin({true, false, 0});
        previews.begin({false, true, 0});
        previews.capture_desktop(monitor);
        displays.begin({true, false, 0});
        displays.capture_desktop(monitor);
        printf("No display %d, display guard %d, switcher %d\n",
               int(clients.action()), int(displays.action()), int(previews.action()));
        guard.begin({false, false, 0});
        guard.action();
        int hidden = 0;
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 180; i++) {
            guard.begin({});
            guard.capture_desktop(monitor);
            hidden += guard.action() != GuardAction::Live;
        }
        auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
        printf("Average check %.3f ms, blocked %d / 180\n", elapsed.count()/180, hidden);
    }
    return 0;
}
