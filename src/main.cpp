#include "winter.hpp"
#include <shellapi.h>
#include <shlobj.h>
#include <mmsystem.h>
#include <chrono>
#include <bit>
#include <string>

namespace {
HWND window,panel;
std::wstring ini;
struct Feature {const wchar_t* key; const wchar_t* title; bool Config::* flag;};
constexpr Feature features[]={
    {L"Enabled",L"Снегопад",&Config::enabled},
    {L"SnowOverApps",L"Снег поверх приложений",&Config::overApps},
    {L"TaskbarSnow",L"Сугробы на панели задач",&Config::taskbar},
    {L"WindowSnow",L"Сугробы на окнах",&Config::frames},
    {L"WindowBursts",L"Разлёт снега с окон и панели задач",&Config::bursts},
    {L"CursorWind",L"Ветер от курсора",&Config::gusts},
    {L"BrushSnow",L"Сметать снег мышью",&Config::sweep},
    {L"Snowballs",L"Снежки и снеговик",&Config::toys},
    {L"AudioReactive",L"Реакция на звук",&Config::audio},
    {L"AutoPause",L"Пауза в полноэкранном режиме",&Config::autoPause}
};
void showPanel();
void refreshPanel();
POINT origin;
int width,height;
Config cfg;
Snow snow;
Audio audio;
Renderer renderer;
Desktop desktop;
bool demo=false;
int frame=0;
ULONGLONG demoStart=0;
bool keysHeld,paused,game,holding,visible,resizePending;
UINT taskbarCreated;
constexpr UINT trayMessage=WM_APP+1;
enum Command { Pause=1,Clear,Reload,Quit,Preview,Shortcut };

void warning(const wchar_t* message) {
    MessageBoxW(window,message,L"WinterDesktop",MB_OK|MB_ICONWARNING|MB_TOPMOST);
}
Config settings() {
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr,path,_countof(path));
    std::wstring file(path);
    file.resize(file.rfind(L'\\')+1);
    file+=L"config.ini";
    ini=file;
    constexpr char defaults[]="[WinterDesktop]\r\nMaxParticles=1500\r\nWindStrength=1.0\r\n"
        "AudioReactive=true\r\nParticleColor=#FFFFFF\r\nBossKey=VK_PAUSE\r\n";
    auto handle=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);
    if (handle!=INVALID_HANDLE_VALUE) {
        DWORD written{};
        bool ok=WriteFile(handle,defaults,sizeof(defaults)-1,&written,nullptr)!=0;
        CloseHandle(handle);
        if (!ok || written!=sizeof(defaults)-1) warning(L"Cannot write config.ini.");
    } else if (GetLastError()!=ERROR_FILE_EXISTS) warning(L"Cannot create config.ini. Using defaults.");
    wchar_t buffer[80];
    auto read=[&](const wchar_t* name,const wchar_t* value) {
        GetPrivateProfileStringW(L"WinterDesktop",name,value,buffer,_countof(buffer),file.c_str());
        return buffer;
    };
    Config c;
    c.count=std::clamp(_wtoi(read(L"MaxParticles",L"1500")),0,20000);
    float wind=wcstof(read(L"WindStrength",L"1.0"),nullptr);
    if (std::isfinite(wind)) c.wind=std::clamp(wind,-10.f,10.f);
    for (auto& f:features) {
        read(f.key,L"true");
        c.*f.flag=!_wcsicmp(buffer,L"true") || !wcscmp(buffer,L"1");
    }
    read(L"ParticleColor",L"#FFFFFF");
    if (buffer[0]==L'#' && wcslen(buffer)==7 && wcsspn(buffer+1,L"0123456789ABCDEFabcdef")==6)
        c.color=wcstoul(buffer+1,nullptr,16);
    read(L"BossKey",L"VK_PAUSE");
    UINT key=wcstoul(buffer,nullptr,0);
    if (!_wcsnicmp(buffer,L"VK_F",4)) {
        int n=_wtoi(buffer+4);
        if (n>=1 && n<=24) key=VK_F1+n-1;
    }
    if (key>0 && key<255) c.key=key;
    return c;
}
void reset(bool fill) {
    keysHeld=holding=false;
    snow.reset(cfg,width,height,fill);
    Desktop copy=desktop;
    snow.layout(copy,origin);
}
void hide();
void reload() {
    cfg=settings();
    paused=!cfg.enabled;
    demo=false;
    if (paused) hide();
    refreshPanel();
    UnregisterHotKey(window,1);
    if (!RegisterHotKey(window,1,MOD_NOREPEAT,cfg.key))
        warning(L"Boss key unavailable. Choose another key and reload.");
    audio.close();
    reset(!paused);
}
void hide() {
    if (visible) ShowWindow(window,SW_HIDE);
    if (holding || keysHeld) snow.mouse(0,0,3);
    visible=keysHeld=holding=false;
    audio.close();
}
LRESULT CALLBACK hook(int code,WPARAM message,LPARAM data) {
    if (code==HC_ACTION && visible && !demo) {
        const auto pt=reinterpret_cast<MSLLHOOKSTRUCT*>(data)->pt;
        int action=0;
        if (cfg.toys && message==WM_LBUTTONDOWN && (GetAsyncKeyState(VK_SHIFT)&0x8000)) {
            holding=true;
            action=1;
        } else if (message==WM_LBUTTONUP && holding) {
            holding=false;
            action=2;
        }
        if (action || message==WM_MOUSEMOVE)
            snow.mouse(float(pt.x-origin.x),float(pt.y-origin.y),action);
    }
    return CallNextHookEx(nullptr,code,message,data);
}
HICON snowIcon() {
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101),
        IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_DEFAULTCOLOR));
}
void tray(DWORD op) {
    static HICON icon=snowIcon();
    NOTIFYICONDATAW n{};
    n.cbSize=sizeof(n);
    n.hWnd=window;
    n.uID=1;
    n.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
    n.hIcon=icon ? icon : LoadIconW(nullptr,IDI_APPLICATION);
    n.uCallbackMessage=trayMessage;
    wcscpy_s(n.szTip,L"WinterDesktop");
    Shell_NotifyIconW(op,&n);
    if (op==NIM_DELETE && icon) DestroyIcon(icon);
}
bool paintSnow() {
    renderer.begin(cfg.color);
    snow.draw(renderer);
    if (!cfg.overApps) {
        // Clear the whole effect inside visible app frames, including glow and debris.
        auto* dc=renderer.context.Get();
        for (const auto& app:desktop.windows) {
            RECT r=app.bounds;
            if (IsRectEmpty(&r)) continue;
            OffsetRect(&r,-origin.x,-origin.y);
            dc->PushAxisAlignedClip(D2D1::RectF(float(r.left),float(r.top),
                float(r.right),float(r.bottom)),D2D1_ANTIALIAS_MODE_ALIASED);
            dc->Clear(D2D1::ColorF(0.f,0.f,0.f,0.f));
            dc->PopAxisAlignedClip();
        }
    }
    return renderer.present();
}
void poll();
#include "panel.inl"
void desktopShortcut() {
    PWSTR folder=nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop,0,nullptr,&folder))) {
        warning(L"Не удалось найти рабочий стол.");
        return;
    }
    std::wstring path=std::wstring(folder)+L"\\WinterDesktop.lnk";
    CoTaskMemFree(folder);
    if (GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES) {
        warning(L"Ярлык WinterDesktop уже существует. Чтобы создать новый, переименуйте старый.");
        return;
    }
    wchar_t exe[MAX_PATH]{};
    DWORD size=GetModuleFileNameW(nullptr,exe,MAX_PATH);
    std::wstring dir=exe;
    dir=dir.substr(0,dir.rfind(L'\\'));
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    if (!size || size>=MAX_PATH ||
        FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))) ||
        FAILED(link->SetPath(exe)) || FAILED(link->SetWorkingDirectory(dir.c_str())) ||
        FAILED(link->SetIconLocation(exe,0)) || FAILED(link.As(&file)) ||
        FAILED(file->Save(path.c_str(),TRUE))) {
        warning(L"Не удалось создать ярлык WinterDesktop.");
        return;
    }
    SHChangeNotify(SHCNE_CREATE,SHCNF_PATHW,path.c_str(),nullptr);
}
void menu() {
    HMENU m=CreatePopupMenu();
    AppendMenuW(m,MF_STRING,Pause,paused?L"Продолжить":L"Пауза");
    AppendMenuW(m,MF_STRING|(cfg.toys?0:MF_GRAYED),Preview,L"Демонстрация снеговика");
    AppendMenuW(m,MF_STRING,Clear,L"Очистить снег");
    AppendMenuW(m,MF_STRING,Reload,L"Перечитать настройки");
    AppendMenuW(m,MF_STRING,Shortcut,L"Создать ярлык на рабочем столе");
    AppendMenuW(m,MF_STRING,Quit,L"Выйти");
    POINT p{};
    GetCursorPos(&p);
    SetForegroundWindow(window);
    auto cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,window,nullptr);
    DestroyMenu(m);
    PostMessageW(window,WM_NULL,0,0);
    switch (cmd) {
    case Pause: paused=!paused; if (paused) hide(); break;
    case Preview:
        if (!cfg.toys) break;
        paused=false;
        frame=0;
        demoStart=GetTickCount64();
        demo=true;
        break;
    case Clear: demo=false; reset(false); break;
    case Reload: reload(); break;
    case Shortcut: desktopShortcut(); break;
    case Quit: PostQuitMessage(0); break;
    }
    refreshPanel();
}
LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if (taskbarCreated && msg==taskbarCreated) { tray(NIM_ADD); return 0; }
    switch (msg) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_DISPLAYCHANGE: case WM_DPICHANGED: resizePending=true; return 0;
    case WM_HOTKEY:
        paused=!paused;
        if (paused) { hide(); reset(false); }
        refreshPanel();
        return 0;
    case trayMessage:
        if (l==WM_LBUTTONUP) showPanel();
        if (l==WM_RBUTTONUP) menu();
        return 0;
    case WM_CLOSE: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
