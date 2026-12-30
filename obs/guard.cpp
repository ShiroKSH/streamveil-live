#include "guard.hpp"
#include <dwmapi.h>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <utility>

namespace streamveil {
bool messenger_name(const wchar_t *base)
{
    static constexpr const wchar_t *names[] = {
        L"Telegram.exe", L"TelegramDesktop.exe", L"TelegramPortable.exe", L"Telegram Desktop.exe",
        L"AyuGram.exe", L"AyuGramDesktop.exe", L"AyuGram Desktop.exe", L"64Gram.exe",
        L"Kotatogram.exe", L"Forkgram.exe", L"Materialgram.exe", L"Unigram.exe",
        L"Nicegram.exe", L"TDesktop.exe"
    };
    for (auto name : names)
        if (!_wcsicmp(base, name)) return true;
    return false;
}

bool switcher_class(const wchar_t *name)
{
    return !wcscmp(name, L"MultitaskingViewFrame") || !wcscmp(name, L"TaskSwitcherWnd") ||
           !wcscmp(name, L"TaskSwitcherOverlayWnd") || !wcscmp(name, L"TaskListThumbnailWnd");
}

bool switch_keys(bool tab, bool alt, bool win)
{
    return tab && (alt || win);
}

bool Curtain::update(bool enabled, bool triggered, uint64_t now, uint64_t duration)
{
    if (!enabled) until = 0;
    else if (triggered) until = now + duration;
    return until > now;
}

static bool basename_for_pid(DWORD pid, wchar_t (&base)[260])
{
    base[0] = 0;
    if (!pid) return false;
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!handle) return false;
    wchar_t path[4096];
    DWORD size = DWORD(std::size(path));
    bool ok = QueryFullProcessImageNameW(handle, 0, path, &size) != FALSE;
    CloseHandle(handle);
    if (!ok) return false;
    const auto *slash = wcsrchr(path, L'\\');
    if (!slash || wcslen(slash + 1) >= std::size(base)) return false;
    wcscpy_s(base, slash + 1);
    return true;
}

bool messenger_pid(DWORD pid)
{
    wchar_t base[260];
    return basename_for_pid(pid, base) && messenger_name(base);
}

bool WindowGuard::matches(HWND window)
{
    DWORD pid = 0;
    if (!window || !GetWindowThreadProcessId(window, &pid) || !pid) return false;
    if (pid == opts.pid) return true;
    auto &entry = cache[(pid >> 2) % std::size(cache)];
    if (entry.pid != pid || entry.window != window || entry.expires <= now) {
        wchar_t base[260];
        bool hit = basename_for_pid(pid, base) &&
            (messenger_name(base) || (*custom && !_wcsicmp(base, custom)));
        entry = {window, pid, now + 750, hit};
    }
    return entry.matched;
}

WindowGuard::~WindowGuard()
{
    if (desktop) DeleteObject(desktop);
}

void WindowGuard::begin(WindowOptions settings)
{
    now = GetTickCount64();
    if (settings.pid != opts.pid || settings.telegram != opts.telegram) {
        *custom = 0;
        if (settings.telegram) basename_for_pid(settings.pid, custom);
        for (auto &entry : cache) entry = {};
    }
    opts = settings;
    count = 0;
    direct = task_view = visible = false;
    if (desktop) SetRectRgn(desktop, 0, 0, 0, 0);
}

void WindowGuard::capture_window(const char *obs_window)
{
    if (!opts.telegram || !obs_window || direct) return;
    // OBS escapes colons inside title and class. Only inspect the executable.
    const char *suffix = strrchr(obs_window, ':');
    wchar_t base[260];
    if (!suffix || !MultiByteToWideChar(CP_UTF8, 0, suffix+1, -1, base, int(std::size(base)))) return;
    direct = messenger_name(base) || (*custom && !_wcsicmp(base, custom));
}

