#include "OverlayWidget.hpp"
#include <algorithm>
#include <cmath>
#include <vector>
#include <shellapi.h>
#include <dwmapi.h>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {
    OverlayWidget* g_pWidget = nullptr;

    Gdiplus::REAL GetValueFontSizePx(int widgetH, float scale) {
        return (widgetH <= 24) ? (10.0f * scale) : (11.5f * scale);
    }

    Gdiplus::REAL GetSubFontSizePx(int widgetH, float scale) {
        return (widgetH <= 24) ? (9.5f * scale) : (11.0f * scale);
    }

    void ConfigureTextFormat(Gdiplus::StringFormat& sf) {
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetFormatFlags(sf.GetFormatFlags() |
                          Gdiplus::StringFormatFlagsNoWrap |
                          Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
    }

    void AddRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        if (r * 2.0f > w) r = w / 2.0f;
        if (r * 2.0f > h) r = h / 2.0f;
        if (r <= 0.1f) {
            path.AddRectangle(Gdiplus::RectF(x, y, w, h));
            return;
        }
        float d = r * 2.0f;
        path.AddArc(x, y, d, d, 180.0f, 90.0f);
        path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
        path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
        path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
        path.CloseFigure();
    }

    void DrawCpuIcon(Gdiplus::Graphics& g, float x, float y, float s, const Gdiplus::Color& color) {
        float stroke = std::max(0.75f, s * 0.056f);
        Gdiplus::Pen pen(color, stroke);
        Gdiplus::SolidBrush brush(color);

        // Outer AM5 delidded package frame
        float ins = s * 0.07f;
        float bw = s - ins * 2.0f;
        float bh = s - ins * 2.0f;
        Gdiplus::GraphicsPath outer;
        AddRoundedRect(outer, x + ins, y + ins, bw, bh, s * 0.10f);
        g.DrawPath(&pen, &outer);

        // Inner recessed PCB border
        float ins2 = s * 0.19f;
        float bw2 = s - ins2 * 2.0f;
        float bh2 = s - ins2 * 2.0f;
        Gdiplus::Pen innerPen(Gdiplus::Color(115, color.GetR(), color.GetG(), color.GetB()),
                              std::max(0.65f, stroke * 0.75f));
        Gdiplus::GraphicsPath inner;
        AddRoundedRect(inner, x + ins2, y + ins2, bw2, bh2, s * 0.06f);
        g.DrawPath(&innerPen, &inner);

        // Pin-1 corner orientation dot
        float d = s * 0.038f;
        g.FillEllipse(&brush, x + ins + s * 0.075f - d, y + ins + s * 0.075f - d, d * 2.0f, d * 2.0f);

        // 1 IOD (top) + 2 CCDs (bottom) silicon dies
        Gdiplus::SolidBrush dieBrush(Gdiplus::Color(235, color.GetR(), color.GetG(), color.GetB()));
        float bx = x + ins2;
        float by = y + ins2;
        float r = std::max(0.4f, bw2 * 0.03f);

        float iodW = bw2 * 0.42f;
        float iodH = bh2 * 0.27f;
        float iodX = bx + (bw2 - iodW) * 0.5f;
        float iodY = by + bh2 * 0.15f;

        float ccdGap = std::max(1.2f, bw2 * 0.075f);
        float ccdW = bw2 * 0.31f;
        float ccdH = bh2 * 0.23f;
        float totalCcdW = ccdW * 2.0f + ccdGap;
        float ccdX1 = bx + (bw2 - totalCcdW) * 0.5f;
        float ccdX2 = ccdX1 + ccdW + ccdGap;
        float ccdY = by + bh2 * 0.58f;

        Gdiplus::GraphicsPath pIod, pC1, pC2;
        AddRoundedRect(pIod, iodX, iodY, iodW, iodH, r);
        AddRoundedRect(pC1, ccdX1, ccdY, ccdW, ccdH, r);
        AddRoundedRect(pC2, ccdX2, ccdY, ccdW, ccdH, r);
        g.FillPath(&dieBrush, &pIod);
        g.FillPath(&dieBrush, &pC1);
        g.FillPath(&dieBrush, &pC2);
    }

    void DrawRamIcon(Gdiplus::Graphics& g, float x, float y, float w, float h, const Gdiplus::Color& color) {
        float stroke = std::max(0.75f, h * 0.056f);
        Gdiplus::Pen pen(color, stroke);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        Gdiplus::SolidBrush brush(color);

        // Wide DIMM PCB body
        float bx = x + h * 0.04f;
        float by = y + h * 0.16f;
        float bw = w - h * 0.08f;
        float bh = h * 0.48f;
        Gdiplus::GraphicsPath body;
        AddRoundedRect(body, bx, by, bw, bh, h * 0.09f);
        g.DrawPath(&pen, &body);

        // 4 crisp DRAM IC chips
        float chipW = bw * 0.12f;
        float chipH = bh * 0.44f;
        float chipY = by + (bh - chipH) * 0.5f;
        for (int i = 0; i < 4; ++i) {
            g.FillRectangle(&brush, bx + bw * 0.12f + i * (bw * 0.213f), chipY, chipW, chipH);
        }

        // Bottom contact pins split by center DIMM key notch
        float py1 = by + bh + h * 0.04f;
        float py2 = by + bh + h * 0.21f;
        for (float f : { 0.17f, 0.34f, 0.66f, 0.83f }) {
            g.DrawLine(&pen, bx + bw * f, py1, bx + bw * f, py2);
        }
        g.DrawLine(&pen, bx + bw * 0.47f, by + bh, bx + bw * 0.53f, by + bh);
    }

    void DrawGpuIcon(Gdiplus::Graphics& g, float x, float y, float w, float h, const Gdiplus::Color& color) {
        constexpr float PI = 3.14159265f;
        float stroke = std::max(0.75f, h * 0.056f);
        Gdiplus::Pen pen(color, stroke);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        Gdiplus::SolidBrush brush(color);

        // Left I/O bracket with top lip
        float brX = x + h * 0.14f;
        g.DrawLine(&pen, x + h * 0.02f, y + h * 0.14f, brX, y + h * 0.14f);
        g.DrawLine(&pen, brX, y + h * 0.14f, brX, y + h * 0.90f);

        // Wide rounded GPU shroud
        float cx = brX + h * 0.04f;
        float cy = y + h * 0.12f;
        float cw = w - (cx - x) - h * 0.04f;
        float ch = h * 0.62f;
        Gdiplus::GraphicsPath body;
        AddRoundedRect(body, cx, cy, cw, ch, ch * 0.22f);
        g.DrawPath(&pen, &body);

        // Dual 3-blade fans positioned close to left/right shroud edges with open middle gap
        float fy = cy + ch * 0.50f;
        float r = ch * 0.39f;
        float edgePad = cw * 0.05f;
        float fx1 = cx + edgePad + r;
        float fx2 = cx + cw - edgePad - r;

        auto drawFan = [&](float fx) {
            g.DrawEllipse(&pen, fx - r, fy - r, r * 2.0f, r * 2.0f);

            Gdiplus::Pen bladePen(Gdiplus::Color(215, color.GetR(), color.GetG(), color.GetB()),
                                  std::max(0.70f, stroke * 0.85f));
            bladePen.SetStartCap(Gdiplus::LineCapRound);
            bladePen.SetEndCap(Gdiplus::LineCapRound);
            float innerR = r * 0.28f;
            float outerR = r * 0.88f;
            for (int i = 0; i < 3; ++i) {
                float a = (2.0f * PI * i) / 3.0f + 0.35f;
                float a2 = a + 0.32f;
                g.DrawLine(&bladePen,
                           fx + std::cos(a) * innerR, fy + std::sin(a) * innerR,
                           fx + std::cos(a2) * outerR, fy + std::sin(a2) * outerR);
            }

            float hub = std::max(0.75f, r * 0.23f);
            g.FillEllipse(&brush, fx - hub, fy - hub, hub * 2.0f, hub * 2.0f);
        };

        drawFan(fx1);
        drawFan(fx2);

        // Bottom PCIe connector + small retention notch
        float pcieY = cy + ch + h * 0.11f;
        float pcieX1 = cx + cw * 0.12f;
        float pcieX2 = cx + cw * 0.44f;
        g.DrawLine(&pen, pcieX1, pcieY, pcieX2, pcieY);
        g.DrawLine(&pen, pcieX1, cy + ch, pcieX1, pcieY);
        g.DrawLine(&pen, pcieX2, cy + ch, pcieX2, pcieY);
        g.DrawLine(&pen, pcieX2 + h * 0.08f, pcieY, pcieX2 + h * 0.14f, pcieY);
    }

    void PushHistory(std::deque<float>& history, float value, size_t maxSize) {
        float clamped = std::clamp(value, 0.0f, 1.0f);
        history.push_back(clamped);
        if (history.size() == 1) {
            history.push_back(clamped);
        }
        while (history.size() > maxSize) {
            history.pop_front();
        }
    }
}

