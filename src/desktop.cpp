#include "winter.hpp"
#include <dwmapi.h>

namespace {
struct Scene {
    Desktop result;
    std::vector<RECT> blockers;
};

// EnumWindows visits the frontmost windows first. Clip each ledge against
// the silhouettes already seen, including the space occupied by its snow.
BOOL CALLBACK collect(HWND hwnd, LPARAM param) {
    auto& scene=*reinterpret_cast<Scene*>(param);
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
    wchar_t name[128]{};
    GetClassNameW(hwnd,name,128);
    if (!wcscmp(name,L"WinterDesktop") || !wcscmp(name,L"Progman") ||
        !wcscmp(name,L"WorkerW")) return TRUE;
    bool bar=!wcscmp(name,L"Shell_TrayWnd") || !wcscmp(name,L"Shell_SecondaryTrayWnd");
    LONG ex=GetWindowLongW(hwnd,GWL_EXSTYLE);
    // Include captioned floating palettes, but skip tooltips and input overlays.
    LONG style=GetWindowLongW(hwnd,GWL_STYLE);
    if (!bar && ((ex&(WS_EX_TRANSPARENT|WS_EX_NOACTIVATE)) ||
        ((ex&WS_EX_TOOLWINDOW) && (style&WS_CAPTION)!=WS_CAPTION))) return TRUE;
    DWORD hidden=0;
    DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&hidden,sizeof(hidden));
    RECT r{};
    if (hidden || (FAILED(DwmGetWindowAttribute(hwnd,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r)))
        && !GetWindowRect(hwnd,&r))) return TRUE;
    // Keep the frame even when its ledge is covered or maximized.
    if (!bar) scene.result.windows.push_back({hwnd,r});
    if ((bar && r.right-r.left<12) || (!bar && r.right-r.left<100) || r.bottom-r.top<12) return TRUE;
    MONITORINFO info{};
    info.cbSize=sizeof(info);
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info)) return TRUE;
    auto surfaces=bar ? dockBounds(hwnd,r) : std::vector<RECT>{r};
    int group=0;
    for (auto surface:surfaces) {
        ++group;
        r=surface;
        if (bar && r.top>info.rcMonitor.top+3 && r.top<info.rcMonitor.bottom-3)
            scene.result.bars.push_back(r);
        if (r.top>info.rcMonitor.top+3 && r.top<info.rcMonitor.bottom-3 &&
            (bar || !IsZoomed(hwnd))) {
            LONG inset=bar?0:8;
            for (LONG x=r.left+inset;x<r.right-inset;x+=26) {
                RECT part{x,r.top,std::min(x+26,r.right-inset),r.top+2};
                bool visible=true;
                for (auto b:scene.blockers) {
                    if (b.bottom>r.top-16 && b.top<=r.top && b.left<part.right && b.right>x) {
                        visible=false;
                        break;
                    }
                }
                if (visible) scene.result.edges.push_back({hwnd,part,bar,int(x-r.left)+group*65536});
            }
        }
        scene.blockers.push_back(r);
    }
    return TRUE;
}
}
Desktop snapshot() {
    Scene scene;
    EnumWindows(collect,reinterpret_cast<LPARAM>(&scene));
    return std::move(scene.result);
}
