#pragma once

#include "Common.hpp"
#include <deque>
#include <functional>
#include <gdiplus.h>

class OverlayWidget {
public:
    OverlayWidget();
    ~OverlayWidget();

    // Non-copyable
    OverlayWidget(const OverlayWidget&) = delete;
    OverlayWidget& operator=(const OverlayWidget&) = delete;

    bool Initialize(HINSTANCE hInstance, HWND hWndNotifyTarget);
    void Destroy();

    void UpdateMetrics(const HardwareMetrics& metrics);
    void SetStyle(OverlayStyle style);
    OverlayStyle GetStyle() const { return m_style; }
    void RefreshTheme();
    void Reposition();
    void CheckAndReposition();

    bool IsExplicitlyMoving() const { return m_explicitlyMoving; }
    bool IsHiddenForFullscreen() const { return m_hiddenForFullscreen; }
    void SetFullscreenCallback(std::function<void(bool)> callback);
    HWND GetHwnd() const { return m_hWnd; }

    static bool IsWindowAbove(HWND hWndAbove, HWND hWndBelow);
    bool IsFullScreenActive() const;
    void CheckFullscreenState();

private:
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
    static void CALLBACK WinEventProc(HWINEVENTHOOK hHook, DWORD event, HWND hwnd,
                                     LONG idObject, LONG idChild,
                                     DWORD idEventThread, DWORD dwmsEventTime);

    struct SegmentLayout {
        float iconSize = 0.0f;
        float cpuIconSize = 0.0f;
        float ramIconW = 0.0f;
        float gpuIconW = 0.0f;
        float iconGap = 0.0f;
        float cpuX = 0.0f;
        float cpuSegW = 0.0f;
        float cpuValW = 0.0f;
        float div1X = 0.0f;
        float divW = 0.0f;
        float ramX = 0.0f;
        float ramSegW = 0.0f;
        float ramValW = 0.0f;
        float div2X = 0.0f;
        float gpuX = 0.0f;
        float gpuSegW = 0.0f;
        float gpuPctW = 0.0f;
        float gpuTempGap = 0.0f;
        float gpuTempW = 0.0f;
        int totalWidth = 0;
    };

    static bool QuerySystemLightTaskbar();
    void ComputeLayout(int widgetH, float scale, SegmentLayout& layout) const;
    bool CalculateBounds(int& widgetX, int& widgetY, int& width, int& widgetH,
                         RECT& rcTaskbar, RECT& rcNotify, SegmentLayout& layout);
    bool EnsureSurface(int width, int height);
    void ReleaseSurface();
    bool IsHistoryFlat() const;
    void Render(bool positionChanged);

    HINSTANCE m_hInstance = nullptr;
    HWND m_hWnd = nullptr;
    HWND m_hWndNotifyTarget = nullptr;
    HWINEVENTHOOK m_hForegroundHook = nullptr;
    HWINEVENTHOOK m_hLocationHook = nullptr;
    ULONGLONG m_lastFgLocationCheckMs = 0;

    ULONG_PTR m_gdiplusToken = 0;
    bool m_gdiplusInitialized = false;

    bool m_explicitlyMoving = false;
    bool m_hasInitialPosition = false;
    bool m_hiddenForFullscreen = false;
    bool m_lightTheme = false;
    OverlayStyle m_style = OverlayStyle::MicroBar;
    int m_baseHeight = 28;
    std::function<void(bool)> m_onFullscreenChanged;

    SegmentLayout m_cachedLayout = {};
    int m_cachedLayoutH = 0;
    UINT m_cachedLayoutDpi = 0;
    bool m_cachedLayoutGpuAvail = false;
    bool m_hasCachedLayout = false;

    HDC m_hdcMem = nullptr;
    HBITMAP m_hBmp = nullptr;
    HGDIOBJ m_hOldBmp = nullptr;
    void* m_pvBits = nullptr;
    int m_surfaceW = 0;
    int m_surfaceH = 0;

    static constexpr size_t MAX_HISTORY = 16;
    std::deque<float> m_cpuHistory;
    std::deque<float> m_ramHistory;
    std::deque<float> m_gpuHistory;

    HardwareMetrics m_lastMetrics;
    HardwareMetrics m_renderedMetrics;
    bool m_hasRenderedMetrics = false;
    RECT m_lastTaskbarRect = {0, 0, 0, 0};
    RECT m_lastNotifyRect = {0, 0, 0, 0};
    POINT m_lastPos = {0, 0};
    SIZE m_lastSize = {0, 0};
};