OverlayWidget::OverlayWidget() {
    g_pWidget = this;
}

OverlayWidget::~OverlayWidget() {
    Destroy();
    if (g_pWidget == this) {
        g_pWidget = nullptr;
    }
}

bool OverlayWidget::IsWindowAbove(HWND hWndAbove, HWND hWndBelow) {
    if (!hWndAbove || !hWndBelow || hWndAbove == hWndBelow) return false;
    HWND hCur = GetWindow(hWndAbove, GW_HWNDNEXT);
    while (hCur) {
        if (hCur == hWndBelow) return true;
        hCur = GetWindow(hCur, GW_HWNDNEXT);
    }
    return false;
}

bool OverlayWidget::IsFullScreenActive() const {
    // 1. Shell API user notification state check (detects exclusive D3D fullscreen games and presentation mode)
    QUERY_USER_NOTIFICATION_STATE state;
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        if (state == QUNS_BUSY ||
            state == QUNS_RUNNING_D3D_FULL_SCREEN ||
            state == QUNS_PRESENTATION_MODE) {
            return true;
        }
    }

    // 2. Check foreground window bounds against monitor rect (detects borderless windowed games, F11 browser, media players)
    HWND hWndFg = GetForegroundWindow();
    if (!hWndFg || hWndFg == m_hWnd) {
        return false;
    }

    if (hWndFg == GetDesktopWindow() || hWndFg == GetShellWindow()) {
        return false;
    }

    wchar_t className[256] = {};
    if (GetClassNameW(hWndFg, className, 256)) {
        if (wcscmp(className, L"Progman") == 0 ||
            wcscmp(className, L"WorkerW") == 0 ||
            wcscmp(className, L"Shell_TrayWnd") == 0 ||
            wcscmp(className, L"Shell_SecondaryTrayWnd") == 0 ||
            wcscmp(className, L"Windows.UI.Core.CoreWindow") == 0) {
            return false;
        }
    }

    HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    HMONITOR hMonFg = MonitorFromWindow(hWndFg, MONITOR_DEFAULTTONULL);
    HMONITOR hMonTaskbar = MonitorFromWindow(hTaskbar ? hTaskbar : m_hWnd, MONITOR_DEFAULTTONEAREST);

    if (hMonFg && hMonFg == hMonTaskbar) {
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(hMonFg, &mi)) {
            RECT rcFg = {};
            if (GetWindowRect(hWndFg, &rcFg)) {
                // Window covers or exceeds the taskbar's monitor
                if (rcFg.left <= mi.rcMonitor.left &&
                    rcFg.top <= mi.rcMonitor.top &&
                    rcFg.right >= mi.rcMonitor.right &&
                    rcFg.bottom >= mi.rcMonitor.bottom) {

                    if (IsWindowVisible(hWndFg) && !IsIconic(hWndFg)) {
                        DWORD cloaked = 0;
                        DwmGetWindowAttribute(hWndFg, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
                        if (!cloaked) {
                            return true;
                        }
                    }
                }
            }
        }
    }

    return false;
}

