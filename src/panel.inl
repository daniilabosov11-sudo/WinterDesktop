// Native controls share the overlay's UI thread. No second process is needed.
constexpr int featureCount=int(_countof(features));
constexpr int firstRow=100,clearButton=200,exitButton=201;
int unit(int n) {
    static int dpi=[] { HDC dc=GetDC(nullptr); int d=GetDeviceCaps(dc,LOGPIXELSX); ReleaseDC(nullptr,dc);
        RECT work{};
        if (SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0))
            d=std::min(d,int(std::max(64L,(work.bottom-work.top-56)*96/604)));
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
void label(HDC dc,RECT rect,const wchar_t* text,int size,COLORREF color,bool bold=false,bool center=false) {
    auto font=CreateFontW(-unit(size),0,0,0,bold?600:400,0,0,0,DEFAULT_CHARSET,
        0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    auto old=SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,color);
    DrawTextW(dc,text,-1,&rect,DT_SINGLELINE|DT_VCENTER|(center?DT_CENTER:DT_LEFT));
    SelectObject(dc,old);
    DeleteObject(font);
}
LRESULT CALLBACK settingsProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    constexpr auto bg=RGB(15,23,38),ink=RGB(238,246,255),ice=RGB(113,215,255);
    switch (msg) {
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
        label(dc,{unit(24),unit(10),area.right,unit(52)},L"WinterDesktop",26,ink,true);
        label(dc,{unit(25),unit(48),area.right,unit(76)},L"Настройки сохраняются автоматически",14,RGB(165,187,210));
        label(dc,{unit(25),unit(507),area.right,unit(539)},L"Оба Shift — снежок     •     Закрыть окно — свернуть в трей",13,RGB(165,187,210));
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
        pill(dc,area,(d.itemState&ODS_SELECTED)?RGB(55,81,110):
            (row && !i?RGB(29,62,91):RGB(29,42,62)),unit(14));
        if (row) {
            int x=area.right-unit(62),y=area.bottom/2;
            pill(dc,{x,y-unit(11),x+unit(44),y+unit(11)},on?ice:RGB(79,96,119),unit(22));
            x+=unit(on?25:3);
            pill(dc,{x,y-unit(8),x+unit(16),y+unit(8)},on?bg:ink,unit(16));
            area.left+=unit(16);
            label(dc,area,features[i].title,i?15:18,ink,!i);
        } else label(dc,area,d.CtlID==clearButton?L"Очистить снег":L"Выйти из приложения",15,ice,true,true);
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
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        RegisterClassW(&wc);
        DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
        RECT bounds{0,0,unit(490),unit(604)};
        AdjustWindowRect(&bounds,style,FALSE);
        panel=CreateWindowW(wc.lpszClassName,L"WinterDesktop — Настройки",style,
            CW_USEDEFAULT,CW_USEDEFAULT,bounds.right-bounds.left,bounds.bottom-bounds.top,
            nullptr,nullptr,wc.hInstance,nullptr);
        if (!panel) { warning(L"Не удалось открыть настройки."); return; }
        auto button=[&](int id,const wchar_t* text,int x,int y,int widthDip,int heightDip) {
            CreateWindowW(L"BUTTON",text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                unit(x),unit(y),unit(widthDip),unit(heightDip),panel,
                reinterpret_cast<HMENU>(INT_PTR(id)),wc.hInstance,nullptr);
        };
        for (int i=0;i<featureCount;++i)
            button(firstRow+i,features[i].title,20,84+i*47,450,42);
        button(clearButton,L"Очистить снег",20,546,216,40);
        button(exitButton,L"Выйти из приложения",244,546,226,40);
    }
    ShowWindow(panel,IsIconic(panel)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(panel);
    refreshPanel();
}