static BOOL CALLBACK find_monitor(HMONITOR monitor, HDC, LPRECT rect, LPARAM data)
{
    auto &search = *reinterpret_cast<std::pair<const char *, RECT *> *>(data);
    MONITORINFOEXA info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoA(monitor, &info)) return TRUE;
    DISPLAY_DEVICEA device{};
    device.cb = sizeof(device);
    if (_stricmp(info.szDevice, search.first) &&
        (!EnumDisplayDevicesA(info.szDevice, 0, &device, EDD_GET_DEVICE_INTERFACE_NAME) ||
         _stricmp(device.DeviceID, search.first))) return TRUE;
    *search.second = *rect;
    return FALSE;
}

void WindowGuard::capture_desktop(const char *device)
{
    if ((!opts.telegram && !opts.switcher) || direct) return;
    if (!desktop) desktop = CreateRectRgn(0, 0, 0, 0);
    if (!desktop) { direct = true; return; }
    RECT area{};
    int index = count++;
    if (index < int(std::size(monitors)) && device && *device && strlen(device) < sizeof(Monitor::id)) {
        auto &m = monitors[index];
        if (now >= m.expires || strcmp(m.id, device)) {
            strcpy_s(m.id, device);
            m.area = {};
            std::pair<const char *, RECT *> search{device, &m.area};
            EnumDisplayMonitors(nullptr, nullptr, find_monitor, reinterpret_cast<LPARAM>(&search));
            m.expires = now + 1500;
        }
        area = m.area;
    }
    if (IsRectEmpty(&area)) {
        area.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        area.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        area.right = area.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        area.bottom = area.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    }
    auto region = CreateRectRgnIndirect(&area);
    if (!region || CombineRgn(desktop, desktop, region, RGN_OR) == ERROR) direct = true;
    if (region) DeleteObject(region);
}

bool WindowGuard::inspect(HWND window)
{
    if (!IsWindowVisible(window) || IsIconic(window)) return true;
    RECT rect{};
    if (!GetWindowRect(window, &rect) || IsRectEmpty(&rect) || !RectInRegion(desktop, &rect)) return true;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
        return true;
    if (opts.switcher) {
        wchar_t name[96]{};
        if (GetClassNameW(window, name, int(std::size(name))) && switcher_class(name)) {
            task_view = true;
            return false;
        }
    }
    RECT bounds;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))))
        rect = bounds;
    if (!RectInRegion(desktop, &rect)) return true;
    if (opts.telegram && matches(window)) {
        visible = true;
        return false;
    }
    // Walk front to back. Fully obscured chats and shell previews are invisible.
    LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (style & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP)) return true;
    auto area = CreateRectRgnIndirect(&rect);
    if (area) {
        if (GetWindowRgn(window, area) == ERROR) SetRectRgn(area, rect.left, rect.top, rect.right, rect.bottom);
        else OffsetRgn(area, rect.left, rect.top);
        const int remaining = CombineRgn(desktop, desktop, area, RGN_DIFF);
        DeleteObject(area);
        if (remaining == NULLREGION) return false;
    }
    return true;
}

BOOL CALLBACK WindowGuard::visit(HWND window, LPARAM data)
{
    return reinterpret_cast<WindowGuard *>(data)->inspect(window);
}

GuardAction WindowGuard::action()
{
    // The shell switcher and unrelated foreground windows aren't part of
    // window, game, or camera capture. Only display capture sees the shell.
    const bool screen = count > 0;
    if (screen && opts.switcher) {
        auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        task_view = switch_keys(down(VK_TAB), down(VK_MENU), down(VK_LWIN) || down(VK_RWIN));
    }
    if (screen && !direct && !task_view) EnumWindows(visit, reinterpret_cast<LPARAM>(this));
    const bool app = telegram.update(opts.telegram && screen, visible, now);
    const bool preview = switcher.update(opts.switcher && screen, task_view, now, 160);
    if (direct || app) return GuardAction::Block;
    return preview ? GuardAction::Hold : GuardAction::Live;
}
}
