/* Exercise the actual window procedures and public panel API on test-owned HWNDs. */
#define UI_HOST_TEST 1
#include "../examples/framework_host/main.c"

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"window motion line %d: %s\n",__LINE__,#x); ++failures; } } while (0)

static void dispatch_pending(void)
{
    MSG message;
    while(PeekMessageW(&message,NULL,0,0,PM_REMOVE)){
        if(message.message!=WM_QUIT){TranslateMessage(&message);DispatchMessageW(&message);}
    }
}

static int await_alpha(HWND window,BYTE target)
{
    ULONGLONG deadline=GetTickCount64()+1500;
    BYTE alpha=0;HWND capture=GetCapture();unsigned ticks=0;
    while(IsWindow(window)&&GetTickCount64()<deadline){
        MSG message;
        if(GetLayeredWindowAttributes(window,NULL,&alpha,NULL)&&alpha==target)return 1;
        /* Run the real window loop so low-priority WM_TIMER and paint messages
           can be generated. This synthetic hold has no pointer movement. */
        if(PeekMessageW(&message,NULL,0,0,PM_REMOVE)){
            if(capture&&message.hwnd==capture&&message.message==WM_MOUSEMOVE)continue;
            if(message.hwnd==window&&message.message==WM_TIMER&&message.wParam==UI_WINDOW_FADE_TIMER)++ticks;
            if(message.message!=WM_QUIT){TranslateMessage(&message);DispatchMessageW(&message);}
            if(!IsWindow(window))fprintf(stderr,"Animation window dismissed while processing message 0x%x.\n",message.message);
        }else MsgWaitForMultipleObjectsEx(0,NULL,16,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    fprintf(stderr,"alpha target %u, observed %u, timer ticks %u, live %d, visible %d, capture changed %d\n",
            (unsigned)target,(unsigned)alpha,ticks,IsWindow(window),IsWindowVisible(window),GetCapture()!=capture);
    return 0;
}

typedef struct {const wchar_t *name;HWND window;} layer_search_t;

static BOOL CALLBACK find_preview(HWND window,LPARAM out)
{
    layer_search_t *layer=(layer_search_t *)out;
    wchar_t name[64];
    if(IsWindowVisible(window)&&GetClassNameW(window,name,64)&&!wcscmp(name,layer->name)){
        layer->window=window;return FALSE;
    }
    return TRUE;
}

static HWND visible_layer(const wchar_t *name)
{
    layer_search_t layer={name,NULL};
    EnumThreadWindows(GetCurrentThreadId(),find_preview,(LPARAM)&layer);
    return layer.window;
}

static HWND current_preview(void){return visible_layer(L"UIFrameworkPanelDragPreview");}

static void check_dock_colors(HWND fill,ui_theme_mode_t mode,uint32_t dpi)
{
    HWND outline=visible_layer(L"UIFrameworkPanelDockOutline");
    COLORREF key=0,accent=mode==UI_THEME_DARK?RGB(137,174,221):RGB(70,108,154);
    BYTE alpha=0;DWORD flags=0;RECT a,b;
    CHECK(fill&&outline);if(!fill||!outline)return;
    CHECK(await_alpha(fill,mode==UI_THEME_DARK?20:18));
    CHECK(GetWindow(outline,GW_OWNER)==fill);
    CHECK(GetWindowRect(fill,&a)&&GetWindowRect(outline,&b)&&EqualRect(&a,&b));
    CHECK(GetLayeredWindowAttributes(outline,&key,&alpha,&flags)&&key==RGB(255,0,255)&&alpha==230&&flags==(LWA_ALPHA|LWA_COLORKEY));
    CHECK(SendMessageW(outline,WM_NCHITTEST,0,0)==HTTRANSPARENT);
    HDC display=GetDC(fill),dc=CreateCompatibleDC(display);
    HBITMAP pixels=CreateCompatibleBitmap(display,8,8);
    CHECK(display&&dc&&pixels);
    if(display&&dc&&pixels){
        HGDIOBJ old=SelectObject(dc,pixels);
        int edge=MulDiv(2,(int)dpi,96);
        SendMessageW(fill,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT);
        CHECK(GetPixel(dc,0,0)==accent&&GetPixel(dc,edge,edge)==accent);
        SendMessageW(outline,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT);
        CHECK(GetPixel(dc,edge-1,edge-1)==accent&&GetPixel(dc,edge,edge)==key);
        SelectObject(dc,old);
    }
    if(pixels)DeleteObject(pixels);if(dc)DeleteDC(dc);if(display)ReleaseDC(fill,display);
}

static RECT on_screen(HWND parent,ui_rect_t r,int dpi)
{
    RECT px={MulDiv(r.x,dpi,96),MulDiv(r.y,dpi,96),
             MulDiv(r.x+r.width,dpi,96),MulDiv(r.y+r.height,dpi,96)};
    POINT origin={0,0};ClientToScreen(parent,&origin);OffsetRect(&px,origin.x,origin.y);
    return px;
}

/* Read the visible overlay before release and the mounted panel window after it. */
static ui_rect_t check_drop(ui_host_t *host,const char *id,const char *label,int x,int y,ui_layout_region_t want)
{
    ui_shell_t *shell=ui_host_get_shell(host);
    HWND parent=(HWND)host->native_parent,overlay,window=(HWND)ui_content_slot_native_handle(ui_shell_get_content_slot(shell,id));
    ui_rect_t preview={0},frame={0},content={0};ui_layout_region_t region=UI_LAYOUT_REGION_NONE;
    ui_panel_layout_t initial={0},hover={0},landed={0};
    RECT shown={0},actual={0},outer,inner;int visible=0,floating=0;uint32_t dpi=0;
    CHECK(ui_host_get_dpi(host,&dpi)==UI_STATUS_OK);
    initial.size=hover.size=landed.size=sizeof(initial);
    CHECK(ui_shell_get_panel_layout(shell,id,&initial)==UI_STATUS_OK);
    CHECK(ui_shell_begin_panel_drag(shell,id)==UI_STATUS_OK);
    CHECK(ui_shell_update_panel_drag(shell,x,y,&preview,&region)==UI_STATUS_OK&&region==want);
    CHECK(ui_shell_get_panel_layout(shell,id,&hover)==UI_STATUS_OK&&!memcmp(&initial,&hover,sizeof(initial)));
    overlay=current_preview();CHECK(overlay&&GetWindowRect(overlay,&shown));
    ui_theme_info_t theme={0};theme.size=sizeof(theme);CHECK(ui_host_get_theme(host,&theme)==UI_STATUS_OK);
    check_dock_colors(overlay,theme.effective,dpi);
    SendMessageW(parent,WM_LBUTTONUP,0,MAKELPARAM(MulDiv(x,(int)dpi,96),MulDiv(y,(int)dpi,96)));
    CHECK(!current_preview()&&!visible_layer(L"UIFrameworkPanelDockOutline")&&GetCapture()!=parent);
    CHECK(ui_shell_get_panel_layout(shell,id,&landed)==UI_STATUS_OK&&landed.dock_region==want&&!landed.floating);
    CHECK(ui_shell_get_slot_state(shell,id,&frame,&content,&visible,&floating)==UI_STATUS_OK&&visible&&!floating);
    CHECK(frame.width>0&&frame.height>0&&content.width>0&&content.height>0);
    CHECK(ui_content_slot_native_handle(ui_shell_get_content_slot(shell,id))==window&&GetWindowRect(window,&actual));
    outer=on_screen(parent,frame,(int)dpi);inner=on_screen(parent,content,(int)dpi);
    CHECK(EqualRect(&inner,&actual));
    printf("DOCK %s dpi=%u preview=[%ld,%ld,%ld,%ld] landed=[%ld,%ld,%ld,%ld] contentHWND=[%ld,%ld,%ld,%ld]\n",
           label,dpi,shown.left,shown.top,shown.right,shown.bottom,outer.left,outer.top,outer.right,outer.bottom,
           actual.left,actual.top,actual.right,actual.bottom);
    CHECK(!memcmp(&preview,&frame,sizeof(frame))&&EqualRect(&outer,&shown));
    return frame;
}

static void panel_drag(void)
{
    ui_host_config_t hc={0};ui_layout_desc_t layout={0};ui_panel_desc_t panel={0};
    ui_native_shell_config_t config={0};ui_host_t *host;ui_native_shell_t *native=NULL;
    ui_shell_t *shell;ui_content_slot_t *slot;ui_panel_layout_t state={0},saved;
    ui_rect_t before,after,preview;ui_layout_region_t region;RECT origin,now;
    HWND root,container,popup,overlay;BOOL full=FALSE;POINT point;LONG_PTR style;
    root=CreateWindowW(L"STATIC",L"Panel motion",WS_OVERLAPPEDWINDOW,50,50,920,680,NULL,NULL,GetModuleHandleW(NULL),NULL);
    CHECK(root);if(!root)return;
    ShowWindow(root,SW_SHOWNOACTIVATE);
    hc.size=sizeof(hc);hc.api_version=UI_FRAMEWORK_API_VERSION;hc.native_parent=root;
    host=ui_host_create(&hc);CHECK(host);if(!host)goto done;
    CHECK(ui_host_set_dpi(host,96)==UI_STATUS_OK);
    layout.size=sizeof(layout);layout.left_sidebar_width=240;layout.right_sidebar_width=301;
    layout.menu_bar_height=20;layout.status_bar_height=12;layout.main_min_width=280;
    CHECK(ui_host_set_layout(host,&layout)==UI_STATUS_OK);
    CHECK(ui_host_resize(host,900,600)==UI_STATUS_OK);
    panel.size=sizeof(panel);panel.id="tools";panel.title="Tools";panel.kind=UI_PANEL_SIDEBAR;
    panel.entry_url="";panel.preferred_width=240;
    CHECK(ui_host_register_panel(host,&panel)==UI_STATUS_OK);
    config.size=sizeof(config);config.host=host;config.native_parent=root;
    native=ui_native_shell_create_web(&config);CHECK(native);if(!native)goto done;
    shell=ui_host_get_shell(host);
    CHECK(ui_shell_reset_layout(shell)==UI_STATUS_OK);
    state.size=sizeof(state);
    CHECK(ui_shell_get_panel_layout(shell,"tools",&state)==UI_STATUS_OK);
    state.dock_region=UI_LAYOUT_REGION_LEFT_SIDEBAR;state.floating=1;state.closed=state.collapsed=0;
    state.dpi=96;state.floating_rect=(ui_rect_t){140,110,320,240};
    CHECK(ui_shell_set_panel_layout(shell,"tools",&state)==UI_STATUS_OK);
    slot=ui_shell_get_content_slot(shell,"tools");container=(HWND)ui_content_slot_native_handle(slot);popup=GetParent(container);
    CHECK(container&&popup&&IsWindowVisible(popup));if(!container||!popup)goto done;
    CHECK((GetWindowLongPtrW(popup,GWL_STYLE)&WS_THICKFRAME)!=0);
    CHECK(ui_content_slot_get_pixel_rect(slot,&before)==UI_STATUS_OK);
    GetWindowRect(popup,&origin);
    CHECK(SendMessageW(popup,WM_NCHITTEST,0,MAKELPARAM(origin.right-2,origin.bottom-2))==HTBOTTOMRIGHT);
    CHECK(SetWindowPos(popup,NULL,0,0,origin.right-origin.left+60,origin.bottom-origin.top+40,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));
    CHECK(ui_content_slot_get_pixel_rect(slot,&after)==UI_STATUS_OK);
    CHECK(after.width==before.width+60&&after.height==before.height+40);
    GetWindowRect(popup,&origin);
    CHECK(ui_shell_get_panel_layout(shell,"tools",&state)==UI_STATUS_OK);saved=state;
    SystemParametersInfoW(SPI_GETDRAGFULLWINDOWS,0,&full,0);
    CHECK(ui_shell_begin_panel_drag(shell,"tools")==UI_STATUS_OK&&GetCapture()==root);
    CHECK(ui_shell_update_panel_drag(shell,410,220,&preview,&region)==UI_STATUS_OK&&region==UI_LAYOUT_REGION_NONE);
    point=(POINT){preview.x,preview.y};ClientToScreen(root,&point);GetWindowRect(popup,&now);
    if(full){
        CHECK(now.left==point.x&&now.top==point.y);
        CHECK(!current_preview());
    }else{
        CHECK(EqualRect(&now,&origin));overlay=current_preview();CHECK(overlay&&await_alpha(overlay,45));
    }
    CHECK(ui_shell_get_panel_layout(shell,"tools",&state)==UI_STATUS_OK);
    CHECK(!memcmp(&state.floating_rect,&saved.floating_rect,sizeof(state.floating_rect)));
    SendMessageW(root,WM_KEYDOWN,VK_ESCAPE,0);GetWindowRect(popup,&now);
    CHECK(EqualRect(&origin,&now)&&GetCapture()!=root&&!current_preview());
    CHECK(ui_shell_begin_panel_drag(shell,"tools")==UI_STATUS_OK);
    CHECK(ui_shell_update_panel_drag(shell,455,215,&preview,&region)==UI_STATUS_OK);
    ReleaseCapture();GetWindowRect(popup,&now);
    CHECK(EqualRect(&origin,&now)&&!current_preview());
    CHECK(ui_shell_begin_panel_drag(shell,"tools")==UI_STATUS_OK);
    CHECK(ui_shell_update_panel_drag(shell,460,255,&preview,&region)==UI_STATUS_OK&&region==UI_LAYOUT_REGION_NONE);
    CHECK(ui_shell_end_panel_drag(shell,1)==UI_STATUS_OK);
    GetWindowRect(popup,&now);CHECK(ui_shell_get_panel_layout(shell,"tools",&state)==UI_STATUS_OK);
    CHECK(state.floating&&state.floating_rect.x==MulDiv(now.left,96,(int)state.dpi)&&
          state.floating_rect.y==MulDiv(now.top,96,(int)state.dpi)&&GetCapture()!=root);
    saved=state;
    CHECK(ui_shell_begin_panel_drag(shell,"tools")==UI_STATUS_OK);
    CHECK(ui_shell_update_panel_drag(shell,410,220,&preview,&region)==UI_STATUS_OK&&region==UI_LAYOUT_REGION_NONE);
    GetWindowRect(popup,&origin);
    CHECK(ui_shell_update_panel_drag(shell,10,200,&preview,&region)==UI_STATUS_OK&&region==UI_LAYOUT_REGION_LEFT_SIDEBAR);
    GetWindowRect(popup,&now);
    if(full)CHECK(now.left==origin.left-400&&now.top==origin.top-20);
    overlay=current_preview();CHECK(overlay);
    if(overlay){
        if(full){
            SendMessageW(root,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(410,220));
            CHECK(!IsWindowVisible(overlay));
            SendMessageW(root,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(10,200));
            CHECK(current_preview()==overlay);
        }
        style=GetWindowLongPtrW(overlay,GWL_EXSTYLE);
        CHECK((style&WS_EX_NOACTIVATE)&&(style&WS_EX_TRANSPARENT)&&!(style&WS_EX_TOPMOST));
        CHECK(GetWindow(overlay,GW_OWNER)==root);
        CHECK(SendMessageW(overlay,WM_NCHITTEST,0,0)==HTTRANSPARENT);
        check_dock_colors(overlay,UI_THEME_LIGHT,96);
        CHECK(ui_host_set_theme(host,UI_THEME_DARK)==UI_STATUS_OK);
        check_dock_colors(overlay,UI_THEME_DARK,96);
        point=(POINT){preview.x,preview.y};ClientToScreen(root,&point);GetWindowRect(overlay,&now);
        CHECK(now.left==point.x&&now.top==point.y&&now.right-now.left==preview.width&&now.bottom-now.top==preview.height);
    }
    CHECK(ui_shell_update_panel_drag(shell,450,570,&preview,&region)==UI_STATUS_OK&&region==UI_LAYOUT_REGION_BOTTOM);
    /* Release over the opposite edge without a last WM_MOUSEMOVE. */
    SendMessageW(root,WM_LBUTTONUP,0,MAKELPARAM(850,200));
    CHECK(ui_shell_get_panel_layout(shell,"tools",&state)==UI_STATUS_OK);
    CHECK(!state.floating&&state.dock_region==UI_LAYOUT_REGION_RIGHT_SIDEBAR&&GetCapture()!=root&&!current_preview());
    CHECK(ui_content_slot_native_handle(slot)==container);
    CHECK(!memcmp(&saved.floating_rect,&state.floating_rect,sizeof(state.floating_rect)));
    CHECK(ui_host_set_dpi(host,144)==UI_STATUS_OK);
    CHECK(ui_host_resize(host,901,601)==UI_STATUS_OK);
    check_drop(host,"tools","asymmetric-150pct",810,211,UI_LAYOUT_REGION_RIGHT_SIDEBAR);
    ShowWindow(root,SW_HIDE);
    CHECK(ui_shell_begin_panel_drag(shell,"tools")==UI_STATUS_OK);
    CHECK(ui_shell_update_panel_drag(shell,10,200,&preview,&region)==UI_STATUS_OK&&!current_preview());
    CHECK(ui_shell_end_panel_drag(shell,0)==UI_STATUS_OK);
    CHECK(ui_host_resize(host,500,601)==UI_STATUS_OK);
    CHECK(ui_shell_begin_panel_drag(shell,"tools")==UI_STATUS_OK);
    CHECK(ui_shell_update_panel_drag(shell,495,150,&preview,&region)==UI_STATUS_OK&&region==UI_LAYOUT_REGION_NONE);
    CHECK(ui_shell_end_panel_drag(shell,0)==UI_STATUS_OK);
    printf("Panel resize, full-window drag preference=%d, rollback, three dock targets and release geometry checked.\n",full);
done:
    if(native)ui_native_shell_destroy(native);
    if(host)ui_host_destroy(host);
    DestroyWindow(root);
}

/* Drive the visible host chrome and its real capture owner. Move only the test
   window under the cursor so WM_SETCURSOR can hit-test without moving the mouse. */
static int press_handle(host_window_t *h,HWND owner,const char *id,int fx,int fy,LPCTSTR cursor,POINT *in_owner)
{
    ui_rect_t r={0};RECT window;POINT p,screen,pointer;MSG m;
    if(ui_web_view_get_element_rect(h->view,id,&r)!=UI_STATUS_OK||r.width<1||r.height<1){CHECK(0&&"missing visible handle");return 0;}
    p.x=MulDiv(r.x+(r.width-1)*fx/100,(int)h->dpi,96);p.y=MulDiv(r.y+(r.height-1)*fy/100,(int)h->dpi,96);
    /* WM_SETCURSOR reads the physical pointer. Establish that precondition
       before testing it, even if moving the frame crossed the work-area edge. */
    for(int move=0;;++move){
        screen=p;ClientToScreen(h->web_hwnd,&screen);
        if(!GetCursorPos(&pointer)||!GetWindowRect(h->hwnd,&window)){CHECK(0&&"read hover coordinates");return 0;}
        if(screen.x==pointer.x&&screen.y==pointer.y)break;
        if(move==3){CHECK(0&&"align test handle under pointer");return 0;}
        SetWindowPos(h->hwnd,NULL,window.left+pointer.x-screen.x,window.top+pointer.y-screen.y,
                     0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSENDCHANGING);
    }
    HRGN area=CreateRectRgn(0,0,0,0);
    CHECK(area&&GetWindowRgn(h->web_hwnd,area)>NULLREGION&&PtInRegion(area,p.x,p.y));if(area)DeleteObject(area);
    SendMessageW(h->web_hwnd,WM_MOUSEMOVE,0,MAKELPARAM(p.x,p.y));
    SendMessageW(h->web_hwnd,WM_SETCURSOR,(WPARAM)h->web_hwnd,MAKELPARAM(HTCLIENT,WM_MOUSEMOVE));
    HCURSOR shown=GetCursor(),expected=LoadCursor(NULL,cursor);
    if(shown!=expected){POINT at;GetCursorPos(&at);ScreenToClient(h->web_hwnd,&at);
        fprintf(stderr,"Hover %s requested at %ld,%ld; pointer at %ld,%ld; cursor %p expected %p.\n",
                id,p.x,p.y,at.x,at.y,(void *)shown,(void *)expected);}
    CHECK(shown==expected);CHECK(GetCapture()!=owner&&!current_preview());
    *in_owner=p;MapWindowPoints(h->web_hwnd,owner,in_owner,1);
    SendMessageW(h->web_hwnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
    while(PeekMessageW(&m,h->hwnd,HOST_ACTION_MESSAGE,HOST_ACTION_MESSAGE,PM_REMOVE))DispatchMessageW(&m);
    CHECK(GetCapture()==owner);return GetCapture()==owner;
}

static void sidebar_handles(host_window_t *h,ui_host_t *host)
{
    ui_shell_t *shell=ui_host_get_shell(host);HWND owner=(HWND)host->native_parent;
    ui_rect_t a,b,first,second;POINT p;
    for(int side=0;side<2;++side){
        const char *edge=side?"split-right":"split-left";
        ui_layout_region_t region=side?UI_LAYOUT_REGION_RIGHT_SIDEBAR:UI_LAYOUT_REGION_LEFT_SIDEBAR;
        CHECK(ui_host_get_rect(host,region,&a)==UI_STATUS_OK);
        if(!press_handle(h,owner,edge,50,side?78:22,IDC_SIZEWE,&p))return;
        p.x+=MulDiv(side?-36:36,(int)h->dpi,96);
        SendMessageW(owner,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));SendMessageW(owner,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
        CHECK(ui_host_get_rect(host,region,&b)==UI_STATUS_OK&&b.width>=a.width+30&&b.width<=a.width+42);
        CHECK(GetCapture()!=owner);layout(h);
    }
    CHECK(ui_shell_get_slot_state(shell,"tree",&a,NULL,NULL,NULL)==UI_STATUS_OK);
    CHECK(ui_shell_get_slot_state(shell,"viewport",&b,NULL,NULL,NULL)==UI_STATUS_OK);
    const char *upper=a.y<b.y?"tree":"viewport",*lower=a.y<b.y?"viewport":"tree";char seam[64];
    snprintf(seam,sizeof(seam),"split-after-%s",upper);
    CHECK(ui_shell_get_slot_state(shell,upper,&first,NULL,NULL,NULL)==UI_STATUS_OK);
    CHECK(ui_shell_get_slot_state(shell,lower,&second,NULL,NULL,NULL)==UI_STATUS_OK);
    if(!press_handle(h,owner,seam,67,50,IDC_SIZENS,&p))return;
    p.y+=MulDiv(32,(int)h->dpi,96);
    SendMessageW(owner,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));SendMessageW(owner,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    CHECK(ui_shell_get_slot_state(shell,upper,&a,NULL,NULL,NULL)==UI_STATUS_OK&&a.height>=first.height+28);
    CHECK(ui_shell_get_slot_state(shell,lower,&b,NULL,NULL,NULL)==UI_STATUS_OK&&a.y+a.height==b.y&&b.y+b.height==second.y+second.height);
    CHECK(GetCapture()!=owner);layout(h);

    /* The top padding is outside the title text and clear of both caption buttons. */
    ui_panel_layout_t before={0},after={0};before.size=after.size=sizeof(before);
    CHECK(ui_shell_get_panel_layout(shell,"form",&before)==UI_STATUS_OK);
    if(!press_handle(h,owner,"panel-handle-form",35,3,IDC_SIZEALL,&p))return;
    CHECK(!current_preview());SendMessageW(owner,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    CHECK(!current_preview()&&GetCapture()!=owner&&ui_shell_get_panel_layout(shell,"form",&after)==UI_STATUS_OK&&!memcmp(&before,&after,sizeof(after)));
    if(!press_handle(h,owner,"panel-handle-form",35,3,IDC_SIZEALL,&p))return;
    p.x-=MulDiv(28,(int)h->dpi,96);p.y+=MulDiv(42,(int)h->dpi,96);
    SendMessageW(owner,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));CHECK(current_preview());
    SendMessageW(owner,WM_KEYDOWN,VK_ESCAPE,0);
    CHECK(!current_preview()&&GetCapture()!=owner&&ui_shell_get_panel_layout(shell,"form",&after)==UI_STATUS_OK&&!memcmp(&before,&after,sizeof(after)));

    /* A button inside the draggable title keeps its click. */
    for(int folded=1;folded>=0;--folded){
        ui_rect_t button;MSG m;CHECK(ui_web_view_get_element_rect(h->view,"fold-form",&button)==UI_STATUS_OK);
        LPARAM at=MAKELPARAM(MulDiv(button.x+button.width/2,(int)h->dpi,96),MulDiv(button.y+button.height/2,(int)h->dpi,96));
        SendMessageW(h->web_hwnd,WM_LBUTTONDOWN,MK_LBUTTON,at);
        while(PeekMessageW(&m,h->hwnd,HOST_ACTION_MESSAGE,HOST_ACTION_MESSAGE,PM_REMOVE))DispatchMessageW(&m);
        CHECK(GetCapture()!=owner);SendMessageW(h->web_hwnd,WM_LBUTTONUP,0,at);
        while(PeekMessageW(&m,h->hwnd,HOST_ACTION_MESSAGE,HOST_ACTION_MESSAGE,PM_REMOVE))DispatchMessageW(&m);
        CHECK(ui_shell_get_panel_layout(shell,"form",&after)==UI_STATUS_OK&&after.collapsed==folded);layout(h);
    }
    after.dock_region=UI_LAYOUT_REGION_BOTTOM;
    CHECK(ui_shell_set_panel_layout(shell,"form",&after)==UI_STATUS_OK);layout(h);
    CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_BOTTOM,&a)==UI_STATUS_OK);
    if(!press_handle(h,owner,"split-bottom",60,50,IDC_SIZENS,&p))return;
    p.y-=MulDiv(32,(int)h->dpi,96);
    SendMessageW(owner,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));SendMessageW(owner,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_BOTTOM,&b)==UI_STATUS_OK&&b.height>=a.height+27&&b.height<=a.height+35);
    CHECK(GetCapture()!=owner);
}

