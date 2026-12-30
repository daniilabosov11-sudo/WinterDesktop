#pragma once
#include <windows.h>
#include <wrl/client.h>
#include <d2d1_1.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <audioclient.h>
#include <algorithm>
#include <cmath>
#include <vector>

using Microsoft::WRL::ComPtr;
struct Config {
    int count = 1500;
    float wind = 1;
    bool audio = true, enabled=true, overApps=true, taskbar=true, frames=true, gusts=true, sweep=true, toys=true, bursts=true, autoPause=true;
    UINT color = 0xffffff, key = VK_PAUSE;
};
struct Edge { HWND owner; RECT rect; bool bar; int slot; };
struct WindowFrame { HWND owner; RECT bounds; };
struct Desktop {
    std::vector<WindowFrame> windows;
    std::vector<Edge> edges;
    std::vector<RECT> bars;
};
Desktop snapshot();
void startDock();
void stopDock();
std::vector<RECT> dockBounds(HWND hwnd, RECT rect);

struct Pulse { float bass{}; bool hit{}; };
class Audio {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    UINT channels{}, stride{}, bytes{};
    bool floating{};
    float alpha{}, low{}, average{}, envelope{};
    ULONGLONG retry{}, lastHit{};
    bool open();
public:
    void close();
    Pulse sample();
};

struct Renderer {
    ComPtr<IDCompositionDevice> composition;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<IDXGISwapChain1> chain;
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Bitmap> dot;
    UINT tint=~0u;
    bool init(HWND window, UINT width, UINT height);
    void begin(UINT color);
    void oval(float x,float y,float rx,float ry,float opacity=1);
    bool present();
};

struct Flake { float x,y,vx,vy,r,phase; bool debris; float depth{},fall{},spin{}, drift{}, releaseY{-10000.f}; };
struct Shelf { RECT rect; float depth; HWND owner; int slot; bool bar; };
struct Ball { float x,y,vx,vy,r; int levels; };
class Snow {
    friend struct SnowTests;
    std::vector<Flake> flakes;
    std::vector<Shelf> shelves;
    std::vector<WindowFrame> windows;
    std::vector<Ball> balls;
    std::vector<RECT> bars;
    Config cfg;
    float width{},height{},time{},bass{},mx{},my{},dx{},dy{},radius{};
    float lastX{},lastY{},turnX{},turnTime{};
    int direction{},turns{};
    double pending{};
    bool hitPending{};
    void step(float dt,Pulse pulse);
    unsigned seed=12345;
    float random();
    void spawn(Flake& f,bool anywhere=false);
    void scatter(float x,float y,int n);
    void sweep();
    void moveBalls(float dt);
public:
    void configure(Config c) {
        cfg=c;
        if (!cfg.toys) { balls.clear(); radius=0; }
    }
    void reset(Config config,int w,int h,bool fill);
    void layout(Desktop& desktop,POINT origin);
    void mouse(float x,float y,int action);
    void tick(float dt,Pulse pulse);
    void draw(Renderer& r);
};