void OverlayWidget::SetFullscreenCallback(std::function<void(bool)> callback) {
    m_onFullscreenChanged = std::move(callback);
}

void OverlayWidget::CheckFullscreenState() {
    if (!m_hWnd || !IsWindow(m_hWnd)) {
        return;
    }

    bool isFS = IsFullScreenActive();
    if (isFS && !m_hiddenForFullscreen) {
        m_hiddenForFullscreen = true;
        ShowWindow(m_hWnd, SW_HIDE);
        if (m_onFullscreenChanged) {
            m_onFullscreenChanged(true);
        }
    } else if (!isFS && m_hiddenForFullscreen) {
        m_hiddenForFullscreen = false;
        if (m_onFullscreenChanged) {
            m_onFullscreenChanged(false);
        }
        ShowWindow(m_hWnd, SW_SHOWNOACTIVATE);
        Reposition();
    }
}

bool OverlayWidget::Initialize(HINSTANCE hInstance, HWND hWndNotifyTarget) {
    m_hInstance = hInstance;
    m_hWndNotifyTarget = hWndNotifyTarget;

    // Initialize GDI+
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    if (Gdiplus::GdiplusStartup(&m_gdiplusToken, &gdiplusStartupInput, nullptr) == Gdiplus::Ok) {
        m_gdiplusInitialized = true;
    }

    // Register overlay window class (no CS_HREDRAW / CS_VREDRAW, no background brush to prevent any background erase)
    const wchar_t CLASS_NAME[] = L"HardwareTaskbar_OverlayWidgetClass";
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = 0;
    wc.lpfnWndProc = OverlayWidget::WndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = nullptr;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);

    RegisterClassExW(&wc);

    // Locate Shell_TrayWnd to set it as the owner window
    HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);

    // Create the overlay as an OWNED WS_POPUP window:
    // In Win32, passing hTaskbar as hWndParent for a WS_POPUP window sets Shell_TrayWnd as its owner.
    // The OS window manager strictly guarantees that an owned window stays ABOVE its owner in Z-order,
    // preventing the taskbar from hiding the overlay when the user clicks anywhere on the taskbar.
    m_hWnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        CLASS_NAME,
        L"Hardware Taskbar Overlay",
        WS_POPUP,
        0, 0, 0, 0,
        hTaskbar, nullptr, hInstance, this
    );

    if (!m_hWnd) {
        return false;
    }

    if (hTaskbar) {
        SetWindowLongPtrW(m_hWnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(hTaskbar));
    }

    // Hook only exact foreground focus and window location change events (avoid subscribing to all intermediate events)
    m_hForegroundHook = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND,
        EVENT_SYSTEM_FOREGROUND,
        nullptr,
        &OverlayWidget::WinEventProc,
        0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
    );
    m_hLocationHook = SetWinEventHook(
        EVENT_OBJECT_LOCATIONCHANGE,
        EVENT_OBJECT_LOCATIONCHANGE,
        nullptr,
        &OverlayWidget::WinEventProc,
        0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
    );

    // Detect initial Windows taskbar light/dark theme
    m_lightTheme = QuerySystemLightTaskbar();

    // Initial render and display
    Render(true);
    ShowWindow(m_hWnd, SW_SHOWNOACTIVATE);

    // Immediately verify if fullscreen is already active (e.g. game already running)
    CheckFullscreenState();

    return true;
}

void OverlayWidget::Destroy() {
    if (m_hForegroundHook) {
        UnhookWinEvent(m_hForegroundHook);
        m_hForegroundHook = nullptr;
    }

    if (m_hLocationHook) {
        UnhookWinEvent(m_hLocationHook);
        m_hLocationHook = nullptr;
    }

    ReleaseSurface();

    if (m_hWnd && IsWindow(m_hWnd)) {
        DestroyWindow(m_hWnd);
        m_hWnd = nullptr;
    }

    if (m_gdiplusInitialized) {
        Gdiplus::GdiplusShutdown(m_gdiplusToken);
        m_gdiplusInitialized = false;
    }
}

bool OverlayWidget::QuerySystemLightTaskbar() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD value = 0;
        DWORD size = sizeof(value);
        DWORD type = 0;
        LONG res = RegQueryValueExW(hKey, L"SystemUsesLightTheme", nullptr, &type,
                                    reinterpret_cast<LPBYTE>(&value), &size);
        RegCloseKey(hKey);
        if (res == ERROR_SUCCESS && type == REG_DWORD) {
            return (value != 0);
        }
    }
    return false;
}

void OverlayWidget::SetStyle(OverlayStyle style) {
    if (m_style == style) {
        return;
    }
    m_style = style;
    if (!m_hiddenForFullscreen) {
        Render(false);
    }
}

void OverlayWidget::RefreshTheme() {
    bool isLight = QuerySystemLightTaskbar();
    if (isLight != m_lightTheme) {
        m_lightTheme = isLight;
        if (!m_hiddenForFullscreen) {
            Render(false);
        }
    }
}

