#pragma once
#include <windows.h>
#include <cstdint>

namespace streamveil {
struct WindowOptions {
    bool telegram = true, switcher = true;
    DWORD pid = 0;
    bool operator==(const WindowOptions &) const = default;
};

bool messenger_name(const wchar_t *base);
bool switcher_class(const wchar_t *name);
bool switch_keys(bool tab, bool alt, bool win);
bool messenger_pid(DWORD pid);

struct Curtain {
    uint64_t until = 0;
    bool update(bool enabled, bool triggered, uint64_t now, uint64_t duration = 500);
};

enum class GuardAction { Live, Hold, Block };

class WindowGuard {
    struct Entry {
        HWND window = nullptr;
        DWORD pid = 0;
        uint64_t expires = 0;
        bool matched = false;
    } cache[128]{};
    Curtain telegram, switcher;
    WindowOptions opts;
    uint64_t now = 0;
    wchar_t custom[260]{};
    bool direct = false, task_view = false, visible = false;
    HRGN desktop = nullptr;
    struct Monitor {
        char id[256]{};
        RECT area{};
        uint64_t expires = 0;
    } monitors[8]{};
    int count = 0;
    bool matches(HWND window);
    bool inspect(HWND window);
    static BOOL CALLBACK visit(HWND window, LPARAM data);

public:
    WindowGuard() = default;
    WindowGuard(const WindowGuard &) = delete;
    WindowGuard &operator=(const WindowGuard &) = delete;
    ~WindowGuard();
    void begin(WindowOptions settings);
    void capture_window(const char *obs_window);
    void capture_desktop(const char *device);
    GuardAction action();
};
}