/* Read the test window's presented client pixels. Printing a window can repaint
   it and hide exactly the damage this test is looking for. */
static HBITMAP presented_frame(HWND root,RECT *client,uint32_t **pixels)
{
    BITMAPINFO info={0};HDC source=GetDCEx(root,NULL,DCX_CACHE),copy=CreateCompatibleDC(NULL);
    GetClientRect(root,client);info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=client->right;info.bmiHeader.biHeight=-client->bottom;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    HBITMAP bitmap=CreateDIBSection(copy,&info,DIB_RGB_COLORS,(void **)pixels,NULL,0);
    int ok=0;
    if(bitmap&&source&&copy){HGDIOBJ old=SelectObject(copy,bitmap);
        ok=BitBlt(copy,0,0,client->right,client->bottom,source,0,0,SRCCOPY);GdiFlush();SelectObject(copy,old);}
    if(copy)DeleteDC(copy);if(source)ReleaseDC(root,source);
    if(!ok&&bitmap){DeleteObject(bitmap);bitmap=NULL;}return bitmap;
}

static void save_drag_frame(const wchar_t *label,RECT r,const uint32_t *bits)
{
    wchar_t prefix[MAX_PATH],path[2*MAX_PATH];FILE *file=NULL;
    DWORD length=GetEnvironmentVariableW(L"UI_SIDEBAR_CAPTURE",prefix,MAX_PATH);
    if(!length||length>=MAX_PATH)return;
    if(swprintf_s(path,2*MAX_PATH,L"%ls-%ls.bmp",prefix,label)>0&&!_wfopen_s(&file,path,L"wb")){
        BITMAPINFOHEADER info={0};BITMAPFILEHEADER head={0};const DWORD bytes=(DWORD)r.right*r.bottom*4;
        info.biSize=sizeof(info);info.biWidth=r.right;info.biHeight=-r.bottom;info.biPlanes=1;info.biBitCount=32;
        head.bfType=0x4d42;head.bfOffBits=sizeof(head)+sizeof(info);head.bfSize=head.bfOffBits+bytes;
        CHECK(fwrite(&head,sizeof(head),1,file)==1&&fwrite(&info,sizeof(info),1,file)==1&&fwrite(bits,1,bytes,file)==bytes);fclose(file);
    }else CHECK(0&&"save drag frame");
}