void OverlayWidget::ComputeLayout(int widgetH, float scale, SegmentLayout& layout) const {
    const float iconSize = std::round(15.0f * scale);
    const float cpuIconSize = std::round(16.0f * scale);
    const float ramIconW = std::round(iconSize * 1.33f);
    const float gpuIconW = std::round(iconSize * 1.58f);
    const float iconGap = std::round(4.5f * scale);
    const float outerPad = std::round(9.0f * scale);
    const float segPad = std::round(7.0f * scale);
    const float divW = std::max(1.0f, std::round(1.0f * scale));
    const float textSafety = std::ceil(2.0f * scale);
    const float gpuTempGap = std::round(4.0f * scale);

    float cpuValW = 30.0f * scale;
    float ramValW = 30.0f * scale;
    float gpuPctW = 30.0f * scale;
    float gpuTempW = 28.0f * scale;

    if (m_gdiplusInitialized) {
        Gdiplus::Bitmap measureBmp(1, 1, PixelFormat32bppPARGB);
        Gdiplus::Graphics g(&measureBmp);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        Gdiplus::Font fontVal(L"Segoe UI", GetValueFontSizePx(widgetH, scale), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        ConfigureTextFormat(sf);

        auto measureWidth = [&](const std::wstring& text, const Gdiplus::Font& font) -> float {
            Gdiplus::RectF bounds;
            g.MeasureString(text.c_str(), -1, &font, Gdiplus::PointF(0.0f, 0.0f), &sf, &bounds);
            return std::ceil(bounds.Width);
        };

        // Fixed segment widths sized for: CPU 100%, RAM 100%, GPU 100% 99°C (or "--" if unavailable)
        float maxPctW = measureWidth(L"100%", fontVal) + textSafety;
        cpuValW = maxPctW;
        ramValW = maxPctW;

        if (m_lastMetrics.gpu.isAvailable) {
            gpuPctW = maxPctW;
            gpuTempW = measureWidth(L"99°C", fontVal) + textSafety;
        } else {
            gpuPctW = measureWidth(L"--", fontVal) + textSafety;
            gpuTempW = 0.0f;
        }
    }

    layout.iconSize = iconSize;
    layout.cpuIconSize = cpuIconSize;
    layout.ramIconW = ramIconW;
    layout.gpuIconW = gpuIconW;
    layout.iconGap = iconGap;
    layout.cpuValW = cpuValW;
    layout.ramValW = ramValW;
    layout.gpuPctW = gpuPctW;
    layout.gpuTempGap = (gpuTempW > 0.0f) ? gpuTempGap : 0.0f;
    layout.gpuTempW = gpuTempW;
    layout.divW = divW;

    layout.cpuSegW = cpuIconSize + iconGap + cpuValW;
    layout.ramSegW = ramIconW + iconGap + ramValW;
    layout.gpuSegW = gpuIconW + iconGap + gpuPctW + layout.gpuTempGap + gpuTempW;

    float x = outerPad;
    layout.cpuX = x;
    x += layout.cpuSegW + segPad;

    layout.div1X = x;
    x += layout.divW + segPad;

    layout.ramX = x;
    x += layout.ramSegW + segPad;

    layout.div2X = x;
    x += layout.divW + segPad;

    layout.gpuX = x;
    x += layout.gpuSegW + outerPad;

    layout.totalWidth = static_cast<int>(std::ceil(x));
}

bool OverlayWidget::CalculateBounds(int& widgetX, int& widgetY, int& width, int& widgetH,
                                    RECT& rcTaskbar, RECT& rcNotify, SegmentLayout& layout) {
    HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!hTaskbar || !IsWindowVisible(hTaskbar)) {
        return false;
    }

    if (!GetWindowRect(hTaskbar, &rcTaskbar)) {
        return false;
    }

    UINT dpi = GetDpiForWindow(m_hWnd);
    if (dpi == 0) dpi = 96;
    float scale = static_cast<float>(dpi) / 96.0f;

    int height = static_cast<int>(m_baseHeight * scale);

    int taskbarH = rcTaskbar.bottom - rcTaskbar.top;
    widgetH = std::min(height, taskbarH - 4);
    if (widgetH < 22) widgetH = 22;

    if (!m_hasCachedLayout ||
        m_cachedLayoutH != widgetH ||
        m_cachedLayoutDpi != dpi ||
        m_cachedLayoutGpuAvail != m_lastMetrics.gpu.isAvailable) {
        ComputeLayout(widgetH, scale, m_cachedLayout);
        m_cachedLayoutH = widgetH;
        m_cachedLayoutDpi = dpi;
        m_cachedLayoutGpuAvail = m_lastMetrics.gpu.isAvailable;
        m_hasCachedLayout = true;
    }

    layout = m_cachedLayout;
    width = layout.totalWidth;

    HWND hTrayNotify = FindWindowExW(hTaskbar, nullptr, L"TrayNotifyWnd", nullptr);
    bool hasNotify = false;
    if (hTrayNotify && IsWindowVisible(hTrayNotify)) {
        if (GetWindowRect(hTrayNotify, &rcNotify)) {
            hasNotify = true;
        }
    }

    widgetY = rcTaskbar.top + (taskbarH - widgetH) / 2;

    if (hasNotify && rcNotify.left > rcTaskbar.left) {
        widgetX = rcNotify.left - width - 8;
    } else {
        widgetX = rcTaskbar.right - width - 12;
    }

    if (widgetX < rcTaskbar.left + 8) {
        widgetX = rcTaskbar.left + 8;
    }

    return true;
}

