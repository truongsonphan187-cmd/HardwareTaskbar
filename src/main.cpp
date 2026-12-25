#include "Common.hpp"
#include "HardwareMonitor.hpp"
#include "OverlayWidget.hpp"
#include <memory>

namespace {
    HardwareMonitor g_hwMonitor;
    OverlayWidget g_overlayWidget;
    UINT g_wmTaskbarCreated = 0;
    HWND g_hMainWnd = nullptr;
    NOTIFYICONDATAW g_nid = {};
    HICON g_hTrayIcon = nullptr;
    bool g_trayAdded = false;
    std::wstring g_lastTrayTip;

    HPOWERNOTIFY g_hSuspendNotify = nullptr;
    HPOWERNOTIFY g_hDisplayPowerNotify = nullptr;
    bool g_systemSuspended = false;
    bool g_displayPoweredOff = false;

    // Windows GUID_CONSOLE_DISPLAY_STATE ({6fe69556-704a-47a0-8f24-c28d936fda47})
    constexpr GUID K_GUID_CONSOLE_DISPLAY_STATE = {
        0x6fe69556, 0x704a, 0x47a0, { 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47 }
    };

    void UpdatePowerPauseState() {
        g_hwMonitor.SetPowerPaused(g_systemSuspended || g_displayPoweredOff);
    }

    constexpr const wchar_t* REG_APP_SETTINGS = L"Software\\HardwareTaskbar";
    constexpr const wchar_t* REG_RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

    OverlayStyle LoadSavedStyle() {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_APP_SETTINGS, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD val = 0;
            DWORD size = sizeof(val);
            DWORD type = 0;
            LONG res = RegQueryValueExW(hKey, L"DisplayStyle", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
            RegCloseKey(hKey);
            if (res == ERROR_SUCCESS && type == REG_DWORD && val == static_cast<DWORD>(OverlayStyle::Sparkline)) {
                return OverlayStyle::Sparkline;
            }
        }
        return OverlayStyle::MicroBar;
    }

    void SaveStyle(OverlayStyle style) {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_APP_SETTINGS, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
            DWORD val = static_cast<DWORD>(style);
            RegSetValueExW(hKey, L"DisplayStyle", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
            RegCloseKey(hKey);
        }
    }

    uint32_t LoadSavedInterval() {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_APP_SETTINGS, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD val = 2000;
            DWORD size = sizeof(val);
            DWORD type = 0;
            LONG res = RegQueryValueExW(hKey, L"PollingIntervalMs", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
            RegCloseKey(hKey);
            if (res == ERROR_SUCCESS && type == REG_DWORD && (val == 1000 || val == 2000 || val == 5000)) {
                return val;
            }
        }
        return 2000;
    }

    void SaveInterval(uint32_t intervalMs) {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_APP_SETTINGS, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
            DWORD val = intervalMs;
            RegSetValueExW(hKey, L"PollingIntervalMs", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
            RegCloseKey(hKey);
        }
    }