static void check_presented_content(host_window_t *h,ui_host_t *host,const wchar_t *label)
{
    static const char *panes[]={"viewport","tree","form",NULL};
    ui_shell_t *shell=ui_host_get_shell(host);RECT bounds,reference;uint32_t *live=NULL,*clean=NULL;
    (void)DwmFlush();HBITMAP first=presented_frame(h->hwnd,&bounds,&live);
    if(first)save_drag_frame(label,bounds,live);
    /* Independent oracle, used only after reading the live frame. */
    MSG pending;
    while(PeekMessageW(&pending,h->hwnd,HOST_REFRESH_MESSAGE,HOST_REFRESH_MESSAGE,PM_REMOVE))DispatchMessageW(&pending);
    RedrawWindow(h->hwnd,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);(void)DwmFlush();
    HBITMAP second=presented_frame(h->hwnd,&reference,&clean);
    CHECK(first&&second&&EqualRect(&bounds,&reference));
    if(first&&second&&EqualRect(&bounds,&reference))for(size_t i=0;i<4;++i){
        ui_rect_t content;RECT region,clip,body;unsigned different=0,body_difference=0,black=0,white=0,orange=0;
        ui_rect_t frame;
        CHECK(ui_shell_get_slot_state(shell,panes[i],&frame,&content,NULL,NULL)==UI_STATUS_OK);
        body=on_screen((HWND)host->native_parent,content,(int)h->dpi);MapWindowPoints(NULL,h->hwnd,(POINT *)&body,2);
        region=on_screen((HWND)host->native_parent,i==2?frame:content,(int)h->dpi);
        MapWindowPoints(NULL,h->hwnd,(POINT *)&region,2);
        if(!IntersectRect(&clip,&region,&bounds)){CHECK(0&&"visible content");continue;}
        for(LONG y=clip.top;y<clip.bottom;++y)for(LONG x=clip.left;x<clip.right;++x){
            size_t pos=(size_t)y*bounds.right+x;uint32_t pixel=clean[pos]&0xffffffu;
            black+=pixel==0;white+=pixel==0xffffffu;orange+=pixel==0xff8000u;
            if((live[pos]&0xffffffu)!=pixel){++different;if(i==2&&x>=body.left&&x<body.right&&y>=body.top&&y<body.bottom)++body_difference;}
        }
        if(i==0)CHECK(black>500&&white>500);
        if(i==1){printf("THUMB %ls orange=%u\n",label,orange);CHECK(orange>100);}
        printf("PAINT %ls %s changed=%u\n",label,panes[i]?panes[i]:"table",different);
        if(i==2)printf("PROPERTY %ls body=%u chrome=%u\n",label,body_difference,different-body_difference);
        CHECK(different==0);
    }
    if(first)DeleteObject(first);if(second)DeleteObject(second);
}

