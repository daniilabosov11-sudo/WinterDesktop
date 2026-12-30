#include "winter.hpp"

float Snow::random() {
    seed^=seed<<13;
    seed^=seed>>17;
    seed^=seed<<5;
    return (seed&65535)/65536.f;
}
void Snow::spawn(Flake& f,bool anywhere) {
    float z=random();
    float r=.72f+2.54f*z*z;
    float fall=(19+54*z)*(.78f+.4f*random());
    f={width*random(),anywhere ? height*random() : -12-random()*48,
       0,fall,r,6.28f*random(),false,z,fall,random()*1.4f-.7f};
}
void Snow::reset(Config config,int w,int h,bool fill) {
    cfg=config;
    width=float(w);
    height=float(h);
    radius=dx=dy=bass=0;
    pending=0;
    hitPending=false;
    POINT cursor{};
    GetCursorPos(&cursor);
    mx=float(cursor.x-GetSystemMetrics(SM_XVIRTUALSCREEN));
    my=float(cursor.y-GetSystemMetrics(SM_YVIRTUALSCREEN));
    lastX=mx;
    lastY=my;
    balls.clear();
    shelves.clear();
    windows.clear();
    bars.clear();
    flakes.resize(cfg.count);
    for (auto& f:flakes) {
        spawn(f,fill);
        if (!fill) f.y-=random()*height;
    }
}
void Snow::layout(Desktop& desktop,POINT origin) {
    std::vector<Shelf> next;
    next.reserve(desktop.edges.size());
    for (auto edge:desktop.edges) {
        if (edge.bar ? !cfg.taskbar : !cfg.frames) continue;
        OffsetRect(&edge.rect,-origin.x,-origin.y);
        Shelf s{edge.rect,0,edge.owner,edge.slot,edge.bar};
        for (const auto& old:shelves) {
            if (old.owner==s.owner && old.slot==s.slot) { s.depth=old.depth; break; }
        }
        next.push_back(s);
    }
    // Compare the actual dock surfaces, independent of occlusion by other windows.
    for (auto& bar:desktop.bars) OffsetRect(&bar,-origin.x,-origin.y);
    if (cfg.taskbar && cfg.bursts) for (const auto& old:shelves) {
        if (!old.bar || old.depth<=.05f) continue;
        auto kept=std::find_if(next.begin(),next.end(),[&](const Shelf& s){
            return s.owner==old.owner && s.slot==old.slot;
        });
        // A covering window can remove the ledge before auto-hide moves the tray.
        if (kept!=next.end()) {
            if (kept->rect.top<=old.rect.top) continue;
            kept->depth=0;
        }
        // Launch from the last visible position, even if the dock is now off-screen.
        int count=int(old.depth*1.6f+random());
        while (count-- && !flakes.empty()) {
            auto& f=flakes[seed%flakes.size()];
            float z=random();
            f={old.rect.left+random()*(old.rect.right-old.rect.left),
               old.rect.top-random()*old.depth,(random()-.5f)*240,
               -95-random()*115-45*(1-z),.75f+z*1.9f,random()*6,true,z,0,0,0,float(old.rect.top)};
        }
    }
    // Whole frames distinguish motion from changes in exposed ledge segments.
    if (cfg.frames && cfg.bursts) for (const auto& previous:windows) {
        auto current=std::find_if(desktop.windows.begin(),desktop.windows.end(),
            [&](const WindowFrame& w){return w.owner==previous.owner;});
        bool gone=current==desktop.windows.end();
        // Minimized windows still have a valid, visible HWND. Use the last snapshot.
        if (gone && IsWindow(previous.owner) && !IsIconic(previous.owner) &&
            IsWindowVisible(previous.owner)) continue;
        RECT a=previous.bounds,b=gone?a:current->bounds;
        float dw=float((b.right-b.left)-(a.right-a.left));
        float dh=float((b.bottom-b.top)-(a.bottom-a.top));
        float change=hypotf(dw,dh);
        bool moving=!gone && change<1;
        if (moving) change=hypotf(float(b.left-a.left),float(b.top-a.top));
        if (!gone && change<1) continue;
        float power=gone?1.f:1.f-expf(-change/(moving?38.f:88.f));
        for (const auto& old:shelves) {
            if (old.bar || old.owner!=previous.owner || old.depth<=.05f) continue;
            float x=(old.rect.left+old.rect.right)*.5f;
            float side=2*(x+origin.x-a.left)/std::max(1L,a.right-a.left)-1;
            float lost=old.depth;
            if (!gone) {
                auto kept=std::find_if(next.begin(),next.end(),[&](const Shelf& s){
                    return s.owner==old.owner && s.slot==old.slot;
                });
                if (kept!=next.end()) {
                    lost*=std::min(1.f,power*(.8f+.55f*fabsf(side)));
                    kept->depth-=lost;
                }
            }
            // Send heavier clumps outward, with a lighter spray above the frame.
            int count=int(lost*2.1f+random());
            float push=gone?side*125:std::clamp((side<0?b.left-a.left:b.right-a.right)*3.f,-145.f,145.f);
            if (moving) push=std::clamp((a.left-b.left)*4.f,-165.f,165.f)+side*42;
            while (count-- && !flakes.empty()) {
                auto& f=flakes[seed%flakes.size()];
                float z=random();
                f={x+(random()-.5f)*(old.rect.right-old.rect.left),
                   old.rect.top-random()*old.depth,push+(random()-.5f)*175,
                   -68-(1-z)*145*power-random()*75,.8f+z*2.1f,random()*6,true,z,0,0,0,float(old.rect.top)};
            }
        }
    }
    windows=std::move(desktop.windows);
    shelves.swap(next);
    bars.swap(desktop.bars);
    // Drop resting stacks when the dock shrinks or hides beneath them.
    for (auto& b:balls) if (b.levels>0) {
        bool supported=false;
        for (const auto& bar:bars)
            if (b.x>=bar.left && b.x<bar.right && fabsf(b.y+b.r-bar.top)<3)
                supported=true;
        if (!supported) b.levels=0;
    }
}


