#include "borderless.h"

#include <QGuiApplication>
#include <QScreen>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#include <cwchar>

namespace {

// Windows 11 DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_DONOTROUND = 1
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwcpDoNotRound = 1;

void enablePerMonitorDpiAwareness() {
    using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = (DPI_AWARENESS_CONTEXT)-4
            fn(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4));
            return;
        }
    }
    SetProcessDPIAware();
}

struct EnumContext {
    DWORD targetPid = 0;
    HWND exactClassMatch = nullptr;
    HWND fallbackMatch = nullptr;
};

BOOL CALLBACK enumWindowsProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumContext*>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->targetPid) {
        return TRUE;
    }
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr) {
        return TRUE;
    }

    wchar_t className[128]{};
    GetClassNameW(hwnd, className, 128);

    // LWJGL 2 uses class "LWJGL", LWJGL 3 uses "GLFW30".
    if (wcscmp(className, L"LWJGL") == 0 || wcscmp(className, L"GLFW30") == 0) {
        ctx->exactClassMatch = hwnd;
        return FALSE;
    }

    wchar_t title[256]{};
    GetWindowTextW(hwnd, title, 256);
    if (wcsstr(title, L"Lunar Client") != nullptr || wcsstr(title, L"Minecraft") != nullptr) {
        RECT r{};
        if (GetWindowRect(hwnd, &r) && (r.right - r.left) >= 320 && (r.bottom - r.top) >= 240) {
            ctx->fallbackMatch = hwnd;
        }
    }
    return TRUE;
}

HWND findGameWindow(DWORD targetPid) {
    EnumContext ctx;
    ctx.targetPid = targetPid;
    EnumWindows(enumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.exactClassMatch ? ctx.exactClassMatch : ctx.fallbackMatch;
}

bool isProcessAlive(HANDLE processHandle) {
    if (!processHandle) {
        return false;
    }
    return WaitForSingleObject(processHandle, 0) == WAIT_TIMEOUT;
}

bool applyTrueBorderlessToWindow(HWND hwnd) {
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) {
        return false;
    }

    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(monitor, &mi)) {
        return false;
    }

    const RECT targetRect = mi.rcMonitor;
    const int targetW = targetRect.right - targetRect.left;
    const int targetH = targetRect.bottom - targetRect.top;
    if (targetW <= 0 || targetH <= 0) {
        return false;
    }

    constexpr LONG_PTR kForbiddenStyle =
        WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_BORDER | WS_DLGFRAME;
    constexpr LONG_PTR kRequiredStyle =
        WS_POPUP | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;

    constexpr LONG_PTR kForbiddenExStyle =
        WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;

    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    LONG_PTR desiredStyle = (style & ~kForbiddenStyle) | kRequiredStyle;

    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    LONG_PTR desiredExStyle = (exStyle & ~kForbiddenExStyle) | WS_EX_APPWINDOW;

    RECT currentRect{};
    GetWindowRect(hwnd, &currentRect);
    RECT currentClient{};
    GetClientRect(hwnd, &currentClient);

    const bool rectMatches =
        currentRect.left == targetRect.left &&
        currentRect.top == targetRect.top &&
        currentRect.right == targetRect.right &&
        currentRect.bottom == targetRect.bottom &&
        (currentClient.right - currentClient.left) == targetW &&
        (currentClient.bottom - currentClient.top) == targetH;

    if (style != desiredStyle) {
        SetWindowLongPtrW(hwnd, GWL_STYLE, desiredStyle);
    }
    if (exStyle != desiredExStyle) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, desiredExStyle);
    }

    // Disable Windows 11 rounded corners so the borderless surface remains eligible for DirectFlip / MPO.
    DWORD cornerPref = kDwmwcpDoNotRound;
    DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));

    if (style != desiredStyle || exStyle != desiredExStyle || !rectMatches) {
        // Restore first if maximized so SetWindowPos applies exact monitor coordinates cleanly.
        if (IsZoomed(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }
        SetWindowPos(
            hwnd,
            HWND_TOP,
            targetRect.left,
            targetRect.top,
            targetW,
            targetH,
            SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW
        );
    }

    return true;
}

} // namespace
#endif

namespace Borderless {

QSize primaryMonitorPhysicalSize() {
#ifdef Q_OS_WIN
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)
        && dm.dmPelsWidth > 0 && dm.dmPelsHeight > 0) {
        return QSize(static_cast<int>(dm.dmPelsWidth), static_cast<int>(dm.dmPelsHeight));
    }
#endif
    if (QScreen* screen = QGuiApplication::primaryScreen()) {
        const qreal dpr = screen->devicePixelRatio();
        const QSize logical = screen->size();
        const int w = static_cast<int>(std::lround(logical.width() * dpr));
        const int h = static_cast<int>(std::lround(logical.height() * dpr));
        if (w > 0 && h > 0) {
            return QSize(w, h);
        }
    }
    return {};
}

#ifdef Q_OS_WIN
int runWindowBorderlessHelper(qint64 targetPid) {
    if (targetPid <= 0) {
        return 1;
    }

    enablePerMonitorDpiAwareness();

    const DWORD pid = static_cast<DWORD>(targetPid);
    HANDLE processHandle = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!processHandle) {
        return 1;
    }

    HWND gameHwnd = nullptr;
    constexpr int kMaxWaitMs = 90000;
    constexpr int kPollIntervalMs = 100;
    int elapsedMs = 0;

    while (elapsedMs < kMaxWaitMs && isProcessAlive(processHandle)) {
        gameHwnd = findGameWindow(pid);
        if (gameHwnd != nullptr) {
            break;
        }
        Sleep(kPollIntervalMs);
        elapsedMs += kPollIntervalMs;
    }

    if (!gameHwnd || !isProcessAlive(processHandle)) {
        CloseHandle(processHandle);
        return 0;
    }

    // Give LWJGL/Minecraft a brief moment to finish createWindow() + setResizable(true),
    // then enforce true borderless WS_POPUP and re-verify during Lunar post-init.
    Sleep(150);
    applyTrueBorderlessToWindow(gameHwnd);

    for (int i = 0; i < 20; ++i) {
        Sleep(250);
        if (!isProcessAlive(processHandle)) {
            break;
        }
        if (!IsWindow(gameHwnd)) {
            gameHwnd = findGameWindow(pid);
            if (!gameHwnd) {
                continue;
            }
        }
        applyTrueBorderlessToWindow(gameHwnd);
    }

    CloseHandle(processHandle);
    return 0;
}
#endif

} // namespace Borderless