bool OverlayWidget::EnsureSurface(int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (m_hdcMem && m_hBmp && m_pvBits && m_surfaceW == width && m_surfaceH == height) {
        return true;
    }

    ReleaseSurface();

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) {
        return false;
    }

    m_hdcMem = CreateCompatibleDC(hdcScreen);
    ReleaseDC(nullptr, hdcScreen);
    if (!m_hdcMem) {
        return false;
    }

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // Top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    m_hBmp = CreateDIBSection(m_hdcMem, &bmi, DIB_RGB_COLORS, &m_pvBits, nullptr, 0);
    if (!m_hBmp || !m_pvBits) {
        ReleaseSurface();
        return false;
    }

    m_hOldBmp = SelectObject(m_hdcMem, m_hBmp);
    m_surfaceW = width;
    m_surfaceH = height;
    return true;
}

void OverlayWidget::ReleaseSurface() {
    if (m_hdcMem && m_hOldBmp) {
        SelectObject(m_hdcMem, m_hOldBmp);
        m_hOldBmp = nullptr;
    }
    if (m_hBmp) {
        DeleteObject(m_hBmp);
        m_hBmp = nullptr;
    }
    if (m_hdcMem) {
        DeleteDC(m_hdcMem);
        m_hdcMem = nullptr;
    }
    m_pvBits = nullptr;
    m_surfaceW = 0;
    m_surfaceH = 0;
}

bool OverlayWidget::IsHistoryFlat() const {
    auto isDequeFlat = [](const std::deque<float>& hist) -> bool {
        if (hist.size() < MAX_HISTORY) {
            return false;
        }
        const float latest = hist.back();
        for (float val : hist) {
            if (std::fabs(val - latest) > 1e-5f) {
                return false;
            }
        }
        return true;
    };

    return isDequeFlat(m_cpuHistory) && isDequeFlat(m_ramHistory) && isDequeFlat(m_gpuHistory);
}

void OverlayWidget::UpdateMetrics(const HardwareMetrics& metrics) {
    bool metricsChanged = (!m_hasRenderedMetrics ||
                           metrics.cpu.usagePercent != m_renderedMetrics.cpu.usagePercent ||
                           metrics.ram.usagePercent != m_renderedMetrics.ram.usagePercent ||
                           metrics.gpu.isAvailable != m_renderedMetrics.gpu.isAvailable ||
                           metrics.gpu.utilizationPercent != m_renderedMetrics.gpu.utilizationPercent ||
                           metrics.gpu.temperatureC != m_renderedMetrics.gpu.temperatureC);

    m_lastMetrics = metrics;
    PushHistory(m_cpuHistory, static_cast<float>(metrics.cpu.usagePercent) / 100.0f, MAX_HISTORY);
    PushHistory(m_ramHistory, static_cast<float>(metrics.ram.usagePercent) / 100.0f, MAX_HISTORY);
    PushHistory(m_gpuHistory, metrics.gpu.isAvailable ? (static_cast<float>(metrics.gpu.utilizationPercent) / 100.0f) : 0.0f, MAX_HISTORY);

    CheckFullscreenState();
    if (m_hiddenForFullscreen) {
        return; // Skip rendering layered window while in fullscreen mode to save CPU/GPU cycles
    }

    HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    bool zOrderBroken = (hTaskbar && !IsWindowAbove(m_hWnd, hTaskbar));

    // Skip redundant GDI+ redraw & DWM UpdateLayeredWindow when displayed state hasn't changed
    // (Sparkline keeps sliding until all MAX_HISTORY points stabilize)
    bool needsSparklineSlide = (m_style == OverlayStyle::Sparkline && !IsHistoryFlat());
    if (!m_hasInitialPosition || zOrderBroken || metricsChanged || needsSparklineSlide) {
        Render(zOrderBroken);
    }
}

void OverlayWidget::Reposition() {
    CheckFullscreenState();
    if (m_hiddenForFullscreen) {
        return;
    }
    Render(true);
}

void OverlayWidget::CheckAndReposition() {
    CheckFullscreenState();
    if (m_hiddenForFullscreen) {
        return;
    }

    int widgetX = 0, widgetY = 0, width = 0, widgetH = 0;
    RECT rcTaskbar = {}, rcNotify = {};
    SegmentLayout layout = {};

    if (!CalculateBounds(widgetX, widgetY, width, widgetH, rcTaskbar, rcNotify, layout)) {
        return;
    }

    HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (hTaskbar && m_hWnd) {
        // Ensure Shell_TrayWnd remains the registered owner (in case Explorer restarted)
        HWND hOwner = reinterpret_cast<HWND>(GetWindowLongPtrW(m_hWnd, GWLP_HWNDPARENT));
        if (hOwner != hTaskbar) {
            SetWindowLongPtrW(m_hWnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(hTaskbar));
        }
    }

    // Verify overlay is strictly above Shell_TrayWnd in Z-order
    bool needZOrderFix = (hTaskbar && !IsWindowAbove(m_hWnd, hTaskbar));

    // Check if taskbar coordinates or widget dock coordinates actually changed or Z-order needs self-healing
    bool posChanged = (!m_hasInitialPosition ||
                       needZOrderFix ||
                       widgetX != m_lastPos.x ||
                       widgetY != m_lastPos.y ||
                       width != m_lastSize.cx ||
                       widgetH != m_lastSize.cy);

    if (!posChanged) {
        return;
    }

    // Only reposition when bounds have genuinely changed or Z-order needs self-healing
    m_lastTaskbarRect = rcTaskbar;
    m_lastNotifyRect = rcNotify;
    Render(true);
}