/* Dispatch the real host action and any pending paints. During capture the
   fixture supplies its own moves solely to the capture window. */
static void flush_drag_messages(HWND owner)
{
    MSG m;
    while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){
        if(m.message==WM_QUIT||(m.hwnd==owner&&m.message==WM_MOUSEMOVE))continue;
        TranslateMessage(&m);DispatchMessageW(&m);
    }
}

static int grab_divider(host_window_t *h,HWND owner,const char *id)
{
    ui_rect_t edge={0};MSG m;
    CHECK(ui_web_view_get_element_rect(h->view,id,&edge)==UI_STATUS_OK&&edge.width>0&&edge.height>0);
    LPARAM down=MAKELPARAM(MulDiv(edge.x+edge.width/2,(int)h->dpi,96),MulDiv(edge.y+edge.height/2,(int)h->dpi,96));
    SendMessageW(h->web_hwnd,WM_LBUTTONDOWN,MK_LBUTTON,down);
    while(PeekMessageW(&m,h->hwnd,HOST_ACTION_MESSAGE,HOST_ACTION_MESSAGE,PM_REMOVE))DispatchMessageW(&m);
    CHECK(GetCapture()==owner);return GetCapture()==owner;
}

static LPARAM track_divider(host_window_t *h,HWND owner,int x,int y)
{
    MSG m;LPARAM at=MAKELPARAM(MulDiv(x,(int)h->dpi,96),MulDiv(y,(int)h->dpi,96));
    SendMessageW(owner,WM_MOUSEMOVE,MK_LBUTTON,at);
    /* A child may paint at its new size while the old chrome still clips it.
       Publish this move's chrome without draining all low-priority paints. */
    RedrawWindow(owner,NULL,NULL,RDW_UPDATENOW|RDW_ALLCHILDREN);
    while(PeekMessageW(&m,h->hwnd,HOST_REFRESH_MESSAGE,HOST_REFRESH_MESSAGE,PM_REMOVE))DispatchMessageW(&m);
    UpdateWindow(h->web_hwnd);return at;
}

static void sidebar_repaint(host_window_t *h,ui_host_t *host)
{
    const int stops[]={140,184,326,246,396,324,232,164};
    HWND owner=(HWND)host->native_parent;
    SetWindowPos(h->hwnd,HWND_TOPMOST,32,32,1180,750,SWP_NOACTIVATE);
    layout(h);dispatch_pending();
    for(int dark=0;dark<2;++dark){
        CHECK(ui_host_set_theme(host,dark?UI_THEME_DARK:UI_THEME_LIGHT)==UI_STATUS_OK);layout(h);dispatch_pending();
        check_presented_content(h,host,dark?L"dark-idle":L"light-idle");
        ui_rect_t initial={0};CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_LEFT_SIDEBAR,&initial)==UI_STATUS_OK);
        if(!grab_divider(h,owner,"split-left"))return;
        for(size_t i=0;i<sizeof(stops)/sizeof(stops[0]);++i){
            LPARAM at=track_divider(h,owner,stops[i],220);
            ui_rect_t actual;CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_LEFT_SIDEBAR,&actual)==UI_STATUS_OK&&actual.width==stops[i]);
            if(i==4)check_presented_content(h,host,dark?L"dark-grow":L"light-grow");
            if(i==6)check_presented_content(h,host,dark?L"dark-shrink":L"light-shrink");
            if(i+1==sizeof(stops)/sizeof(stops[0])){
                if(dark)SendMessageW(owner,WM_KEYDOWN,VK_ESCAPE,0);else SendMessageW(owner,WM_LBUTTONUP,0,at);
                flush_drag_messages(owner);CHECK(GetCapture()!=owner);
                CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_LEFT_SIDEBAR,&actual)==UI_STATUS_OK&&actual.width==(dark?initial.width:stops[i]));
                check_presented_content(h,host,dark?L"dark-cancel":L"light-release");
            }
        }
    }
    ui_rect_t right={0},tree={0},gl={0};ui_shell_t *shell=ui_host_get_shell(host);
    CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_RIGHT_SIDEBAR,&right)==UI_STATUS_OK);
    if(!grab_divider(h,owner,"split-right"))return;
    LPARAM at=track_divider(h,owner,right.x-54,220);check_presented_content(h,host,L"right-grow");
    SendMessageW(owner,WM_LBUTTONUP,0,at);flush_drag_messages(owner);
    CHECK(ui_shell_get_slot_state(shell,"tree",&tree,NULL,NULL,NULL)==UI_STATUS_OK);
    CHECK(ui_shell_get_slot_state(shell,"viewport",&gl,NULL,NULL,NULL)==UI_STATUS_OK);
    if(!grab_divider(h,owner,tree.y<gl.y?"split-after-tree":"split-after-viewport"))return;
    at=track_divider(h,owner,80,max(tree.y,gl.y)+46);check_presented_content(h,host,L"stack-resize");
    SendMessageW(owner,WM_LBUTTONUP,0,at);flush_drag_messages(owner);CHECK(GetCapture()!=owner);
}

static ui_event_callback_fn right_original_event;
static unsigned right_layouts;
static void right_event(const char *event,const char *json,void *data)
{
    if(!strcmp(event,"ui.host.layout_changed"))++right_layouts;
    if(right_original_event)right_original_event(event,json,data);
}

/* Hold a row response in flight while the divider moves within one column. */
static void hold_table_query(ui_component_t *table,const ui_component_query_t *q,void *data)
{
    (void)table;
    if(q->kind==UI_QUERY_ROWS)*(ui_component_query_t *)data=*q;
}