    bool IsAutoStartEnabled() {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            wchar_t val[MAX_PATH * 2] = {};
            DWORD size = sizeof(val);
            DWORD type = 0;
            LONG res = RegQueryValueExW(hKey, L"HardwareTaskbar", nullptr, &type, reinterpret_cast<LPBYTE>(val), &size);
            RegCloseKey(hKey);
            return (res == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && val[0] != L'\0');
        }
        return false;
    }

    void ShowTrayBalloon(const wchar_t* title, const wchar_t* message) {
        if (!g_trayAdded) return;
        NOTIFYICONDATAW nid = g_nid;
        nid.uFlags = NIF_INFO;
        nid.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
        wcscpy_s(nid.szInfoTitle, title);
        wcscpy_s(nid.szInfo, message);
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }

    void ToggleAutoStart() {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_READ | KEY_WRITE, &hKey) == ERROR_SUCCESS) {
            if (IsAutoStartEnabled()) {
                if (RegDeleteValueW(hKey, L"HardwareTaskbar") == ERROR_SUCCESS) {
                    ShowTrayBalloon(L"Hardware Taskbar", L"Start with Windows: Disabled");
                }
            } else {
                wchar_t exePath[MAX_PATH] = {0};
                if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
                    std::wstring cmd = L"\"" + std::wstring(exePath) + L"\"";
                    LONG res = RegSetValueExW(hKey, L"HardwareTaskbar", 0, REG_SZ,
                                              reinterpret_cast<const BYTE*>(cmd.c_str()),
                                              static_cast<DWORD>((cmd.length() + 1) * sizeof(wchar_t)));
                    if (res == ERROR_SUCCESS) {
                        ShowTrayBalloon(L"Hardware Taskbar", L"Start with Windows: Enabled");
                    }
                }
            }
            RegCloseKey(hKey);
        }
    }

    void AddRadioMenuItem(HMENU hMenu, UINT id, const wchar_t* text, bool checked) {
        MENUITEMINFOW mii = {};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_ID | MIIM_FTYPE | MIIM_STATE | MIIM_STRING;
        mii.fType = MFT_STRING | MFT_RADIOCHECK;
        mii.fState = checked ? MFS_CHECKED : MFS_UNCHECKED;
        mii.wID = id;
        mii.dwTypeData = const_cast<LPWSTR>(text);
        InsertMenuItemW(hMenu, static_cast<UINT>(-1), TRUE, &mii);
    }

    void ShowContextMenu(HWND hWnd, POINT pt) {
        HMENU hMenu = CreatePopupMenu();
        if (!hMenu) return;

        constexpr UINT POS_END = static_cast<UINT>(-1);
        uint32_t currentInterval = g_hwMonitor.GetInterval();
        OverlayStyle currentStyle = g_overlayWidget.GetStyle();
        bool autoStartOn = IsAutoStartEnabled();

        InsertMenuW(hMenu, POS_END, MF_BYPOSITION | MF_STRING | MF_DISABLED, ID_MENU_HEADER, L"Hardware Taskbar");
        InsertMenuW(hMenu, POS_END, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

        // Display Style submenu (Option A / Option B)
        HMENU hStyleSub = CreatePopupMenu();
        AddRadioMenuItem(hStyleSub, ID_MENU_STYLE_BAR, L"Micro Progress Bar", currentStyle == OverlayStyle::MicroBar);
        AddRadioMenuItem(hStyleSub, ID_MENU_STYLE_SPARK, L"Mini Sparkline", currentStyle == OverlayStyle::Sparkline);
        InsertMenuW(hMenu, POS_END, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(hStyleSub), L"Display Style");

        // Polling Interval submenu
        HMENU hIntervalSub = CreatePopupMenu();
        AddRadioMenuItem(hIntervalSub, ID_MENU_INTERVAL_1S, L"1 Second (Fast)", currentInterval == 1000);
        AddRadioMenuItem(hIntervalSub, ID_MENU_INTERVAL_2S, L"2 Seconds (Balanced)", currentInterval == 2000);
        AddRadioMenuItem(hIntervalSub, ID_MENU_INTERVAL_5S, L"5 Seconds (Low Power)", currentInterval == 5000);
        InsertMenuW(hMenu, POS_END, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(hIntervalSub), L"Refresh Rate");

        InsertMenuW(hMenu, POS_END, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

        // Start with Windows with explicit status label + checkmark
        const wchar_t* startupLabel = autoStartOn ? L"Start with Windows (On)" : L"Start with Windows (Off)";
        InsertMenuW(hMenu, POS_END, MF_BYPOSITION | MF_STRING | (autoStartOn ? MF_CHECKED : MF_UNCHECKED),
                    ID_MENU_STARTUP, startupLabel);

        InsertMenuW(hMenu, POS_END, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
        InsertMenuW(hMenu, POS_END, MF_BYPOSITION | MF_STRING, ID_MENU_EXIT, L"Exit");

        SetForegroundWindow(hWnd);
        TrackPopupMenuEx(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, hWnd, nullptr);
        PostMessageW(hWnd, WM_NULL, 0, 0);

        DestroyMenu(hMenu);
    }

    void SetupTrayIcon(HWND hWnd) {
        HINSTANCE hInst = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hWnd, GWLP_HINSTANCE));
        if (!g_hTrayIcon) {
            int cx = GetSystemMetrics(SM_CXSMICON);
            int cy = GetSystemMetrics(SM_CYSMICON);
            g_hTrayIcon = static_cast<HICON>(LoadImageW(
                hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR));
            if (!g_hTrayIcon) {
                g_hTrayIcon = LoadIcon(nullptr, IDI_APPLICATION);
            }
        }

        g_nid = {};
        g_nid.cbSize = sizeof(NOTIFYICONDATAW);
        g_nid.hWnd = hWnd;
        g_nid.uID = ID_TRAY_APP;
        g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        g_nid.uCallbackMessage = WM_APP_TRAYNOTIFY;
        g_nid.hIcon = g_hTrayIcon;
        wcscpy_s(g_nid.szTip, L"Hardware Taskbar Monitor");

        if (Shell_NotifyIconW(NIM_ADD, &g_nid)) {
            g_trayAdded = true;
            g_lastTrayTip = g_nid.szTip;
            g_nid.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
        }
    }

    void RemoveTrayIcon() {
        if (g_trayAdded) {
            Shell_NotifyIconW(NIM_DELETE, &g_nid);
            g_trayAdded = false;
        }
        g_lastTrayTip.clear();
        if (g_hTrayIcon) {
            DestroyIcon(g_hTrayIcon);
            g_hTrayIcon = nullptr;
        }
    }
}