// Recycle live particles so bursts never exceed the configured budget.
void Snow::scatter(float x,float y,int n) {
    while (n-- && !flakes.empty()) {
        auto& f=flakes[seed%flakes.size()];
        f={x+random()*14-7,y,random()*290-145,random()*205-175,
           1+random()*2,random()*6,true,random(),0,0,0,y};
    }
}
// Sweep the entire cursor path once per frame, including fast flicks.
void Snow::sweep() {
    float u=mx-lastX,v=my-lastY;
    float length=hypotf(u,v);
    if (length<.5f && !radius) return;
    float speed=std::min(length*4,105.f);
    for (auto& s:shelves) {
        if (s.depth<.1f) continue;
        float x=.5f*(s.rect.left+s.rect.right),y=s.rect.top-.5f*s.depth;
        float t=std::clamp(((x-lastX)*u+(y-lastY)*v)/std::max(.01f,length*length),0.f,1.f);
        float ax=x-lastX-t*u,ay=y-lastY-t*v;
        float weight=1-ax*ax/1225-ay*ay/400;
        if (weight<=0) continue;
        float amount=std::min(s.depth,weight*(radius?5.f:1.6f+length*.65f));
        if (radius && radius<20) {
            float packed=std::min(amount,(20-radius)*2);
            radius+=packed*.5f;
            s.depth-=packed;
            amount-=packed;
        }
        if (length<.5f || amount<.05f) continue;
        s.depth-=amount;
        int count=int(1+amount*1.55f);
        while (count-- && !flakes.empty()) {
            auto& f=flakes[seed%flakes.size()];
            float life=random();
            f={x+random()*22-11,y,u/length*speed+(random()-.5f)*185,
               -55-life*115-speed*.55f,.75f+random()*1.55f,random()*6,true,life,0,0,0,float(s.rect.top)};
        }
    }
    lastX=mx;
    lastY=my;
}
void Snow::mouse(float x,float y,int action) {
    if (action==3) { radius=dx=dy=0; return; }
    dx=std::clamp(dx+x-mx,-90.f,90.f);
    dy=std::clamp(dy+y-my,-90.f,90.f);
    mx=x;
    my=y;
    if (action==1) {
        radius=9;
        lastX=turnX=x;
        lastY=y;
        direction=turns=0;
        turnTime=time;
        // Take the uppermost ball without disturbing the rest of the stack.
        for (auto it=balls.begin();it!=balls.end();++it) {
            float top=it->y-it->r*(it->levels==3?2.85f:it->levels==2?1.55f:0.f);
            if (fabsf(x-it->x)>it->r+4 || y<top-it->r-3 || y>it->y+it->r) continue;
            radius=it->r*(it->levels==3?.67f:it->levels==2?.83f:1.f);
            if (--it->levels<=0) balls.erase(it);
            break;
        }
    }
    // Three quick alternating strokes crush the held ball without a mouse click.
    if (radius && !action) {
        if (time-turnTime>.38f) { direction=turns=0; turnX=x; turnTime=time; }
        if ((direction>0 && x>turnX) || (direction<0 && x<turnX)) turnX=x;
        if (fabsf(x-turnX)>42) {
            direction=x>turnX?1:-1;
            turnTime=time;
            turnX=x;
            if (++turns>=3) {
                scatter(x,y,int(radius*3));
                radius=0;
            }
        }
    }
    if (action==2 && radius) {
        // Slow releases near the dock snap onto the closest unfinished stack.
        bool placed=false;
        if (hypotf(dx,dy)<22) {
            for (auto& base:balls) {
                if (base.levels<1 || base.levels>=3 || fabsf(x-base.x)>38 ||
                    y<base.y-135 || y>base.y+base.r+18) continue;
                ++base.levels;
                scatter(base.x,base.y-base.r*base.levels,8);
                placed=true;
                break;
            }
            if (!placed && balls.size()<64) for (auto bar:bars) {
                if (x<bar.left || x>=bar.right || y<bar.top-100 || y>bar.top+16) continue;
                float a=std::max(15.f,radius);
                if (bar.right-bar.left<2*a) continue;
                x=std::clamp(x,bar.left+a,bar.right-a);
                balls.push_back({x,bar.top-a,0,0,a,1});
                placed=true;
                break;
            }
        }
        if (!placed && balls.size()<64) balls.push_back({x,y,dx*6,dy*6,radius,0});
        radius=0;
    }
}
void Snow::moveBalls(float dt) {
    // Resolve impacts before removing shattered balls. Positive levels mark a stack.
    for (auto& b:balls) {
        if (b.levels) continue;
        float bottom=b.y+b.r;
        b.vy+=680*dt;
        b.x+=b.vx*dt;
        b.y+=b.vy*dt;
        for (const auto& s:shelves) {
            auto rc=s.rect;
            if (!s.bar && b.x+b.r>=rc.left && b.x-b.r<=rc.right &&
                b.y+b.r>=rc.top-s.depth && b.y-b.r<=rc.bottom) {
                scatter(b.x,b.y,36);
                b.levels=-1;
                break;
            }
        }
        if (b.levels || b.vy<0) continue;
        for (auto& base:balls) {
            if (base.levels<=0 || fabsf(b.x-base.x)>base.r+b.r) continue;
            float top=base.y-base.r-(base.levels-1)*1.55f*base.r;
            if (bottom>top+b.r || b.y+b.r<top) continue;
            if (hypotf(b.vx,b.vy)>490) {
                scatter(b.x,top,42);
                if (--base.levels==0) base.levels=-1;
            } else if (base.levels<3) ++base.levels;
            else scatter(b.x,b.y,22);
            b.levels=-1;
            break;
        }
        if (b.levels) continue;
        for (auto bar:bars) {
            if (b.x-b.r>=bar.left && b.x+b.r<=bar.right && bottom<=bar.top+b.r && b.y+b.r>=bar.top) {
                if (hypotf(b.vx,b.vy)>490) {
                    scatter(b.x,float(bar.top)-3,40);
                    b.levels=-1;
                    break;
                }
                b.y=bar.top-b.r;
                b.levels=1;
                break;
            }
        }
    }
    std::erase_if(balls,[&](auto b){return b.levels<0 || b.y>height+32 ||
                                            b.x < -32 || b.x>width+32;});
}
void Snow::tick(float dt,Pulse pulse) {
    // Keep collision, packing and cursor response on the same clock on slow displays.
    constexpr double interval=1.0/60.0;
    pending+=std::clamp(double(dt),0.0,0.1);
    hitPending|=pulse.hit;
    while (pending+1e-9>=interval) {
        step(float(interval),{pulse.bass,hitPending});
        hitPending=false;
        pending-=interval;
    }
}
void Snow::step(float dt,Pulse pulse) {
    time+=dt;
    bass+=(pulse.bass-bass)*(1-expf(-9*dt));
    float gust=3+15*sinf(.33f*time)+9*sinf(.71f*time+1.9f);
    float front=.8f*time+1.3f*sinf(.31f*time);
    if (cfg.sweep || radius) sweep();
    else {lastX=mx; lastY=my;}
    moveBalls(dt);
    for (auto& s:shelves) {
        if (pulse.hit && s.depth>.4f) {
            scatter((s.rect.left+s.rect.right)*.5f,s.rect.top-s.depth,int(4+s.depth));
            s.depth*=.45f;
        }
    }
    for (auto& f:flakes) {
        float x=f.x-mx,y=f.y-my,d2=x*x+y*y;
        if (d2<32400) {
            float weight=1-d2/32400;
            weight*=weight;
            // Rotate the airflow around the pointer and ease it out at the rim.
            float spin=.032f*std::min(85.f,hypotf(dx,dy));
            float impulse=cfg.gusts?dt*weight*(.6f+f.depth):0.f;
            f.vx+=(dx*15-y*spin)*impulse;
            f.vy+=(dy*10+x*spin)*impulse;
            if (radius && radius<20) {
                f.x-=x*dt*8;
                f.y-=y*dt*8;
                if (d2<(radius+6)*(radius+6)) {
                    radius=std::min(20.f,radius+f.r*.55f);
                    spawn(f);
                    continue;
                }
            }
        }
        float oldX=f.x;
        float before=f.y+f.r;
        f.vx*=1-1.6f*dt;
        if (f.debris) {
            // Powder slows sooner than dense clumps.
            float drag=2.8f-1.65f*f.depth;
            f.vy+=(370-drag*f.vy)*dt;
        }
        float z=f.depth;
        float sway=time*(.55f+.5f*z+.23f*f.spin)+f.phase;
        // Nearby flakes share the air current but tumble independently.
        float wave=sinf(.004f*f.y+.002f*f.x-.65f*time);
        float eddy=sinf(.009f*f.x-.005f*f.y-front);
        float air=(gust+16*wave+12*eddy+14*sinf(sway)+5*sinf(1.83f*sway))*(.32f+.9f*z);
        // Light flakes follow changing currents more quickly.
        f.drift+=(cfg.wind*air-f.drift)*dt*(5.6f-3.4f*z);
        if (!f.debris) {
            float target=f.fall*(1+.14f*cosf(sway)+.08f*wave)-std::min(cfg.wind,2.f)*eddy*wave*10;
            f.vy+=(target-f.vy)*(1-expf(-2.7f*dt));
        }
        f.x+=dt*(f.vx+f.drift+bass*23*z*sinf(time*19+f.phase));
        f.y+=dt*f.vy;
        if (f.x<0) { f.x+=width; oldX+=width; }
        if (f.x>=width) { f.x-=width; oldX-=width; }
        if (f.y>height+12) { spawn(f); continue; }
        float after=f.y+f.r;
        if (after<=before || after<0) continue;
        Shelf* landing=nullptr;
        float nearest=2;
        for (auto& s:shelves) {
            if (s.rect.top<before || s.rect.top>after+16) continue;
            // Swept contact with the first lower ledge, even after a fast flick.
            if (f.debris && s.rect.top<=f.releaseY+4) continue;
            float top=s.rect.top-s.depth;
            if (before>top || after<top) continue;
            float t=(top-before)/(after-before);
            float contactX=oldX+t*(f.x-oldX);
            if (t<nearest && contactX>=s.rect.left && contactX<s.rect.right) {
                nearest=t;
                landing=&s;
            }
        }
        if (landing) {
            auto& s=*landing;
            float cap=(s.bar?11.f:6.5f)+2.1f*sinf(s.slot*.011f)+1.25f*sinf(s.slot*.037f);
            float amount=f.r*(f.debris?.28f:.52f);
            s.depth+=std::min(amount,std::max(0.f,cap-s.depth));
            spawn(f);
        }
    }
    // Snow slips down steep slopes only within a continuous surface.
    for (size_t i=1;i<shelves.size();++i) {
        auto& a=shelves[i-1];
        auto& b=shelves[i];
        if (a.owner!=b.owner || a.rect.right!=b.rect.left || a.rect.top!=b.rect.top) continue;
        float slope=a.depth-b.depth;
        float flow=(slope-std::clamp(slope,-2.f,2.f))*dt*1.8f;
        a.depth-=flow;
        b.depth+=flow;
    }
    dx*=expf(-14*dt);
    dy*=expf(-14*dt);
}
void Snow::draw(Renderer& r) {
    for (const auto& f:flakes) if (f.y>=-12) {
        float z=f.depth;
        float shimmer=.5f+.5f*sinf(time*(1.1f+f.spin)+f.phase);
        float a=f.r*(1.12f+.19f*shimmer);
        float light=f.debris?.9f:(.19f+.51f*z)*(.75f+.25f*shimmer);
        auto sprite=[&](float size,float opacity) {
            auto box=D2D1::RectF(f.x-size,f.y-size,f.x+size,f.y+size);
            if (r.dot) r.context->DrawBitmap(r.dot.Get(),box,opacity,D2D1_INTERPOLATION_MODE_LINEAR);
            else r.oval(f.x,f.y,size,size,opacity);
        };
        if (z>.78f) sprite(a*2.1f,.055f*shimmer);
        if (z>.973f && !f.debris) {
            // Six slowly rotating branches with forked tips.
            float angle=time*f.spin+f.phase+.35f*sinf(time+f.phase);
            r.brush->SetOpacity(light);
            for (int i=0;i<6;++i,angle+=1.04719755f) {
                float u=cosf(angle)*a*1.75f,v=sinf(angle)*a*1.75f;
                r.context->DrawLine({f.x,f.y},{f.x+u,f.y+v},r.brush.Get(),1.05f);
                for (int k:{-1,1})
                    r.context->DrawLine({f.x+.55f*u,f.y+.55f*v},
                        {f.x+.77f*u-k*.24f*v,f.y+.77f*v+k*.24f*u},r.brush.Get(),.85f);
            }
            sprite(a*.55f,light);
        } else if (z>.89f) {
            sprite(a*1.35f,light*.25f);
            sprite(a*.76f,light*.55f);
        } else sprite(a,light);
    }
    auto snowColor=r.brush->GetColor();
    for (const auto& s:shelves) if (s.depth>.05f) {
        float x=(s.rect.left+s.rect.right)*.5f,w=(s.rect.right-s.rect.left)*.5f;
        float y=float(s.rect.top),h=s.depth;
        // Join only adjacent spans. Texture follows the frame as it moves.
        auto index=&s-shelves.data();
        auto neighbour=[&](int dir) {
            auto j=index+dir;
            if (j<0 || size_t(j)>=shelves.size()) return 0.f;
            const auto& other=shelves[j];
            if (other.owner!=s.owner || other.rect.top!=s.rect.top ||
                (dir<0 ? other.rect.right!=s.rect.left : other.rect.left!=s.rect.right)) return 0.f;
            return (h+other.depth)*.5f;
        };
        float left=neighbour(-1),right=neighbour(1);
        auto shade=D2D1::ColorF(snowColor.r*.65f,snowColor.g*.79f,snowColor.b*.94f);
        for (LONG p=s.rect.left;p<s.rect.right;p+=3) {
            LONG end=std::min(p+3,s.rect.right);
            float t=((p+end)*.5f-x)/w;
            float edge=t<0 ? left : right;
            float u=fabsf(t);
            float level=h+(edge-h)*u*u*(3-2*u);
            float q=float((s.slot&65535)+p-s.rect.left);
            level*=.94f+.055f*sinf(q*.073f)+.032f*sinf(q*.21f);
            if (level<.1f) continue;
            auto fill=[&](float top,float bottom,D2D1_COLOR_F color,float opacity) {
                r.brush->SetColor(color);
                r.brush->SetOpacity(opacity);
                r.context->FillRectangle(D2D1::RectF(float(p),top,float(end),bottom),r.brush.Get());
            };
            fill(y-level,y,shade,.93f);
            fill(y-level,y-level*(.20f+.07f*sinf(q*.08f)),snowColor,.86f);
            if (level>3) fill(y-level,y-level+1.1f,D2D1::ColorF(0xffffffu),.64f);
        }
    }
    r.brush->SetColor(snowColor);
    r.brush->SetOpacity(1);
    if (radius) {
        auto tint=r.brush->GetColor();
        r.brush->SetColor(D2D1::ColorF(0x90b9dfu));
        r.oval(mx,my,radius,radius,.95f);
        r.brush->SetColor(tint);
        r.oval(mx-radius*.06f,my-radius*.13f,radius*.93f,radius*.85f);
    }
    auto color=r.brush->GetColor();
    auto sphere=[&](float x,float y,float a) {
        r.brush->SetColor(D2D1::ColorF(0x88accbu));
        r.oval(x,y,a,a);
        r.brush->SetColor(D2D1::ColorF(0xcfe6f7u));
        r.oval(x-.045f*a,y-.08f*a,.94f*a,.9f*a);
        r.brush->SetColor(color);
        r.oval(x-.11f*a,y-.17f*a,.83f*a,.79f*a);
    };
    for (auto b:balls) {
        float x=b.x,y=b.y,a=b.r;
        sphere(x,y,a);
        if (b.levels<2) continue;
        sphere(x,y-1.55f*a,.83f*a);
        if (b.levels<3) continue;
        float head=y-2.85f*a;
        sphere(x,head,.67f*a);
        r.brush->SetColor(D2D1::ColorF(0xc13243u));
        r.oval(x,head-.54f*a,.63f*a,.41f*a);
        r.brush->SetColor(color);
        r.oval(x,head-.4f*a,.69f*a,.13f*a);
        r.oval(x+.23f*a,head-.96f*a,.19f*a,.19f*a);
        r.brush->SetColor(D2D1::ColorF(0x182439u));
        for (int side:{-1,1}) r.oval(x+side*.25f*a,head-.1f*a,.09f*a,.09f*a);
        for (int i=0;i<3;++i) r.oval(x,y-i*.64f*a,.11f*a,.11f*a);
        r.brush->SetColor(D2D1::ColorF(0xf58532u));
        r.oval(x+.16f*a,head+.13f*a,.25f*a,.09f*a);
        r.brush->SetColor(D2D1::ColorF(0xc13243u));
        r.oval(x,y-2.22f*a,.69f*a,.14f*a);
        r.oval(x+.39f*a,y-1.92f*a,.13f*a,.41f*a);
        r.brush->SetColor(color);
    }
}