bool setup() {
    hide();
    renderer={};
    origin={GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN)};
    width=GetSystemMetrics(SM_CXVIRTUALSCREEN);
    height=GetSystemMetrics(SM_CYVIRTUALSCREEN);
    SetWindowPos(window,HWND_TOPMOST,origin.x,origin.y,width,height,SWP_NOACTIVATE);
    resizePending=false;
    reset(true);
    return renderer.init(window,width,height);
}
void poll() {

    RECT rc{};
    HWND fg=GetForegroundWindow();
    wchar_t name[128]{};
    GetClassNameW(fg,name,_countof(name));
    bool fullscreen=false;
    if (fg && fg!=window && !IsIconic(fg) && wcscmp(name,L"Progman") &&
        wcscmp(name,L"WorkerW") && GetWindowRect(fg,&rc)) {
        MONITORINFO info{};
        info.cbSize=sizeof(info);
        if (GetMonitorInfoW(MonitorFromWindow(fg,MONITOR_DEFAULTTONEAREST),&info)) {
            RECT m=info.rcMonitor;
            fullscreen=rc.left<=m.left && rc.right>=m.right && rc.top<=m.top &&
                rc.bottom>=m.bottom && !(GetWindowLongW(fg,GWL_STYLE)&WS_CAPTION);
        }
        OffsetRect(&rc,-origin.x,-origin.y);
    }
    // The overlay itself can make the shell report BUSY. Check the foreground too.
    QUERY_USER_NOTIFICATION_STATE state{};
    bool reported=SUCCEEDED(SHQueryUserNotificationState(&state));
    game=(reported && (state==QUNS_RUNNING_D3D_FULL_SCREEN || state==QUNS_PRESENTATION_MODE))
        || (fullscreen && (!reported || state==QUNS_BUSY || state==QUNS_ACCEPTS_NOTIFICATIONS));
    game=game && cfg.autoPause;
    if (game && visible) hide();
    if (!paused && !game) {
        desktop=snapshot();
        Desktop copy=desktop;
        snow.layout(copy,origin);
    }
}
void run() {
    using namespace std::chrono;
    using Clock=steady_clock;
    demoStart=GetTickCount64();
    auto previous=Clock::now(),next=previous,check=previous;
    MSG msg{};
    for (;;) {
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message==WM_QUIT) return;
            if (panel && IsWindowVisible(panel) && IsChild(panel,msg.hwnd) && IsDialogMessageW(panel,&msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        auto now=Clock::now();
        if (now>=check) { poll(); check=now+((paused || game)?250ms:
            ((GetAsyncKeyState(VK_LBUTTON)&0x8000)?16ms:(cfg.overApps?65ms:33ms))); }
        if (resizePending && !setup()) { warning(L"Cannot recreate graphics device."); return; }
        if (!paused && !game && now>=next) {
            float dt=std::clamp(duration<float>(now-previous).count(),0.f,.1f);
            previous=now;
            next=std::max(next+16666667ns,now+1ms);
            // Offer a click-free gesture so desktop icons and taskbar buttons stay idle.
            bool chord=cfg.toys && (GetAsyncKeyState(VK_LSHIFT)&0x8000) && (GetAsyncKeyState(VK_RSHIFT)&0x8000);
            if (!demo && !holding && keysHeld!=chord) {
                POINT pt{};
                GetCursorPos(&pt);
                keysHeld=chord;
                snow.mouse(float(pt.x-origin.x),float(pt.y-origin.y),chord?1:2);
            }
            if (demo && (GetTickCount64()-demoStart>18000 || chord || (desktop.bars.empty() && GetTickCount64()-demoStart>2500))) {
                demo=false;
                snow.mouse(0,0,3);
            }
            if (demo && !desktop.bars.empty()) {
                // Replay the same input events without controlling the system cursor.

                auto bar=desktop.bars.front();
                float x=(bar.left+bar.right)*.5f-origin.x,y=float(bar.top-origin.y);
                int phase=frame%60;
                if (frame<180 && phase<=40) {
                    float t=std::min(1.f,phase/24.f);
                    float smooth=t*t*(3-2*t);
                    snow.mouse(x-95*(1-smooth),y-12-84*smooth,
                               phase==0?1:phase==40?2:0);
                }
                if (frame==290) snow.mouse(x,y-58,1);
                if (frame>290 && frame<=320) snow.mouse(x-(frame-290)*4,y-84,0);
                if (frame==375) snow.mouse(x-120,y-84,0);
                if (frame==380) snow.mouse(x-50,y-84,0);
                if (frame==386) snow.mouse(x-140,y-84,0);
                if (frame==392) snow.mouse(x-50,y-84,0);
                if (frame==406) snow.mouse(x-50,y-84,2);
                if (frame==445) snow.mouse(x,y-96,1);
                if (frame==485) { snow.mouse(x,y-96,2); demo=false; }
                ++frame;
            }
            snow.tick(dt,cfg.audio ? audio.sample() : Pulse{});
            if (!paintSnow()) { resizePending=true; continue; }
            if (!visible) {
                SetWindowPos(window,HWND_TOPMOST,0,0,0,0,
                    SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
                visible=true;
            }
        }
        if (paused || game) previous=Clock::now();
        auto until=paused || game ? check : std::min(check,next);
        auto wait=ceil<milliseconds>(until-Clock::now()).count();
        if (wait>0) MsgWaitForMultipleObjectsEx(0,nullptr,DWORD(wait),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR args,int) {
    demo=!wcscmp(args,L"--demo");
    HANDLE single=CreateMutexW(nullptr,FALSE,L"Local\\WinterDesktop.instance");
    if (!single || GetLastError()==ERROR_ALREADY_EXISTS) {
        if (auto other=FindWindowW(L"WinterSettings",nullptr)) PostMessageW(other,WM_APP+9,0,0);
        return 1;
    }
    // Older Windows 10 builds do not export the per-monitor V2 entry point.
    auto dpi=std::bit_cast<decltype(&SetProcessDpiAwarenessContext)>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext"));
    if (!dpi || !dpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) SetProcessDPIAware();
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return 1;
    WNDCLASSW wc{};
    wc.hInstance=instance;
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
    wc.lpfnWndProc=proc;
    wc.lpszClassName=L"WinterDesktop";
    RegisterClassW(&wc);
    window=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOPMOST|WS_EX_TOOLWINDOW|
        WS_EX_NOACTIVATE|WS_EX_NOREDIRECTIONBITMAP,wc.lpszClassName,wc.lpszClassName,
        WS_POPUP,0,0,1,1,nullptr,nullptr,instance,nullptr);
    if (!window || !SetLayeredWindowAttributes(window,0,255,LWA_ALPHA) || !setup()) {
        warning(L"Cannot initialize the DirectComposition overlay.");
        return 1;
    }
    bool requestedDemo=demo;
    reload();
    demo=requestedDemo && cfg.toys && !paused;
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    tray(NIM_ADD);
    HHOOK mouse=SetWindowsHookExW(WH_MOUSE_LL,hook,instance,0);
    if (!mouse) warning(L"Mouse interaction unavailable.");
    startDock();
    if (!demo) showPanel();
    timeBeginPeriod(1);
    run();
    timeEndPeriod(1);
    if (mouse) UnhookWindowsHookEx(mouse);
    hide();
    stopDock();
    tray(NIM_DELETE);
    UnregisterHotKey(window,1);
    renderer={};
    if (panel) DestroyWindow(panel);
    DestroyWindow(window);
    CoUninitialize();
    CloseHandle(single);
    return 0;
}