LRESULT CALLBACK MainWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == g_wmTaskbarCreated && g_wmTaskbarCreated != 0) {
        SetupTrayIcon(hWnd);
        g_overlayWidget.Reposition();
        return 0;
    }

    switch (message) {
        case WM_CREATE: {
            g_hMainWnd = hWnd;
            g_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

            SetupTrayIcon(hWnd);

            // Subscribe to suspend/resume (S3 & Modern Standby) and display on/off power events
            g_hSuspendNotify = RegisterSuspendResumeNotification(hWnd, DEVICE_NOTIFY_WINDOW_HANDLE);
            g_hDisplayPowerNotify = RegisterPowerSettingNotification(
                hWnd, &K_GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);

            HINSTANCE hInstance = reinterpret_cast<LPCREATESTRUCTW>(lParam)->hInstance;
            g_overlayWidget.SetStyle(LoadSavedStyle());
            g_overlayWidget.SetFullscreenCallback([](bool isFullscreen) {
                g_hwMonitor.SetFullscreenPaused(isFullscreen);
            });
            g_overlayWidget.Initialize(hInstance, hWnd);

            // Start background worker thread (initializes CPU & NVML cleanly and posts initial snapshot immediately)
            g_hwMonitor.Start(hWnd, LoadSavedInterval());

            // One-time startup working set trim to keep footprint lean
            SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
            return 0;
        }

        case WM_APP_METRICS_UPDATE: {
            auto* p = reinterpret_cast<HardwareMetrics*>(lParam);
            if (p) {
                g_overlayWidget.UpdateMetrics(*p);

                // Update tray tooltip only when visible and formatted summary actually changed
                if (g_trayAdded && !g_overlayWidget.IsHiddenForFullscreen()) {
                    wchar_t tipBuf[128] = {0};
                    std::wstring cpuTip = L"CPU: " + std::to_wstring(p->cpu.usagePercent) + L"%";
                    std::wstring ramTip = L"RAM: " + std::to_wstring(p->ram.usagePercent) + L"%";
                    std::wstring gpuTip = L"GPU: ";
                    if (p->gpu.isAvailable) {
                        gpuTip += std::to_wstring(p->gpu.utilizationPercent) + L"%";
                        if (p->gpu.temperatureC > 0) {
                            gpuTip += L" (" + std::to_wstring(p->gpu.temperatureC) + L"°C)";
                        }
                    } else {
                        gpuTip += L"--";
                    }
                    swprintf_s(tipBuf, L"%s | %s | %s", cpuTip.c_str(), ramTip.c_str(), gpuTip.c_str());
                    if (g_lastTrayTip != tipBuf) {
                        g_lastTrayTip = tipBuf;
                        wcscpy_s(g_nid.szTip, tipBuf);
                        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
                    }
                }

                delete p;
            }
            return 0;
        }

        case WM_APP_TRAYNOTIFY: {
            switch (LOWORD(lParam)) {
                case WM_RBUTTONUP:
                case WM_CONTEXTMENU: {
                    POINT pt;
                    GetCursorPos(&pt);
                    ShowContextMenu(hWnd, pt);
                    break;
                }
            }
            return 0;
        }

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case ID_MENU_STYLE_BAR:
                    g_overlayWidget.SetStyle(OverlayStyle::MicroBar);
                    SaveStyle(OverlayStyle::MicroBar);
                    break;
                case ID_MENU_STYLE_SPARK:
                    g_overlayWidget.SetStyle(OverlayStyle::Sparkline);
                    SaveStyle(OverlayStyle::Sparkline);
                    break;
                case ID_MENU_INTERVAL_1S:
                    g_hwMonitor.SetInterval(1000);
                    SaveInterval(1000);
                    break;
                case ID_MENU_INTERVAL_2S:
                    g_hwMonitor.SetInterval(2000);
                    SaveInterval(2000);
                    break;
                case ID_MENU_INTERVAL_5S:
                    g_hwMonitor.SetInterval(5000);
                    SaveInterval(5000);
                    break;
                case ID_MENU_STARTUP:
                    ToggleAutoStart();
                    break;
                case ID_MENU_EXIT:
                    DestroyWindow(hWnd);
                    break;
            }
            return 0;
        }

        case WM_POWERBROADCAST: {
            switch (wParam) {
                case PBT_APMSUSPEND: {
                    g_systemSuspended = true;
                    UpdatePowerPauseState();
                    break;
                }
                case PBT_APMRESUMEAUTOMATIC:
                case PBT_APMRESUMESUSPEND: {
                    bool wasSuspended = g_systemSuspended;
                    g_systemSuspended = false;
                    // Allow GPU driver ~3.5s to settle after wake before cleanly re-initializing NVML
                    g_hwMonitor.ScheduleGpuRecovery(3500, true);
                    UpdatePowerPauseState();
                    if (wasSuspended) {
                        g_overlayWidget.Reposition();
                    }
                    break;
                }
                case PBT_POWERSETTINGCHANGE: {
                    const auto* pbs = reinterpret_cast<const POWERBROADCAST_SETTING*>(lParam);
                    if (pbs && IsEqualGUID(pbs->PowerSetting, K_GUID_CONSOLE_DISPLAY_STATE) &&
                        pbs->DataLength >= sizeof(DWORD)) {
                        DWORD displayState = *reinterpret_cast<const DWORD*>(pbs->Data);
                        bool isOff = (displayState == 0);
                        if (isOff != g_displayPoweredOff) {
                            g_displayPoweredOff = isOff;
                            if (!isOff) {
                                // Transitioned from display OFF -> ON: settle GPU driver before resuming NVML
                                g_hwMonitor.ScheduleGpuRecovery(3500, true);
                            }
                            UpdatePowerPauseState();
                            if (!isOff) {
                                g_overlayWidget.Reposition();
                            }
                        }
                    }
                    break;
                }
            }
            return TRUE;
        }

        case WM_DISPLAYCHANGE: {
            // Display topology change or post-TDR recovery: pause GPU polling briefly and cleanly re-init NVML
            g_hwMonitor.ScheduleGpuRecovery(3000, true);
            g_overlayWidget.RefreshTheme();
            g_overlayWidget.Reposition();
            return 0;
        }

        case WM_SETTINGCHANGE: {
            g_overlayWidget.RefreshTheme();
            g_overlayWidget.Reposition();
            return 0;
        }

        case WM_DESTROY: {
            if (g_hDisplayPowerNotify) {
                UnregisterPowerSettingNotification(g_hDisplayPowerNotify);
                g_hDisplayPowerNotify = nullptr;
            }
            if (g_hSuspendNotify) {
                UnregisterSuspendResumeNotification(g_hSuspendNotify);
                g_hSuspendNotify = nullptr;
            }
            g_hwMonitor.Stop();
            g_overlayWidget.Destroy();
            RemoveTrayIcon();
            PostQuitMessage(0);
            return 0;
        }

        default:
            return DefWindowProcW(hWnd, message, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPWSTR /*lpCmdLine*/, int /*nCmdShow*/) {
    // Single instance mutex
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\HardwareTaskbar_Instance_Mutex_98D2E1");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr,
                    L"Hardware Taskbar Monitor is already active on the Taskbar.",
                    L"Hardware Taskbar Monitor",
                    MB_OK | MB_ICONINFORMATION);
        if (hMutex) {
            CloseHandle(hMutex);
        }
        return 0;
    }

    const wchar_t CLASS_NAME[] = L"HardwareTaskbar_HiddenControlClass";

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.lpszClassName = CLASS_NAME;

    if (!RegisterClassExW(&wc)) {
        if (hMutex) {
            CloseHandle(hMutex);
        }
        return 1;
    }

    HWND hWnd = CreateWindowExW(
        0,
        CLASS_NAME,
        L"Hardware Taskbar Controller",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        0, 0,
        nullptr, nullptr,
        hInstance, nullptr
    );

    if (!hWnd) {
        if (hMutex) {
            CloseHandle(hMutex);
        }
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (hMutex) {
        CloseHandle(hMutex);
    }

    return static_cast<int>(msg.wParam);
}