static ui_status_t submit_table_rows(ui_component_t *table,const ui_component_query_t *q,uint64_t total,uint64_t first_id)
{
    ui_row_t rows[128]={0};ui_cell_t cells[128]={0};char text[128][32];
    ui_component_batch_t batch={0};
    if(q->count>128||q->first>total)return UI_STATUS_INVALID_ARGUMENT;
    size_t count=q->count;
    if(total-q->first<count)count=(size_t)(total-q->first);
    for(size_t i=0;i<count;++i){
        uint64_t id=first_id+q->first+i;
        snprintf(text[i],sizeof(text[i]),"Coverage row %llu",(unsigned long long)id);
        cells[i].size=sizeof(cells[i]);cells[i].column_id="name";
        cells[i].kind=UI_VALUE_TEXT;cells[i].text=text[i];
        rows[i].size=sizeof(rows[i]);rows[i].id=id;rows[i].content_version=1;
        rows[i].title=text[i];rows[i].cells=&cells[i];rows[i].cell_count=1;
    }
    batch.size=sizeof(batch);batch.component_generation=q->component_generation;
    batch.request_id=q->request_id;batch.first=q->first;batch.total_count=total;
    batch.rows=rows;batch.row_count=count;
    return ui_component_submit(table,&batch);
}

static void right_table_range(host_window_t *h,ui_host_t *host)
{
    ui_shell_t *shell=ui_host_get_shell(host);
    ui_component_t *table=ui_component_find(host,"table");ui_component_query_t last={0};
    CHECK(table&&ui_component_set_source(table,hold_table_query,&last)==UI_STATUS_OK);if(!table)return;
    CHECK(ui_shell_resize_splitter(shell,UI_LAYOUT_REGION_RIGHT_SIDEBAR,NULL,320)==UI_STATUS_OK);
    ui_component_query_t pending=last;CHECK(pending.request_id&&pending.column_count>1);
    CHECK(ui_shell_resize_splitter(shell,UI_LAYOUT_REGION_RIGHT_SIDEBAR,NULL,321)==UI_STATUS_OK);
    CHECK(last.request_id==pending.request_id&&last.column_count==pending.column_count);
    ui_component_batch_t batch={0};batch.size=sizeof(batch);batch.component_generation=pending.component_generation;
    batch.request_id=pending.request_id;batch.first=pending.first;
    CHECK(ui_component_submit(table,&batch)==UI_STATUS_OK);
    CHECK(ui_shell_resize_splitter(shell,UI_LAYOUT_REGION_RIGHT_SIDEBAR,NULL,322)==UI_STATUS_OK&&last.request_id==pending.request_id);
    CHECK(ui_shell_resize_splitter(shell,UI_LAYOUT_REGION_RIGHT_SIDEBAR,NULL,546)==UI_STATUS_OK);
    CHECK(last.request_id!=pending.request_id&&last.column_count<pending.column_count);
    CHECK(ui_component_submit(table,&batch)==UI_STATUS_CANCELLED);

    CHECK(ui_shell_resize_splitter(shell,UI_LAYOUT_REGION_RIGHT_SIDEBAR,NULL,320)==UI_STATUS_OK);
    ui_component_query_t short_page=last;
    CHECK(short_page.count>3&&submit_table_rows(table,&short_page,3,1)==UI_STATUS_OK);
    CHECK(ui_shell_resize_splitter(shell,UI_LAYOUT_REGION_RIGHT_SIDEBAR,NULL,321)==UI_STATUS_OK&&last.request_id==short_page.request_id);

    CHECK(ui_component_set_source(table,hold_table_query,&last)==UI_STATUS_OK);
    CHECK(ui_shell_resize_splitter(shell,UI_LAYOUT_REGION_RIGHT_SIDEBAR,NULL,320)==UI_STATUS_OK);
    ui_component_query_t full=last;
    CHECK(full.request_id&&full.first==0&&full.first_column==0&&full.count>=7);
    if(!full.request_id||full.first||full.first_column||full.count<7)goto done;
    CHECK(submit_table_rows(table,&full,100000,1)==UI_STATUS_OK);
    uint64_t removed[]={1,2,3,4};
    CHECK(ui_component_remove_rows(table,removed,4)==UI_STATUS_OK);
    ui_component_state_t state={0};state.size=sizeof(state);
    CHECK(ui_component_get_state(table,&state)==UI_STATUS_OK&&state.row_count==full.count-4&&state.total_count==99996);

    /* The deleted IDs were at the front of the source. The next visible row was not cached. */
    uint64_t id=full.count+1;
    char cell_id[48],expected[32];
    snprintf(cell_id,sizeof(cell_id),"cell-%llu-name",(unsigned long long)id);
    snprintf(expected,sizeof(expected),"Coverage row %llu",(unsigned long long)id);
    ui_element_presentation_t cell={0};cell.size=sizeof(cell);
    CHECK(ui_component_get_presentation(table,cell_id,&cell)==UI_STATUS_NOT_FOUND);
    layout(h);dispatch_pending();
    ui_rect_t side={0};HWND owner=(HWND)host->native_parent;
    CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_RIGHT_SIDEBAR,&side)==UI_STATUS_OK&&side.width==320);
    if(!grab_divider(h,owner,"split-right"))goto done;
    track_divider(h,owner,side.x-1,220);
    CHECK(last.request_id!=full.request_id&&last.first==full.first&&last.count==full.count&&
          last.first_column==full.first_column&&last.column_count==full.column_count);
    if(last.request_id!=full.request_id)CHECK(submit_table_rows(table,&last,99996,5)==UI_STATUS_OK);
    ui_status_t cell_status=ui_component_get_presentation(table,cell_id,&cell);
    printf("TABLE_COVERAGE removed=4 before=%zu after_remove=%zu request_before=%llu request_after=%llu restored_cell=%d visible=%d\n",
           full.count,state.row_count,(unsigned long long)full.request_id,(unsigned long long)last.request_id,cell_status,cell.visible);
    CHECK(cell_status==UI_STATUS_OK&&cell.visible&&cell.clip.height>0&&cell.text_utf8&&!strcmp(cell.text_utf8,expected));
    uint64_t refill=last.request_id;
    LPARAM at=track_divider(h,owner,side.x,220);
    CHECK(last.request_id==refill);
    SendMessageW(owner,WM_LBUTTONUP,0,at);flush_drag_messages(owner);CHECK(GetCapture()!=owner);
done:
    CHECK(ui_component_set_source(table,NULL,NULL)==UI_STATUS_OK);
}

static void right_sidebar_drag(host_window_t *h,ui_host_t *host)
{
    /* A busy pointer can deliver several moves before the next idle WM_PAINT.
       Let the host publish its frame; the fixture must not paint it for it. */
    const int widths[]={320,348,396,440,462,421,380,335,282,312};
    HWND owner=(HWND)host->native_parent;
    LARGE_INTEGER frequency;QueryPerformanceFrequency(&frequency);
    SetWindowPos(h->hwnd,HWND_TOPMOST,32,32,1180,750,SWP_NOACTIVATE);
    layout(h);dispatch_pending();
    right_original_event=host->event_callback;host->event_callback=right_event;
    for(int dark=0;dark<2;++dark){
        ui_rect_t initial,side;MSG message;LPARAM at=0;LONGLONG input=0,present=0;
        CHECK(ui_host_set_theme(host,dark?UI_THEME_DARK:UI_THEME_LIGHT)==UI_STATUS_OK);layout(h);dispatch_pending();
        CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_RIGHT_SIDEBAR,&initial)==UI_STATUS_OK);
        if(!grab_divider(h,owner,"split-right"))break;
        for(size_t i=0;i<sizeof(widths)/sizeof(widths[0]);++i){
            int width=widths[i]+(dark&&i==9?8:0);
            int x=initial.x+initial.width-width;LARGE_INTEGER t0,t1,t2;
            at=MAKELPARAM(MulDiv(x,(int)h->dpi,96),MulDiv(220,(int)h->dpi,96));
            QueryPerformanceCounter(&t0);SendMessageW(owner,WM_MOUSEMOVE,MK_LBUTTON,at);QueryPerformanceCounter(&t1);
            if(i%3==1||i==8||i==9){
                while(PeekMessageW(&message,h->hwnd,HOST_REFRESH_MESSAGE,HOST_REFRESH_MESSAGE,PM_REMOVE))DispatchMessageW(&message);
            }
            QueryPerformanceCounter(&t2);input+=t1.QuadPart-t0.QuadPart;present+=t2.QuadPart-t1.QuadPart;
            printf("RAIL dark=%d move=%zu input=%.3f publish=%.3f\n",dark,i,
                1000.*(t1.QuadPart-t0.QuadPart)/frequency.QuadPart,1000.*(t2.QuadPart-t1.QuadPart)/frequency.QuadPart);
            CHECK(GetCapture()==owner&&ui_host_get_rect(host,UI_LAYOUT_REGION_RIGHT_SIDEBAR,&side)==UI_STATUS_OK&&side.width==width);
            if(i==3)check_presented_content(h,host,dark?L"right-track-dark":L"right-track-light");
            if(i==4)check_presented_content(h,host,dark?L"right-live-dark-out":L"right-live-light-out");
            if(i==8)check_presented_content(h,host,dark?L"right-live-dark-back":L"right-live-light-back");
        }
        right_layouts=0;
        for(int same=0;same<4;++same)SendMessageW(owner,WM_MOUSEMOVE,MK_LBUTTON,at);
        printf("RIGHT_DRAG %s moves=10 input_ms=%.2f publication_ms=%.2f same_position_layouts=%u\n",
               dark?"dark":"light",1000.0*(double)input/(double)frequency.QuadPart,
               1000.0*(double)present/(double)frequency.QuadPart,right_layouts);
        CHECK(right_layouts==0);
        if(dark)SendMessageW(owner,WM_KEYDOWN,VK_ESCAPE,0);else SendMessageW(owner,WM_LBUTTONUP,0,at);
        flush_drag_messages(owner);CHECK(GetCapture()!=owner);
        CHECK(ui_host_get_rect(host,UI_LAYOUT_REGION_RIGHT_SIDEBAR,&side)==UI_STATUS_OK&&side.width==(dark?initial.width:312));
        check_presented_content(h,host,dark?L"right-live-dark-cancel":L"right-live-light-release");
    }
    host->event_callback=right_original_event;
    right_table_range(h,host);
}

