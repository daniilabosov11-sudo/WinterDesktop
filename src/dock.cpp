#include "winter.hpp"
#include <uiautomation.h>
#include <thread>
#include <mutex>

namespace {
struct Dock { HWND hwnd; RECT anchor; std::vector<RECT> bounds; };
std::vector<Dock> docks;
std::mutex gate;
std::thread worker;
HANDLE done;

bool singleCapsule() {
    wchar_t theme[128]{};
    DWORD size=sizeof(theme);
    RegGetValueW(HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Windhawk\\Engine\\Mods\\windows-11-taskbar-styler\\Settings",
        L"theme",RRF_RT_REG_SZ,nullptr,theme,&size);
    return !_wcsicmp(theme,L"WindowGlass");
}

bool styled() {
    constexpr auto key=L"SOFTWARE\\Windhawk\\Engine\\Mods\\windows-11-taskbar-styler";
    DWORD disabled=0,size=sizeof(disabled);
    RegGetValueW(HKEY_LOCAL_MACHINE,key,L"Disabled",RRF_RT_REG_DWORD,nullptr,&disabled,&size);
    HKEY handle{};
    bool installed=RegOpenKeyExW(HKEY_LOCAL_MACHINE,key,0,KEY_READ,&handle)==ERROR_SUCCESS;
    if (handle) RegCloseKey(handle);
    return installed && !disabled;
}

// Read only control types and geometry. The native tray HWND spans the monitor.
std::vector<RECT> measure(IUIAutomation* ui, HWND hwnd) {
    RECT native{};
    if (!IsWindowVisible(hwnd) || !GetWindowRect(hwnd,&native)) return {};
    HRGN region=CreateRectRgn(0,0,0,0);
    int kind=GetWindowRgn(hwnd,region);
    RECT regionBox{};
    if (kind==SIMPLEREGION && GetRgnBox(region,&regionBox) && regionBox.left==0 && regionBox.top==0 &&
        regionBox.right==native.right-native.left && regionBox.bottom==native.bottom-native.top) kind=ERROR;
    if (kind!=ERROR) {
        std::vector<RECT> result;
        // Sample the native shape in short horizontal spans.
        for (LONG x=0;x<native.right-native.left;x+=12) {
            LONG right=std::min(x+12,native.right-native.left);
            for (LONG y=0;y<native.bottom-native.top;++y) {
                if (PtInRegion(region,x,y) && PtInRegion(region,right-1,y)) {
                    if (!result.empty() && result.back().right==native.left+x && result.back().top==native.top+y)
                        result.back().right=native.left+right;
                    else result.push_back({native.left+x,native.top+y,native.left+right,native.bottom});
                    break;
                }
            }
        }
        DeleteObject(region);
        return result;
    }
    DeleteObject(region);
    if (!styled()) return {native};
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationCacheRequest> cache;
    ComPtr<IUIAutomationCondition> all;
    ComPtr<IUIAutomationElementArray> items;
    if (!ui || FAILED(ui->ElementFromHandle(hwnd,&root)) ||
        FAILED(ui->CreateCacheRequest(&cache)) ||
        FAILED(cache->AddProperty(UIA_ClassNamePropertyId)) ||
        FAILED(cache->AddProperty(UIA_BoundingRectanglePropertyId)) ||
        FAILED(ui->CreateTrueCondition(&all)) ||
        FAILED(root->FindAllBuildCache(TreeScope_Descendants,all.Get(),cache.Get(),&items))) return {};
    RECT frame{};
    std::vector<RECT> controls;
    int count=0;
    items->get_Length(&count);
    for (int i=0;i<count;++i) {
        ComPtr<IUIAutomationElement> item;
        BSTR name=nullptr;
        RECT box{};
        if (FAILED(items->GetElement(i,&item)) ||
            FAILED(item->get_CachedBoundingRectangle(&box)) || IsRectEmpty(&box) ||
            FAILED(item->get_CachedClassName(&name)) || !name) continue;
        if (!wcscmp(name,L"Taskbar.TaskbarFrameAutomationPeer"))
            IntersectRect(&frame,&native,&box);
        if (!wcscmp(name,L"ToggleButton") || wcsstr(name,L"TaskListButton") ||
            !wcsncmp(name,L"SystemTray.",11)) {
            RECT clipped{};
            if (IntersectRect(&clipped,&native,&box) && clipped.right-clipped.left>4)
                controls.push_back(clipped);
        }
        SysFreeString(name);
    }
    // A single rounded background may span several disconnected control groups.
    if (!controls.empty() && singleCapsule()) {
        RECT span=controls.front();
        for (auto box:controls) UnionRect(&span,&span,&box);
        if (!IsRectEmpty(&frame)) span.top=frame.top+1;
        LONG radius=(span.bottom-span.top+1)/2;
        span.left+=radius;
        span.right-=radius;
        return IsRectEmpty(&span) ? std::vector<RECT>{} : std::vector<RECT>{span};
    }
    std::sort(controls.begin(),controls.end(),[](RECT a,RECT b){return a.left<b.left;});
    std::vector<RECT> groups;
    for (RECT box:controls) {
        // Preserve gaps between separate islands.
        if (!groups.empty() && box.left<=groups.back().right+4 &&
            box.top<groups.back().bottom && box.bottom>groups.back().top)
            UnionRect(&groups.back(),&groups.back(),&box);
        else groups.push_back(box);
    }
    for (auto& box:groups) {
        LONG inset=std::min((box.bottom-box.top)/2,(box.right-box.left)/4);
        box.left+=inset;
        box.right-=inset;
    }
    std::erase_if(groups,[](RECT b){return b.right-b.left<24;});
    return groups;
}
void scan() {
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return;
    ComPtr<IUIAutomation> ui;
    CoCreateInstance(__uuidof(CUIAutomation),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&ui));
    do {
        std::vector<Dock> next;
        for (auto cls:{L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd"}) {
            HWND h=nullptr;
            while ((h=FindWindowExW(nullptr,h,cls,nullptr))) {
                RECT anchor{};
                GetWindowRect(h,&anchor);
                next.push_back({h,anchor,measure(ui.Get(),h)});
            }
        }
        std::lock_guard guard(gate);
        docks.swap(next);
    } while (WaitForSingleObject(done,750)==WAIT_TIMEOUT);
    ui.Reset();
    CoUninitialize();
}
}
void startDock() {
    if ((done=CreateEventW(nullptr,TRUE,FALSE,nullptr))) worker=std::thread(scan);
}
void stopDock() {
    if (!done) return;
    SetEvent(done);
    worker.join();
    CloseHandle(done);
    done=nullptr;
}
std::vector<RECT> dockBounds(HWND hwnd,RECT rect) {
    std::lock_guard guard(gate);
    for (const auto& dock:docks) if (dock.hwnd==hwnd) {
        RECT current{};
        GetWindowRect(hwnd,&current);
        std::vector<RECT> result;
        for (auto box:dock.bounds) {
            OffsetRect(&box,current.left-dock.anchor.left,current.top-dock.anchor.top);
            RECT clipped{};
            if (IntersectRect(&clipped,&rect,&box)) result.push_back(clipped);
        }
        return result;
    }
    return {};
}