void OverlayWidget::Render(bool positionChanged) {
    if (!m_hWnd || !IsWindow(m_hWnd) || !m_gdiplusInitialized || m_hiddenForFullscreen) {
        return;
    }

    int widgetX = 0, widgetY = 0, width = 0, widgetH = 0;
    RECT rcTaskbar = {}, rcNotify = {};
    SegmentLayout layout = {};
    if (!CalculateBounds(widgetX, widgetY, width, widgetH, rcTaskbar, rcNotify, layout)) {
        return;
    }

    HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (hTaskbar && !IsWindowAbove(m_hWnd, hTaskbar)) {
        positionChanged = true;
    }

    // If initial position hasn't been set yet or coordinates moved, mark positionChanged
    if (!m_hasInitialPosition || widgetX != m_lastPos.x || widgetY != m_lastPos.y ||
        width != m_lastSize.cx || widgetH != m_lastSize.cy) {
        positionChanged = true;
    }

    // Reuse persistent 32-bit PARGB in-memory canvas
    if (!EnsureSurface(width, widgetH)) {
        return;
    }

    {
        Gdiplus::Bitmap bmp(width, widgetH, width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(m_pvBits));
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));

        UINT dpi = GetDpiForWindow(m_hWnd);
        if (dpi == 0) dpi = 96;
        float scale = static_cast<float>(dpi) / 96.0f;

        // 1. Original clean semi-transparent pill background (#141720 ~86% opacity in dark mode)
        Gdiplus::REAL r = 7.0f * scale;
        if (r > widgetH / 2.0f) r = widgetH / 2.0f;
        Gdiplus::REAL w = static_cast<Gdiplus::REAL>(width);
        Gdiplus::REAL h = static_cast<Gdiplus::REAL>(widgetH);

        Gdiplus::GraphicsPath pillPath;
        AddRoundedRect(pillPath, 0.5f, 0.5f, w - 1.0f, h - 1.0f, r);

        if (!m_lightTheme) {
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(220, 20, 23, 32));
            g.FillPath(&bgBrush, &pillPath);

            Gdiplus::Pen borderPen(Gdiplus::Color(38, 255, 255, 255), 1.0f);
            g.DrawPath(&borderPen, &pillPath);
        } else {
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(228, 244, 247, 252));
            g.FillPath(&bgBrush, &pillPath);

            Gdiplus::Pen borderPen(Gdiplus::Color(36, 15, 23, 42), 1.0f);
            g.DrawPath(&borderPen, &pillPath);
        }

        // Fixed accent colors per component (adapted to light/dark taskbar contrast)
        Gdiplus::Color cpuAccent = m_lightTheme ? Gdiplus::Color(255, 217, 119, 6)  : Gdiplus::Color(255, 251, 146, 60);
        Gdiplus::Color ramAccent = m_lightTheme ? Gdiplus::Color(255, 37, 99, 235)  : Gdiplus::Color(255, 96, 165, 250);
        Gdiplus::Color gpuAccent = m_lastMetrics.gpu.isAvailable
            ? (m_lightTheme ? Gdiplus::Color(255, 5, 150, 105) : Gdiplus::Color(255, 52, 211, 153))
            : (m_lightTheme ? Gdiplus::Color(200, 100, 116, 139) : Gdiplus::Color(200, 148, 163, 184));

        Gdiplus::Color valColor = m_lightTheme ? Gdiplus::Color(255, 15, 23, 42)  : Gdiplus::Color(255, 241, 245, 249);
        Gdiplus::Color subColor = m_lightTheme ? Gdiplus::Color(245, 38, 50, 68)  : Gdiplus::Color(245, 206, 218, 232);

        // 2. Option B: Mini Sparklines behind each segment
        if (m_style == OverlayStyle::Sparkline) {
            g.SetClip(&pillPath);

            auto drawSparkline = [&](float sx, float sw, const std::deque<float>& hist, const Gdiplus::Color& accent) {
                if (hist.size() < 2) return;
                float topY = h * 0.36f;
                float botY = h - 2.0f * scale;
                float spanY = botY - topY;

                std::vector<Gdiplus::PointF> pts;
                pts.reserve(hist.size());
                for (size_t i = 0; i < hist.size(); ++i) {
                    float t = static_cast<float>(i) / static_cast<float>(hist.size() - 1);
                    float px = sx + t * sw;
                    float py = botY - std::clamp(hist[i], 0.04f, 1.0f) * spanY;
                    pts.push_back(Gdiplus::PointF(px, py));
                }

                Gdiplus::GraphicsPath areaPath;
                areaPath.AddLine(pts.front().X, botY, pts.front().X, pts.front().Y);
                areaPath.AddLines(pts.data(), static_cast<INT>(pts.size()));
                areaPath.AddLine(pts.back().X, pts.back().Y, pts.back().X, botY);
                areaPath.CloseFigure();

                Gdiplus::LinearGradientBrush fillBrush(
                    Gdiplus::PointF(0.0f, topY), Gdiplus::PointF(0.0f, botY),
                    Gdiplus::Color(m_lightTheme ? 48 : 44, accent.GetR(), accent.GetG(), accent.GetB()),
                    Gdiplus::Color(4, accent.GetR(), accent.GetG(), accent.GetB()));
                g.FillPath(&fillBrush, &areaPath);

                Gdiplus::Pen linePen(
                    Gdiplus::Color(m_lightTheme ? 120 : 115, accent.GetR(), accent.GetG(), accent.GetB()),
                    std::max(1.0f, 1.15f * scale));
                linePen.SetLineJoin(Gdiplus::LineJoinRound);
                g.DrawLines(&linePen, pts.data(), static_cast<INT>(pts.size()));
            };

            drawSparkline(layout.cpuX - 2.0f * scale, layout.cpuSegW + 4.0f * scale, m_cpuHistory, cpuAccent);
            drawSparkline(layout.ramX - 2.0f * scale, layout.ramSegW + 4.0f * scale, m_ramHistory, ramAccent);
            if (m_lastMetrics.gpu.isAvailable) {
                drawSparkline(layout.gpuX - 2.0f * scale, layout.gpuSegW + 4.0f * scale, m_gpuHistory, gpuAccent);
            }

            g.ResetClip();
        }

        // 3. Faded 1px vertical vector dividers
        auto drawDivider = [&](float dx) {
            float dy1 = h * 0.24f;
            float dy2 = h * 0.76f;
            Gdiplus::Color cMid = m_lightTheme ? Gdiplus::Color(48, 15, 23, 42) : Gdiplus::Color(52, 255, 255, 255);
            Gdiplus::Color cEnd = m_lightTheme ? Gdiplus::Color(0, 15, 23, 42)  : Gdiplus::Color(0, 255, 255, 255);
            Gdiplus::LinearGradientBrush divBrush(Gdiplus::PointF(dx, dy1), Gdiplus::PointF(dx, dy2), cEnd, cEnd);
            Gdiplus::Color colors[3] = { cEnd, cMid, cEnd };
            Gdiplus::REAL positions[3] = { 0.0f, 0.5f, 1.0f };
            divBrush.SetInterpolationColors(colors, positions, 3);
            Gdiplus::Pen divPen(&divBrush, layout.divW);
            g.DrawLine(&divPen, dx + layout.divW * 0.5f, dy1, dx + layout.divW * 0.5f, dy2);
        };
        drawDivider(layout.div1X);
        drawDivider(layout.div2X);

        // 4. Option A: Micro Progress Bar helper (2px rounded, balanced top/bottom margin)
        const float vertPad = std::round(3.5f * scale);
        const float barH = std::max(2.0f, std::round(2.0f * scale));
        const float barY = h - vertPad - barH;

        auto drawMicroBar = [&](float bx, float bw, uint32_t pct, const Gdiplus::Color& accent) {
            float br = barH * 0.5f;

            Gdiplus::GraphicsPath track;
            AddRoundedRect(track, bx, barY, bw, barH, br);
            Gdiplus::SolidBrush trackBrush(m_lightTheme ? Gdiplus::Color(28, 15, 23, 42) : Gdiplus::Color(30, 255, 255, 255));
            g.FillPath(&trackBrush, &track);

            float fillW = std::max(barH, bw * (std::clamp(static_cast<float>(pct), 0.0f, 100.0f) / 100.0f));
            Gdiplus::GraphicsPath fill;
            AddRoundedRect(fill, bx, barY, fillW, barH, br);
            Gdiplus::SolidBrush fillBrush(accent);
            g.FillPath(&fillBrush, &fill);
        };

        // 5. Typography & Icons
        Gdiplus::Font fontVal(L"Segoe UI", GetValueFontSizePx(widgetH, scale), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush valBrush(valColor);
        Gdiplus::SolidBrush subBrush(subColor);

        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        ConfigureTextFormat(sf);

        // Balanced vertical alignment:
        // - MicroBar mode: equal top margin (vertPad to icon top) and bottom margin (bar bottom to pill bottom)
        // - Sparkline mode: centered vertically in the pill
        float iconY = (m_style == OverlayStyle::MicroBar)
                      ? vertPad
                      : ((h - layout.iconSize) * 0.5f);
        float cpuIconY = iconY - (layout.cpuIconSize - layout.iconSize) * 0.5f;
        float contentCenterY = iconY + layout.iconSize * 0.5f;
        float textRectH = layout.iconSize + 4.0f * scale;
        float textRectY = (contentCenterY + 0.4f * scale) - textRectH * 0.5f;

        // CPU Segment (AM5 Delidded 1 IOD + 2 CCD)
        DrawCpuIcon(g, layout.cpuX, cpuIconY, layout.cpuIconSize, cpuAccent);
        std::wstring cpuStr = std::to_wstring(m_lastMetrics.cpu.usagePercent) + L"%";
        g.DrawString(cpuStr.c_str(), -1, &fontVal,
                     Gdiplus::RectF(layout.cpuX + layout.cpuIconSize + layout.iconGap, textRectY, layout.cpuValW, textRectH),
                     &sf, &valBrush);
        if (m_style == OverlayStyle::MicroBar) {
            drawMicroBar(layout.cpuX, layout.cpuSegW, m_lastMetrics.cpu.usagePercent, cpuAccent);
        }

        // RAM Segment (Wide DIMM Stick)
        DrawRamIcon(g, layout.ramX, iconY, layout.ramIconW, layout.iconSize, ramAccent);
        std::wstring ramStr = std::to_wstring(m_lastMetrics.ram.usagePercent) + L"%";
        g.DrawString(ramStr.c_str(), -1, &fontVal,
                     Gdiplus::RectF(layout.ramX + layout.ramIconW + layout.iconGap, textRectY, layout.ramValW, textRectH),
                     &sf, &valBrush);
        if (m_style == OverlayStyle::MicroBar) {
            drawMicroBar(layout.ramX, layout.ramSegW, m_lastMetrics.ram.usagePercent, ramAccent);
        }

        // GPU Segment (Wide dual-fan Icon + % + Temp matching % font, size, weight & brightness)
        DrawGpuIcon(g, layout.gpuX, iconY, layout.gpuIconW, layout.iconSize, gpuAccent);
        if (m_lastMetrics.gpu.isAvailable) {
            std::wstring gpuPctStr = std::to_wstring(m_lastMetrics.gpu.utilizationPercent) + L"%";
            g.DrawString(gpuPctStr.c_str(), -1, &fontVal,
                         Gdiplus::RectF(layout.gpuX + layout.gpuIconW + layout.iconGap, textRectY, layout.gpuPctW, textRectH),
                         &sf, &valBrush);
            if (m_lastMetrics.gpu.temperatureC > 0) {
                std::wstring gpuTempStr = std::to_wstring(m_lastMetrics.gpu.temperatureC) + L"°C";
                g.DrawString(gpuTempStr.c_str(), -1, &fontVal,
                             Gdiplus::RectF(layout.gpuX + layout.gpuIconW + layout.iconGap + layout.gpuPctW + layout.gpuTempGap,
                                            textRectY, layout.gpuTempW, textRectH),
                             &sf, &valBrush);
            }
            if (m_style == OverlayStyle::MicroBar) {
                drawMicroBar(layout.gpuX, layout.gpuSegW, m_lastMetrics.gpu.utilizationPercent, gpuAccent);
            }
        } else {
            g.DrawString(L"--", -1, &fontVal,
                         Gdiplus::RectF(layout.gpuX + layout.gpuIconW + layout.iconGap, textRectY, layout.gpuPctW, textRectH),
                         &sf, &subBrush);
        }
    }

    POINT ptSrc = { 0, 0 };
    SIZE szDest = { width, widgetH };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };

    if (positionChanged) {
        // Only call SetWindowPos when actual coordinates have changed or Z-order is being restored
        m_explicitlyMoving = true;
        SetWindowPos(m_hWnd, HWND_TOPMOST, widgetX, widgetY, width, widgetH,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        m_explicitlyMoving = false;

        POINT ptDest = { widgetX, widgetY };
        UpdateLayeredWindow(m_hWnd, NULL, &ptDest, &szDest, m_hdcMem, &ptSrc, 0, &blend, ULW_ALPHA);

        m_lastPos = ptDest;
        m_lastSize = szDest;
        m_lastTaskbarRect = rcTaskbar;
        m_lastNotifyRect = rcNotify;
        m_hasInitialPosition = true;
    } else {
        // Pass NULL for pptDst so DWM does not recalculate desktop window geometry on every tick
        UpdateLayeredWindow(m_hWnd, NULL, NULL, &szDest, m_hdcMem, &ptSrc, 0, &blend, ULW_ALPHA);
    }

    m_renderedMetrics = m_lastMetrics;
    m_hasRenderedMetrics = true;
}