/* Sample changes on the real Light child surface, not an offline re-render.
 * Keep input local to this fixture, including the press and cancelled release. */
static void welcome_feedback(host_window_t *h)
{
    ui_element_presentation_t p={0};p.size=sizeof(p);
    layout(h);dispatch_pending();
    CHECK(!ui_web_view_get_presentation(h->view,"empty-chat",&p)&&p.visible&&p.enabled&&
          p.rect.width==p.clip.width&&p.rect.height==p.clip.height);
    if(ui_web_view_get_presentation(h->view,"empty-open",&p)||!p.visible){CHECK(0&&"welcome");return;}
    LARGE_INTEGER hz,start,now,prev;
    QueryPerformanceFrequency(&hz);
    int x=p.rect.x+12,y=p.rect.y+p.rect.height/2;
    int px=MulDiv(x,h->dpi,96),py=MulDiv(y,h->dpi,96);
    HDC dc=GetDC(h->web_hwnd);CHECK(dc);if(!dc)return;
    COLORREF idle=h->dark?RGB(137,174,221):RGB(70,108,154),hot=h->dark?RGB(161,193,231):RGB(56,90,132);
    COLORREF last=GetPixel(dc,px,py);
    CHECK(last==idle);
    ui_input_event_t e={0};e.size=sizeof(e);e.kind=UI_INPUT_POINTER_MOVE;
    for(int pass=0;pass<6;++pass){
        e.x=pass%2?2:x;e.y=pass%2?70:y;
        COLORREF target=pass%2?idle:hot;
        QueryPerformanceCounter(&start);prev=start;
        CHECK(!ui_web_view_dispatch_input(h->view,&e));
        ULONGLONG until=GetTickCount64()+500;
        do{
            /* Only this subtest drives the pointer through dispatch_input().
               Showing the fixture may also queue the physical cursor position. */
            MSG message;
            while(PeekMessageW(&message,NULL,0,0,PM_REMOVE)){
                if(message.hwnd==h->web_hwnd&&(message.message==WM_MOUSEMOVE||message.message==WM_MOUSELEAVE)){
                    printf("SYSTEM_POINTER pass=%d message=%u coordinates=%ld,%ld\n",pass,message.message,
                        (LONG)(short)LOWORD(message.lParam),(LONG)(short)HIWORD(message.lParam));
                    continue;
                }
                if(message.message!=WM_QUIT){TranslateMessage(&message);DispatchMessageW(&message);}
            }
            COLORREF color=GetPixel(dc,px,py);
            if(color!=last){
                QueryPerformanceCounter(&now);
                printf("HOVER pass=%d interval=%.3f elapsed=%.3f color=%06lx\n",pass,
                       1000.*(now.QuadPart-prev.QuadPart)/hz.QuadPart,1000.*(now.QuadPart-start.QuadPart)/hz.QuadPart,color);
                prev=now;last=color;
            }
            if(last==target)break;
            MsgWaitForMultipleObjectsEx(0,NULL,8,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        }while(GetTickCount64()<until);
        CHECK(last==target);
    }
    e.kind=UI_INPUT_POINTER_DOWN;e.x=x;e.y=y;e.pointer_button=1;
    CHECK(!ui_web_view_dispatch_input(h->view,&e));UpdateWindow(h->web_hwnd);
    COLORREF down=GetPixel(dc,px,py);
    printf("PRESS first=%06lx motion=%d\n",down,ui_window_motion_enabled());
    CHECK(down==(h->dark?RGB(117,154,200):RGB(45,76,114)));
    e.kind=UI_INPUT_POINTER_UP;e.x=2;e.y=70;
    CHECK(!ui_web_view_dispatch_input(h->view,&e));
    ReleaseDC(h->web_hwnd,dc);
}

/* Optional evidence run. Copy only the fixture client. Disk writes happen
 * after the slide and are excluded from the regular timing run. */
static int wait_drawer(host_window_t *h,int pause_midway)
{
    ULONGLONG until=GetTickCount64()+1500,previous=ui_motion_ms();
    unsigned frames=0;int last=h->drawer.width;
    enum { MAX_SHOTS=32 };
    HBITMAP shots[MAX_SHOTS]={0};uint32_t *pixels[MAX_SHOTS]={0};
    RECT client[MAX_SHOTS]={{0}};ULONGLONG stamp[MAX_SHOTS]={0};
    int capture=!pause_midway&&GetEnvironmentVariableW(L"UI_SIDEBAR_CAPTURE",NULL,0)>1;
    unsigned count=0;
    if(capture){
        shots[0]=presented_frame(h->hwnd,&client[0],&pixels[0]);
        stamp[count++]=ui_motion_ms();
    }
    while(h->drawer.running&&GetTickCount64()<until){
        CHECK(!assistant_visible(h));
        dispatch_pending();
        if(last!=h->drawer.width){
            ULONGLONG now=ui_motion_ms();
            printf("DRAWER frame=%u interval=%llu position=%d workspace=%d\n",++frames,now-previous,
                h->drawer.width,h->workspace_rect.x);
            previous=now;
            if(capture&&count<MAX_SHOTS){
                shots[count]=presented_frame(h->hwnd,&client[count],&pixels[count]);
                stamp[count++]=ui_motion_ms();
            }
            CHECK(h->assistant_expanded>0?h->drawer.width>last:h->drawer.width<last);
            if(h->drawer.running)CHECK(h->workspace_rect.x==0);
            last=h->drawer.width;
            if(pause_midway&&h->drawer.running)return last;
        }
        if(h->drawer.running)MsgWaitForMultipleObjectsEx(0,NULL,12,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    CHECK(!h->drawer.running);
    if(capture&&count<MAX_SHOTS){
        dispatch_pending();
        shots[count]=presented_frame(h->hwnd,&client[count],&pixels[count]);
        stamp[count++]=ui_motion_ms();
    }
    for(unsigned k=0;k<count;++k){
        wchar_t name[72];swprintf_s(name,72,L"%ls-%02u-%04llu",h->assistant_expanded>0?L"open":
            h->drawer.from==drawer_extent(h)?L"close":L"reverse",k,stamp[k]-stamp[0]);
        CHECK(shots[k]);if(shots[k]){save_drag_frame(name,client[k],pixels[k]);DeleteObject(shots[k]);}
    }
    return 0;
}

static int density_visible(ui_component_t *table,int height)
{
    ULONGLONG until=GetTickCount64()+2000;
    ui_element_presentation_t p={0};p.size=sizeof(p);
    do {
        dispatch_pending();
        if(ui_component_get_presentation(table,"cell-9007199254741000-name",&p)==UI_STATUS_OK&&
           p.visible&&p.rect.height==height)return 1;
        MsgWaitForMultipleObjectsEx(0,NULL,10,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }while(GetTickCount64()<until);
    fprintf(stderr,"density expected=%d visible=%d height=%d\n",height,p.visible,p.rect.height);return 0;
}

static void drawer_shortcut(host_window_t *h,HWND source)
{
    /* Keyboard state belongs to this isolated test thread. No global input. */
    BYTE saved[256],keys[256]={0};MSG m={0};
    if(!GetKeyboardState(saved)){CHECK(0);return;}
    keys[VK_SHIFT]=keys[VK_CONTROL]=0x80;
    m.hwnd=source;m.message=WM_KEYDOWN;m.wParam='J';
    CHECK(SetKeyboardState(keys));
    CHECK(host_menu_key(h,&m));int expanded=h->assistant_expanded;
    m.lParam=1L<<30;CHECK(host_menu_key(h,&m)&&h->assistant_expanded==expanded);
    m.message=WM_KEYUP;CHECK(host_menu_key(h,&m));
    CHECK(SetKeyboardState(saved));
}

/* The trailing column is narrower on screen than its saved width. DOM text
 * alone cannot tell whether a right-aligned value is visible to the user. */
static void visible_number(host_window_t *h,ui_host_t *host,ui_component_t *table)
{
    ui_element_presentation_t p={0};ui_rect_t content={0},frame={0};p.size=sizeof(p);
    RECT bounds,visible;uint32_t *live=NULL;unsigned ink=0;
    CHECK(ui_shell_get_slot_state(ui_host_get_shell(host),NULL,&frame,&content,NULL,NULL)==UI_STATUS_OK);
    CHECK(!ui_component_get_presentation(table,"cell-9007199254741000-value",&p)&&p.visible&&
          p.text_utf8&&!strcmp(p.text_utf8,"42")&&p.clip.width>40&&p.clip.width<p.rect.width);
    ui_rect_t cell={content.x+p.clip.x,content.y+p.clip.y,p.clip.width,p.clip.height};
    RECT region=on_screen((HWND)host->native_parent,cell,(int)h->dpi);
    MapWindowPoints(NULL,h->hwnd,(POINT *)&region,2);
    (void)DwmFlush();HBITMAP bitmap=presented_frame(h->hwnd,&bounds,&live);
    CHECK(bitmap&&IntersectRect(&visible,&region,&bounds));
    if(bitmap){
        if(IntersectRect(&visible,&region,&bounds)){
            int right=visible.right-MulDiv(4,(int)h->dpi,96);
            int left=right-MulDiv(26,(int)h->dpi,96);
            if(left<visible.left)left=visible.left;
            for(LONG y=visible.top+3;y<visible.bottom-3;y++)for(int x=left;x<right;x++){
                uint32_t rgb=live[(size_t)y*bounds.right+x];
                ink+=((rgb>>8)&255)<145;
            }
        }
        DeleteObject(bitmap);
    }
    printf("Visible numeric text column=%d clip=%d at=%ld,%ld ink=%u\n",p.rect.width,p.clip.width,region.left,region.top,ink);
    CHECK(ink>8);
}

static void drawer_cycle(host_window_t *h,ui_host_t *host)
{
    ui_rect_t frame={0},input={0},wide={0};HRGN area=CreateRectRgn(0,0,0,0);
    CHECK(h->ai_general&&h->ai_unified&&area);
    MoveWindow(h->hwnd,12,18,1250,810,TRUE);dispatch_pending();
    ui_component_t *table=ui_component_find(host,"table");ui_component_state_t state={0};
    ui_density_t density;state.size=sizeof(state);
    CHECK(ui_workspace_set_default_density(h->workspace,UI_DENSITY_FOLLOW_HOST)==UI_STATUS_INVALID_ARGUMENT);
    CHECK(ui_host_get_density(host,&density)==UI_STATUS_OK&&density==UI_DENSITY_COMFORTABLE);
    CHECK(table&&density_visible(table,36));
    CHECK(ui_component_select(table,9007199254741000ULL)==UI_STATUS_OK);
    host_action_t toggle={0};toggle.action="density";process_action(h,&toggle);
    CHECK(h->compact_controls&&density_visible(table,32));
    process_action(h,&toggle);CHECK(!h->compact_controls&&density_visible(table,36));
    CHECK(ui_component_get_state(table,&state)==UI_STATUS_OK&&state.total_count==100000&&
          state.selected_id==9007199254741000ULL&&state.first==0);
    HWND parent=(HWND)host->native_parent;SetActiveWindow(h->hwnd);SetFocus(parent);
    CHECK(GetFocus()==parent);
    wide=h->workspace_rect;
    drawer_shortcut(h,parent);
    if(h->drawer.running){
        int mid=wait_drawer(h,1);CHECK(mid>0&&mid<380);
        toggle_assistant(h);CHECK(h->drawer.from==mid);
        wait_drawer(h,0);CHECK(!assistant_visible(h)&&!memcmp(&wide,&h->workspace_rect,sizeof(wide)));
        toggle_assistant(h);
    }
    wait_drawer(h,0);CHECK(assistant_visible(h));
    CHECK(GetFocus()==h->web_hwnd);
    ui_element_presentation_t focus={0};focus.size=sizeof(focus);
    CHECK(!ui_web_view_get_presentation(h->view,"ai-input",&focus)&&focus.visible&&focus.focused);
    CHECK(!ui_web_view_get_element_rect(h->view,"assistant",&frame)&&frame.x==0&&frame.width==380);
    CHECK(h->workspace_rect.x==380&&h->workspace_rect.width+380==wide.width);
    visible_number(h,host,table);
    MoveWindow(h->hwnd,12,18,480,810,TRUE);dispatch_pending();
    CHECK(!ui_web_view_get_element_rect(h->view,"assistant",&frame)&&frame.x==0&&frame.width==h->workspace_rect.width);
    CHECK(h->workspace_rect.x==0&&!ui_web_view_get_element_rect(h->view,"ai-input",&input)&&input.width>0);
    CHECK(GetWindowRgn(h->web_hwnd,area)!=ERROR&&PtInRegion(area,10,200)&&PtInRegion(area,300,200));
    drawer_shortcut(h,h->web_hwnd);wait_drawer(h,0);
    CHECK(GetFocus()==parent);
    CHECK(!assistant_visible(h)&&h->workspace_rect.x==0&&h->workspace_rect.width==frame.width);
    MoveWindow(h->hwnd,12,18,1250,810,TRUE);dispatch_pending();
    CHECK(!memcmp(&wide,&h->workspace_rect,sizeof(wide)));
    DeleteObject(area);
}

static void sample_docking(const wchar_t *package,const wchar_t *mode)
{
    host_window_t h={0};ui_app_instance_info_t info={0};ui_rect_t right={0},left={0},main_area={0},frame,anchor={0},preview;
    ui_panel_layout_t a={0},b={0};ui_layout_region_t region;ui_shell_t *shell;
    if(mode&&!wcscmp(mode,L"--drawer"))h.ai_unified=1;
    HWND root=create_host(&h,GetModuleHandleW(NULL));CHECK(root);if(!root)return;
    ShowWindow(root,SW_SHOWNOACTIVATE);MoveWindow(root,12,18,2560,810,TRUE);
    if(mode&&!wcscmp(mode,L"--drawer"))welcome_feedback(&h);
    open_path(&h,package);layout(&h);dispatch_pending();
    if(!get_instance(&h,ui_workspace_active(h.workspace),&info)){CHECK(0&&"Stateful Components must be mounted");goto close_sample;}
    shell=ui_host_get_shell(info.host);
    if(mode){
        if(!wcscmp(mode,L"--drawer"))drawer_cycle(&h,info.host);
        else if(!wcscmp(mode,L"--handles"))sidebar_handles(&h,info.host);
        else if(!wcscmp(mode,L"--right-live"))right_sidebar_drag(&h,info.host);
        else sidebar_repaint(&h,info.host);
        goto close_sample;
    }
    /* A narrow auto-folded rail still exposes the whole detach button.
       Both controls must return when space becomes available again. */
    ui_element_presentation_t detach={0},fold={0};detach.size=fold.size=sizeof(detach);
    MoveWindow(root,12,18,MulDiv(480,(int)h.dpi,96),MulDiv(550,(int)h.dpi,96),TRUE);layout(&h);dispatch_pending();
    CHECK(ui_host_get_rect(info.host,UI_LAYOUT_REGION_RIGHT_SIDEBAR,&right)==UI_STATUS_OK&&right.width>=20&&right.width<72);
    printf("Narrow rail: %d DIP at %u dpi\n",right.width,h.dpi);
    CHECK(ui_web_view_get_presentation(h.view,"panel-form",&detach)==UI_STATUS_OK&&detach.visible&&detach.clip.width>=20&&detach.clip.width==detach.rect.width);
    CHECK(ui_web_view_get_presentation(h.view,"fold-form",&fold)==UI_STATUS_OK&&!fold.visible);
    MoveWindow(root,12,18,2560,810,TRUE);layout(&h);dispatch_pending();
    CHECK(ui_web_view_get_presentation(h.view,"fold-form",&fold)==UI_STATUS_OK&&fold.visible&&fold.clip.width==20);
    CHECK(ui_host_get_rect(info.host,UI_LAYOUT_REGION_RIGHT_SIDEBAR,&right)==UI_STATUS_OK&&right.width==300);
    int x=right.x+right.width/2;
    frame=check_drop(info.host,"form","right-properties",x,right.y+right.height/2,UI_LAYOUT_REGION_RIGHT_SIDEBAR);
    CHECK(!memcmp(&right,&frame,sizeof(frame)));
    CHECK(ui_host_set_theme(info.host,UI_THEME_DARK)==UI_STATUS_OK);
    frame=check_drop(info.host,"form","right-properties-dark",x,right.y+right.height/2,UI_LAYOUT_REGION_RIGHT_SIDEBAR);
    CHECK(!memcmp(&right,&frame,sizeof(frame)));
    CHECK(ui_shell_begin_panel_drag(shell,"form")==UI_STATUS_OK);
    CHECK(ui_shell_update_panel_drag(shell,right.x-8,right.y+right.height/2,&preview,&region)==UI_STATUS_OK&&region==UI_LAYOUT_REGION_NONE);
    CHECK(ui_shell_end_panel_drag(shell,0)==UI_STATUS_OK);
    frame=check_drop(info.host,"viewport","below-properties",x,right.y+3*right.height/4,UI_LAYOUT_REGION_RIGHT_SIDEBAR);
    CHECK(frame.y>right.y&&frame.y+frame.height==right.y+right.height);
    frame=check_drop(info.host,"viewport","above-properties",x,right.y+36,UI_LAYOUT_REGION_RIGHT_SIDEBAR);
    CHECK(frame.y==right.y&&frame.height<right.height);
    CHECK(ui_shell_get_slot_state(shell,"form",&anchor,NULL,NULL,NULL)==UI_STATUS_OK);
    frame=check_drop(info.host,"viewport","merge-tabs",x,anchor.y+10,UI_LAYOUT_REGION_RIGHT_SIDEBAR);
    a.size=b.size=sizeof(a);
    CHECK(ui_shell_get_panel_layout(shell,"form",&a)==UI_STATUS_OK&&ui_shell_get_panel_layout(shell,"viewport",&b)==UI_STATUS_OK);
    CHECK(a.tab_group_id&&a.tab_group_id==b.tab_group_id&&b.tab_active&&!memcmp(&frame,&right,sizeof(frame)));
    CHECK(ui_shell_set_bottom_height(shell,173)==UI_STATUS_OK);
    CHECK(ui_host_get_rect(info.host,UI_LAYOUT_REGION_MAIN,&main_area)==UI_STATUS_OK);
    frame=check_drop(info.host,"viewport","first-bottom",main_area.x+main_area.width/2,main_area.y+main_area.height-8,UI_LAYOUT_REGION_BOTTOM);
    CHECK(frame.height==173&&frame.width==main_area.width);
    CHECK(ui_shell_resize_splitter(shell,UI_LAYOUT_REGION_LEFT_SIDEBAR,NULL,275)==UI_STATUS_OK);
    CHECK(ui_host_get_rect(info.host,UI_LAYOUT_REGION_LEFT_SIDEBAR,&left)==UI_STATUS_OK&&left.width==275);
    frame=check_drop(info.host,"tree","resized-left",left.x+50,left.y+left.height/2,UI_LAYOUT_REGION_LEFT_SIDEBAR);
    CHECK(!memcmp(&frame,&left,sizeof(frame)));
close_sample:
    SendMessageW(root,WM_CLOSE,0,0);
    ULONGLONG until=GetTickCount64()+5000;
    while(IsWindow(root)&&GetTickCount64()<until){
        dispatch_pending();if(IsWindow(root))MsgWaitForMultipleObjectsEx(0,NULL,20,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    CHECK(!IsWindow(root));
}

static void main_frame(void)
{
    host_window_t host={0};ui_rect_t max_button={0};POINT point;RECT r,restored;
    json_buffer_t json={0};HWND root,popup;BYTE alpha=255;
    LRESULT expected[3][3]={{HTTOPLEFT,HTTOP,HTTOPRIGHT},{HTLEFT,0,HTRIGHT},{HTBOTTOMLEFT,HTBOTTOM,HTBOTTOMRIGHT}};
    root=create_host(&host,GetModuleHandleW(NULL));CHECK(root);if(!root)return;
    ShowWindow(root,SW_SHOWNOACTIVATE);MoveWindow(root,60,60,900,600,TRUE);layout(&host);dispatch_pending();
    CHECK((GetWindowLongPtrW(root,GWL_STYLE)&WS_THICKFRAME)&&!(GetWindowLongPtrW(root,GWL_EXSTYLE)&WS_EX_LAYERED));
    GetWindowRect(root,&r);
    for(int y=0;y<3;++y)for(int x=0;x<3;++x)if(expected[y][x]){
        LONG px=x==0?r.left+2:x==1?(r.left+r.right)/2:r.right-2;
        LONG py=y==0?r.top+2:y==1?(r.top+r.bottom)/2:r.bottom-2;
        CHECK(SendMessageW(root,WM_NCHITTEST,0,MAKELPARAM(px,py))==expected[y][x]);
    }
    point=(POINT){MulDiv(350,(int)host.dpi,96),MulDiv(20,(int)host.dpi,96)};ClientToScreen(host.web_hwnd,&point);
    CHECK(SendMessageW(root,WM_NCHITTEST,0,MAKELPARAM(point.x,point.y))==HTCAPTION);
    CHECK(SendMessageW(host.web_hwnd,WM_NCHITTEST,0,MAKELPARAM(point.x,point.y))==HTTRANSPARENT);
    CHECK(ui_web_view_get_element_rect(host.view,"window-max",&max_button)==UI_STATUS_OK);
    point=(POINT){MulDiv(max_button.x+max_button.width/2,(int)host.dpi,96),MulDiv(max_button.y+max_button.height/2,(int)host.dpi,96)};
    ClientToScreen(host.web_hwnd,&point);
    CHECK(SendMessageW(root,WM_NCHITTEST,0,MAKELPARAM(point.x,point.y))==HTMAXBUTTON);
    SendMessageW(root,WM_SYSCOMMAND,SC_MAXIMIZE,0);CHECK(IsZoomed(root));
    SendMessageW(root,WM_SYSCOMMAND,SC_RESTORE,0);GetWindowRect(root,&restored);CHECK(!IsZoomed(root)&&EqualRect(&r,&restored));
    SendMessageW(root,WM_SYSCOMMAND,SC_MINIMIZE,0);CHECK(IsIconic(root));
    SendMessageW(root,WM_SYSCOMMAND,SC_RESTORE,0);CHECK(!IsIconic(root));
    dispatch_pending(); /* Finish restore/activation before starting the menu gesture. */
    CHECK(create_popup(&host,1,360,210));popup=host.popup_hwnd;
    if(popup){
        CHECK(!IsWindowVisible(popup));anchor_popup(&host,"menu");
        popup_start(&host,&json,"Window options","",0);popup_finish(&host,&json);CHECK(IsWindowVisible(popup));
        if(ui_window_motion_enabled()){
            CHECK(GetLayeredWindowAttributes(popup,NULL,&alpha,NULL)&&alpha>=176);
            printf("Menu first observable alpha=%u.\n",(unsigned)alpha);
            CHECK(await_alpha(popup,255)&&!host.popup_fade.running);
            ui_window_fade_to(popup,&host.popup_fade,182,FALSE);
            CHECK(!host.popup_fade.running&&GetLayeredWindowAttributes(popup,NULL,&alpha,NULL)&&alpha==182);
        }
        SendMessageW(root,WM_ENTERSIZEMOVE,0,0);CHECK(!IsWindow(popup));SendMessageW(root,WM_EXITSIZEMOVE,0,0);
    }
    menu_popup(&host);CHECK(IsWindowVisible(host.popup_hwnd));
    if(host.popup_view){
        ui_element_presentation_t last={0};last.size=sizeof(last);
        CHECK(ui_web_view_get_presentation(host.popup_view,"popup-item-7",&last)==UI_STATUS_OK);
        CHECK(last.visible&&last.clip.height==28&&last.clip.width==last.rect.width);
    }
    close_popup(&host);
    CHECK(create_popup(&host,3,320,190));
    if(host.popup_hwnd){
        popup_start(&host,&json,"Confirm","Read the action",1);popup_finish(&host,&json);
        CHECK(IsWindowVisible(host.popup_hwnd)&&!(GetWindowLongPtrW(host.popup_hwnd,GWL_EXSTYLE)&WS_EX_LAYERED));
        close_popup(&host);
    }
    SendMessageW(root,WM_CLOSE,0,0);
    ULONGLONG end=GetTickCount64()+3000;
    while(IsWindow(root)&&GetTickCount64()<end){
        dispatch_pending();if(IsWindow(root))MsgWaitForMultipleObjectsEx(0,NULL,20,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    CHECK(!IsWindow(root));
    printf("Native frame, Snap hit, maximize/minimize/restore, deferred popup and close checked; system animation=%d.\n",ui_window_motion_enabled());
}

int wmain(int argc,wchar_t **argv)
{
    GUID id;wchar_t temp[MAX_PATH],name[40],dir[MAX_PATH],db[MAX_PATH];
    if(!GetTempPathW(MAX_PATH,temp)||FAILED(CoCreateGuid(&id))||!StringFromGUID2(&id,name,40)||
       swprintf_s(dir,MAX_PATH,L"%lsWindowMotion-%ls",temp,name)<0||!CreateDirectoryW(dir,NULL)||
       swprintf_s(db,MAX_PATH,L"%ls\\motion.sqlite",dir)<0)return 2;
    if(!SetEnvironmentVariableW(L"UI_AI_DB_PATH",db))return 2;
    SetEnvironmentVariableW(L"UI_AI_PROFILE_PATH",NULL);SetEnvironmentVariableW(L"UI_AI_PROFILE_ID",NULL);
    int drawer=argc==4&&!wcscmp(argv[3],L"--drawer");
    if(!SetEnvironmentVariableW(L"UI_AI_GENERAL_ASSISTANT",argc==4&&(drawer||!wcscmp(argv[3],L"--right-live"))?L"1":NULL)&&GetLastError()!=ERROR_ENVVAR_NOT_FOUND)return 2;
    SetEnvironmentVariableW(L"UI_AI_BR2_POLICY",NULL);
    SetEnvironmentVariableW(L"UI_AI_RPC_POLICY",NULL);SetEnvironmentVariableW(L"UI_AI_BATCH_POLICY",NULL);
    if(FAILED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED))||ui_framework_initialize()!=UI_STATUS_OK)return 2;
    if(argc==3||drawer||(argc==4&&(!wcscmp(argv[3],L"--handles")||!wcscmp(argv[3],L"--repaint")||!wcscmp(argv[3],L"--right-live")))){
        wchar_t lock_path[MAX_PATH];swprintf_s(lock_path,MAX_PATH,L"%ls\\profile-A.lock",dir);
        if(!SetEnvironmentVariableW(L"UI_STATE_EXAMPLE_HOME",dir)||!SetEnvironmentVariableW(L"UI_STATE_EXAMPLE_PROFILE",L"A")||
           !SetEnvironmentVariableW(L"UI_API7_BACKEND",L"light")||!SetEnvironmentVariableW(L"UI_API7_OSMESA_DLL",argv[2]))return 2;
        sample_docking(argv[1],argc==4?argv[3]:NULL);if(GetFileAttributesW(lock_path)!=INVALID_FILE_ATTRIBUTES)CHECK(DeleteFileW(lock_path));
    }else if(argc==1){panel_drag();main_frame();}else return 2;
    CoUninitialize();CHECK(DeleteFileW(db));CHECK(RemoveDirectoryW(dir));
    printf("Window motion: %d failures\n",failures);return failures?1:0;
}
