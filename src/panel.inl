// Native controls share the overlay's UI thread. No second process is needed.
constexpr int featureCount=int(_countof(features));
constexpr int firstRow=100,clearButton=200,exitButton=201;
int unit(int n) {
    static int dpi=[] { HDC dc=GetDC(nullptr); int d=GetDeviceCaps(dc,LOGPIXELSX); ReleaseDC(nullptr,dc);
        RECT work{};
        if (SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0))
            d=std::min(d,int(std::max(64L,(work.bottom-work.top-56)*96/674)));
        return d; }();
    return MulDiv(n,dpi,96);
}
void refreshPanel() {
    if (panel) RedrawWindow(panel,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
void changeFeature(int i) {
    const auto& f=features[i];
    bool value=i==0 ? paused : !(cfg.*f.flag);
    if (!WritePrivateProfileStringW(L"WinterDesktop",f.key,value?L"true":L"false",ini.c_str())) {
        warning(L"Не удалось записать config.ini. Перенесите программу в доступную для записи папку.");
        return;
    }
    cfg.*f.flag=value;
    if (!i) {
        paused=!value;
        if (paused) hide();
    }
    if (!cfg.audio) audio.close();
    if (!cfg.toys || paused) demo=holding=keysHeld=false;
    snow.configure(cfg);
    Desktop copy=desktop;
    snow.layout(copy,origin);
    refreshPanel();
}
void pill(HDC dc,RECT rect,COLORREF color,int radius) {
    auto brush=CreateSolidBrush(color);
    auto old=SelectObject(dc,brush);
    auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
    RoundRect(dc,rect.left,rect.top,rect.right,rect.bottom,radius,radius);
    SelectObject(dc,pen);
    SelectObject(dc,old);
    DeleteObject(brush);
}
void label(HDC dc,RECT rect,const wchar_t* text,int size,COLORREF color,bool bold=false,bool center=false,const wchar_t* face=L"Segoe UI") {
    auto font=CreateFontW(-unit(size),0,0,0,bold?600:400,0,0,0,DEFAULT_CHARSET,
        0,0,CLEARTYPE_QUALITY,0,face);
    auto old=SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,color);
    DrawTextW(dc,text,-1,&rect,DT_SINGLELINE|DT_VCENTER|(center?DT_CENTER:DT_LEFT));
    SelectObject(dc,old);
    DeleteObject(font);
}
// Render the landscape at double resolution for smooth silhouettes.
void winterSky(HDC target,int skyWidth) {
    HDC dc=CreateCompatibleDC(target);
    if (!dc) return;
    auto bitmap=CreateCompatibleBitmap(target,1040,220);
    if (!bitmap) { DeleteDC(dc); return; }
    auto previous=SelectObject(dc,bitmap);
    SelectObject(dc,GetStockObject(NULL_PEN));
    SelectObject(dc,GetStockObject(DC_BRUSH));
    for (int y=0;y<220;++y) {
        SetDCBrushColor(dc,RGB(12+y/5,29+y/2,60+y/2));
        Rectangle(dc,0,y,1041,y+2);
    }
    auto disk=[&](int x,int y,int r,COLORREF c) {
        SetDCBrushColor(dc,c);
        Ellipse(dc,x-r,y-r,x+r,y+r);
    };
    for (int i=0;i<104;++i) {
        int x=(i*337+11)%1040,y=(i*97+i*i*3)%175;
        if (x>480 || y<28 || y>142)
            disk(x,y,1+i%3,RGB(186,230,255));
    }
    disk(816,82,53,RGB(73,139,184));
    disk(816,82,45,RGB(111,183,215));
    disk(816,82,38,RGB(229,249,255));
    auto triangle=[&](POINT a,POINT b,POINT c,COLORREF color){
        POINT points[]={a,b,c};
        SetDCBrushColor(dc,color);
        Polygon(dc,points,3);
    };
    auto peak=[&](int x,int y,int w) {
        triangle({x-w,220},{x,y},{x+w,220},RGB(111,161,200));
        triangle({x-20,220},{x,y},{x+w,220},RGB(53,99,150));
        triangle({x-w/3,y+(220-y)/3},{x,y},{x+9,y+24},RGB(223,246,255));
        triangle({x+9,y+24},{x,y},{x+w/3,y+(220-y)/3},RGB(161,210,240));
    };
    peak(539,108,185); peak(697,62,194); peak(928,94,180);
    peak(596,86,175); peak(755,126,155);
    for (int layer=0;layer<3;++layer) {
        COLORREF color=layer==0?RGB(38,82,124):layer==1?RGB(21,51,87):RGB(10,21,39);
        for (int x=-12;x<1080;x+=12+layer*6) {
            int base=174+layer*18+int(12*sinf(x*.012f+layer));
            int treeHeight=12+(x+15)*(layer+3)%28;
            if (x>930 || x<36) treeHeight+=layer*32;
            SetDCBrushColor(dc,color);
            Rectangle(dc,x-14,base,x+16,222);
            for (int k=0;k<4;++k) {
                int w=treeHeight*(k+3)/26+2;
                int y=base-treeHeight+k*treeHeight/5;
                triangle({x,y},{x-w,y+treeHeight/2},{x+w,y+treeHeight/2},color);
            }
        }
    }
    int mode=SetStretchBltMode(target,HALFTONE);
    SetBrushOrgEx(target,0,0,nullptr);
    StretchBlt(target,0,0,skyWidth,unit(110),dc,0,0,1040,220,SRCCOPY);
    SetStretchBltMode(target,mode);
    SelectObject(dc,previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
}
LRESULT CALLBACK settingsProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    constexpr auto bg=RGB(10,21,39),ink=RGB(238,246,255),ice=RGB(124,222,246);
    switch (msg) {
    // Windows runs a nested message loop while the settings panel is dragged.
    case WM_ENTERSIZEMOVE: SetTimer(h,1,16,nullptr); return 0;
    case WM_EXITSIZEMOVE: KillTimer(h,1); return 0;
    case WM_TIMER:
        if (w==1 && !paused && !resizePending && renderer.context) {
            poll();
            if (!game) {
                snow.tick(1.f/60,cfg.audio ? audio.sample() : Pulse{});
                if (!paintSnow()) resizePending=true;
            }
        }
        return 0;
    case WM_APP+9: showPanel(); return 0;
    case WM_CLOSE: ShowWindow(h,SW_HIDE); return 0;
    case WM_COMMAND: {
        int id=LOWORD(w);
        if (id==IDCANCEL) ShowWindow(h,SW_HIDE);
        if (id==clearButton) {demo=false; reset(false);}
        if (id==exitButton) PostQuitMessage(0);
        if (id>=firstRow && id<firstRow+featureCount) changeFeature(id-firstRow);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(h,&ps);
        RECT area{};
        GetClientRect(h,&area);
        auto brush=CreateSolidBrush(bg);
        FillRect(dc,&area,brush);
        DeleteObject(brush);
        winterSky(dc,area.right);
        label(dc,{unit(25),unit(12),area.right,unit(53)},L"WinterDesktop",30,ink,true);
        pill(dc,{unit(26),unit(54),unit(213),unit(78)},RGB(12,32,58),unit(22));
        label(dc,{unit(26),unit(54),unit(213),unit(78)},L"Настройки снегопада",14,RGB(219,245,255),true,true);
        auto section=[&](int y,const wchar_t* name) {
            label(dc,{unit(27),unit(y),area.right,unit(y+30)},name,12,RGB(142,193,222),true);
        };
        section(160,L"СНЕГ И СУГРОБЫ");
        section(350,L"ВЗАИМОДЕЙСТВИЕ");
        label(dc,{0,unit(582),area.right,unit(610)},L"Удерживайте оба Shift, чтобы слепить снежок",13,RGB(159,187,211),false,true);
        EndPaint(h,&ps);
        return 0;
    }
    case WM_DRAWITEM: {
        auto& d=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
        HDC dc=d.hDC;
        RECT area=d.rcItem;
        auto brush=CreateSolidBrush(bg);
        FillRect(dc,&area,brush);
        DeleteObject(brush);
        int i=int(d.CtlID)-firstRow;
        bool row=i>=0 && i<featureCount;
        bool on=row && (i==0?!paused:cfg.*features[i].flag);
        bool pressed=(d.itemState&ODS_SELECTED)!=0;
        bool clear=d.CtlID==clearButton;
        COLORREF fill=pressed?RGB(45,85,114):!row?(clear?ice:RGB(29,45,66)):
            !i?RGB(25,66,96):RGB(20,37,60);
        pill(dc,area,fill,unit(row && i?8:20));
        if (row) {
            constexpr const wchar_t* icons[]={L"\u2744",L"\uE7F4",L"\uE7F8",L"\uE8A7",L"\uE945",
                L"\uE962",L"\uE75C",L"\uE7FC",L"\uE767",L"\uE740"};
            static_assert(_countof(icons)==featureCount);
            label(dc,{unit(9),0,unit(46),area.bottom},icons[i],i?16:25,on?ice:RGB(133,156,181),
                false,true,i?L"Segoe MDL2 Assets":L"Segoe UI Symbol");
            int x=area.right-unit(57),y=area.bottom/2;
            pill(dc,{x,y-unit(10),x+unit(40),y+unit(10)},on?ice:RGB(66,87,111),unit(20));
            x+=unit(on?23:3);
            pill(dc,{x,y-unit(7),x+unit(14),y+unit(7)},on?bg:ink,unit(14));
            area.left+=unit(48);
            area.right-=unit(64);
            label(dc,area,features[i].title,i?15:19,ink,!i);
        } else label(dc,area,clear?L"Очистить снег":L"Выйти из приложения",15,clear&&!pressed?bg:ink,true,true);
        if (d.itemState&ODS_FOCUS) { RECT focus=d.rcItem; InflateRect(&focus,-4,-4); DrawFocusRect(dc,&focus); }
        return TRUE;
    }
    }
    return DefWindowProcW(h,msg,w,l);
}
void showPanel() {
    if (!panel) {
        WNDCLASSW wc{};
        wc.lpfnWndProc=settingsProc;
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpszClassName=L"WinterSettings";
        wc.hIcon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(101));
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        RegisterClassW(&wc);
        DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
        RECT bounds{0,0,unit(520),unit(674)};
        AdjustWindowRect(&bounds,style,FALSE);
        panel=CreateWindowW(wc.lpszClassName,L"WinterDesktop — Настройки",style,
            CW_USEDEFAULT,CW_USEDEFAULT,bounds.right-bounds.left,bounds.bottom-bounds.top,
            nullptr,nullptr,wc.hInstance,nullptr);
        if (!panel) { warning(L"Не удалось открыть настройки."); return; }
        static HICON panelSmallIcon=snowIcon();
        SendMessageW(panel,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(wc.hIcon));
        if (panelSmallIcon) SendMessageW(panel,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(panelSmallIcon));
        auto button=[&](int id,const wchar_t* text,int x,int y,int widthDip,int heightDip) {
            CreateWindowW(L"BUTTON",text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                unit(x),unit(y),unit(widthDip),unit(heightDip),panel,
                reinterpret_cast<HMENU>(INT_PTR(id)),wc.hInstance,nullptr);
        };
        for (int i=0;i<featureCount;++i)
            button(firstRow+i,features[i].title,20,i==0?110:i<5?190+(i-1)*40:380+(i-5)*40,480,i?38:48);
        button(clearButton,L"Очистить снег",20,614,234,42);
        button(exitButton,L"Выйти из приложения",266,614,234,42);
    }
    ShowWindow(panel,IsIconic(panel)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(panel);
    refreshPanel();
}