LRESULT CALLBACK OverlayWidget::WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        // Handle WM_NCHITTEST and immediately return HTTRANSPARENT
        case WM_NCHITTEST: {
            return HTTRANSPARENT;
        }

        // Handle WM_MOUSEACTIVATE and return MA_NOACTIVATE
        case WM_MOUSEACTIVATE: {
            return MA_NOACTIVATE;
        }

        // Handle WM_WINDOWPOSCHANGING: if window is not explicitly being moved by our code,
        // prevent unwanted Z-order changes UNLESS the overlay is detected behind Shell_TrayWnd
        case WM_WINDOWPOSCHANGING: {
            auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
            if (wp) {
                wp->flags |= SWP_NOACTIVATE;
                if (!g_pWidget || !g_pWidget->IsExplicitlyMoving()) {
                    HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
                    if (hTaskbar && !IsWindowAbove(hWnd, hTaskbar)) {
                        wp->hwndInsertAfter = HWND_TOPMOST;
                        wp->flags &= ~SWP_NOZORDER;
                    } else {
                        wp->flags |= SWP_NOZORDER;
                    }
                }
            }
            return 0;
        }

        // Handle WM_ERASEBKGND by returning 1 to prevent background erasing
        case WM_ERASEBKGND: {
            return 1;
        }

        // Absorb WM_PAINT completely since window is rendered exclusively via UpdateLayeredWindow
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hWnd, &ps);
            EndPaint(hWnd, &ps);
            return 0;
        }

        case WM_DESTROY: {
            return 0;
        }

        default:
            return DefWindowProcW(hWnd, message, wParam, lParam);
    }
}

