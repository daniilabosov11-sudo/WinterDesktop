#include "winter.hpp"
#include <cstdio>

struct SnowTests {
    enum Case { Still, Move, Minimize, Hide, Resize, Lower, Vanish, Cover, Rise, Disabled };
    static bool run(Case test, HWND owner) {
        Snow s;
        Config c;
        c.bursts=test!=Disabled;
        s.reset(c,3840,1080,true);
        bool bar=test>=Lower && test<=Rise;
        POINT origin{-1920,0};
        RECT r{-1800,900,-1280,950};
        auto scene=[&] {
            Desktop d;
            if (bar) d.bars.push_back(r);
            else d.windows.push_back({owner,r});
            for (int i=0;i<20;++i) {
                LONG x=r.left+26*i;
                d.edges.push_back({owner,{x,r.top,x+26,r.top+2},bar,i*26});
            }
            return d;
        };
        auto initial=scene();
        s.layout(initial,origin);
        for (auto& a:s.shelves) a.depth=8;
        if (test==Move || test==Disabled) OffsetRect(&r,100,0);
        if (test==Resize) r.bottom+=55;
        if (test==Lower) OffsetRect(&r,0,1);
        if (test==Rise) OffsetRect(&r,0,-12);
        auto d=scene();
        if (test==Minimize || test==Hide || test==Vanish) d={};
        if (test==Cover) d.edges.clear();
        s.layout(d,origin);
        bool expected=test!=Still && test!=Rise && test!=Disabled;
        int count=0;
        for (auto& f:s.flakes) if (f.debris) {
            if (f.x<120 || f.x>640 || f.vy>=0 || f.y>900) return false;
            ++count;
        }
        if ((count>0)!=expected) return false;
        for (auto& a:s.shelves) {
            if (!expected && a.depth!=8) return false;
            if (expected && a.depth>=8) return false;
            if (test==Lower && a.depth!=0) return false;
        }
        if (test==Minimize || test==Hide || test==Vanish || test==Cover) {
            auto restored=scene();
            s.layout(restored,origin);
            for (auto& a:s.shelves) if (a.depth!=0) return false;
        }
        return true;
    }
};
int main() {
    HWND h=CreateWindowW(L"STATIC",L"Snow test",WS_OVERLAPPEDWINDOW,
        0,0,200,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!h) return 1;
    for (int i=0;i<=SnowTests::Disabled;++i) {
        if (i==SnowTests::Minimize) {
            ShowWindow(h,SW_SHOWMINNOACTIVE);
            if (!IsIconic(h) || !IsWindowVisible(h)) return 2;
        } else ShowWindow(h,SW_HIDE);
        if (!SnowTests::run(SnowTests::Case(i),h)) {
            std::printf("Failed case %d\n",i);
            return 3;
        }
    }
    DestroyWindow(h);
}