void CALLBACK OverlayWidget::WinEventProc(HWINEVENTHOOK /*hHook*/, DWORD event, HWND hwnd,
                                        LONG idObject, LONG idChild,
                                        DWORD /*idEventThread*/, DWORD /*dwmsEventTime*/) {
    if (!g_pWidget) return;

    if (event == EVENT_SYSTEM_FOREGROUND) {
        g_pWidget->CheckFullscreenState();
        HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
        if (hwnd == hTaskbar) {
            g_pWidget->CheckAndReposition();
        }
    } else if (event == EVENT_OBJECT_LOCATIONCHANGE) {
        if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd) {
            return;
        }

        HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
        HWND hNotify = hTaskbar ? FindWindowExW(hTaskbar, nullptr, L"TrayNotifyWnd", nullptr) : nullptr;
        if (hwnd == hTaskbar || hwnd == hNotify) {
            g_pWidget->CheckAndReposition();
            return;
        }

        // Ignore location changes from background windows, tooltips, and animations
        if (hwnd != GetForegroundWindow()) {
            return;
        }

        // Debounce foreground window resize/move checks (e.g. window dragging vs F11 fullscreen toggle)
        ULONGLONG now = GetTickCount64();
        if (now - g_pWidget->m_lastFgLocationCheckMs < 100) {
            return;
        }
        g_pWidget->m_lastFgLocationCheckMs = now;
        g_pWidget->CheckFullscreenState();
    }
}
