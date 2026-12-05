#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <oleacc.h>
#include <stdio.h>
#include <wchar.h>
#include "ui_framework/native.h"

static int failures,opened,closed,expired;
static HMENU file_menu;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);++failures;}}while(0)

static int keys(const WORD *codes,const DWORD *flags,int n)
{
    INPUT events[4]={0};
    for(int i=0;i<n;++i){
        events[i].type=INPUT_KEYBOARD;
        events[i].ki.wVk=codes[i];events[i].ki.dwFlags=flags[i];
    }
    return SendInput((UINT)n,events,sizeof(INPUT))==(UINT)n;
}

static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM wp,LPARAM lp)
{
    if(m==WM_INITMENUPOPUP && (HMENU)wp==file_menu){
        opened++;
        PostMessageW(w,WM_APP,0,0);
    }else if(m==WM_APP && GetForegroundWindow()==w){
        const WORD esc[]={VK_ESCAPE,VK_ESCAPE,VK_ESCAPE,VK_ESCAPE};
        const DWORD flags[]={0,KEYEVENTF_KEYUP,0,KEYEVENTF_KEYUP};
        CHECK(keys(esc,flags,4));return 0;
    }else if(m==WM_EXITMENULOOP){closed++;}
    else if(m==WM_TIMER){expired=1;EndMenu();return 0;}
    return DefWindowProcW(w,m,wp,lp);
}

static void open_close(HWND w,int mouse)
{
    opened=closed=expired=0;
    CHECK(GetForegroundWindow()==w);if(GetForegroundWindow()!=w)return;
    SetTimer(w,1,2000,NULL);
    if(mouse){
        RECT r;CHECK(GetMenuItemRect(w,GetMenu(w),0,&r));
        POINT p={(r.left+r.right)/2,(r.top+r.bottom)/2};
        CHECK(MenuItemFromPoint(w,GetMenu(w),p)==0);
        CHECK(SetCursorPos(p.x,p.y));
        CHECK(WindowFromPoint(p)==w);
        if(WindowFromPoint(p)!=w){KillTimer(w,1);return;}
        INPUT clicks[2]={0};
        clicks[0].type=clicks[1].type=INPUT_MOUSE;
        clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        CHECK(SendInput(2,clicks,sizeof(INPUT))==2);
    }else{
        const WORD alt_f[]={VK_MENU,'F','F',VK_MENU};
        const DWORD flags[]={0,0,KEYEVENTF_KEYUP,KEYEVENTF_KEYUP};
        CHECK(keys(alt_f,flags,4));
    }
    MSG msg;
    while(!closed && !expired && GetMessageW(&msg,NULL,0,0)>0){
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    KillTimer(w,1);
    printf("mouse=%d opened=%d closed=%d timeout=%d\n",mouse,opened,closed,expired);
    CHECK(opened==1 && closed && !expired);
}

static void check_names(HWND w,HMENU bar)
{
    wchar_t text[80]={0};
    CHECK(GetMenu(w)==bar && GetSubMenu(bar,0)==file_menu);
    CHECK(GetMenuStringW(bar,0,text,80,MF_BYPOSITION)>0 && !wcscmp(text,L"文件(&F)"));
    CHECK(GetMenuStringW(file_menu,23,text,80,MF_BYCOMMAND)>0 && !wcscmp(text,L"打开"));
    IAccessible *acc=NULL;
    CHECK(SUCCEEDED(AccessibleObjectFromWindow(w,OBJID_MENU,&IID_IAccessible,(void **)&acc)));
    if(acc){
        VARIANT child={0};child.vt=VT_I4;child.lVal=1;BSTR name=NULL;
        HRESULT hr=IAccessible_get_accName(acc,child,&name);
        CHECK(SUCCEEDED(hr) && name && wcsstr(name,L"文件")!=NULL);
        SysFreeString(name);IAccessible_Release(acc);
    }
}

static int title_ink(HWND w,RECT item)
{
    RECT window;
    GetWindowRect(w,&window);
    HDC dc=GetWindowDC(w);
    int first=item.right,top=item.bottom,bottom=item.top,count=0;
    for(int y=item.top+1;y<item.bottom-1;++y)for(int x=item.left+1;x<item.right-1;++x){
        COLORREF c=GetPixel(dc,x-window.left,y-window.top);
        if(GetRValue(c)<120 && GetGValue(c)<120 && GetBValue(c)<120){
            first=min(first,x);top=min(top,y);bottom=max(bottom,y);++count;
        }
    }
    ReleaseDC(w,dc);
    printf("first ink x=%d, text height=%d, ink pixels=%d\n",first-window.left,bottom-top+1,count);
    CHECK(count>10 && count<(item.right-item.left)*(item.bottom-item.top)/2);
    return bottom-top+1;
}

/* Sample blank pixels inside a title and beyond the last title on the same row. */
static COLORREF bar_pixel(HWND w,int tail)
{
    RECT r={0},frame={0};
    CHECK(GetMenuItemRect(w,GetMenu(w),0,&r) && GetWindowRect(w,&frame));
    HDC dc=GetWindowDC(w);
    COLORREF c=GetPixel(dc,tail?frame.right-frame.left-32:r.left-frame.left+1,
                        (r.top+r.bottom)/2-frame.top);
    ReleaseDC(w,dc);CHECK(c!=CLR_INVALID);return c;
}

static COLORREF check_seam(HWND w,COLORREF expected)
{
    RECT frame,first,client;POINT origin={0};
    CHECK(GetWindowRect(w,&frame) && GetClientRect(w,&client) && ClientToScreen(w,&origin));
    CHECK(GetMenuItemRect(w,GetMenu(w),0,&first));
    HDC dc=GetWindowDC(w);
    int y=origin.y-frame.top;
    COLORREF seam=GetPixel(dc,origin.x-frame.left,y-1);
    printf("menu bottom=%ld client top=%d seam=%06lx expected=%06lx\n",
           first.bottom-frame.top,y,seam,expected);
    for(int i=0;i<3;++i){
        int x=origin.x-frame.left+(i==0?0:i==1?client.right/2:client.right-1);
        CHECK(GetPixel(dc,x,y-1)==(expected==CLR_INVALID?seam:expected));
        CHECK(GetPixel(dc,x,y)==RGB(0,0,0));
    }
    ReleaseDC(w,dc);return seam;
}

static void leave_menu(HWND w)
{
    POINT p={30,60};ClientToScreen(w,&p);CHECK(SetCursorPos(p.x,p.y));
    MSG m;
    while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
    RedrawWindow(w,NULL,NULL,RDW_INVALIDATE|RDW_FRAME|RDW_UPDATENOW);
}

int main(void)
{
    CoInitialize(NULL);
    WNDCLASSW wc={0};wc.lpfnWndProc=proc;wc.hInstance=GetModuleHandleW(NULL);
    wc.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName=L"UiLogicalMenuTest";CHECK(RegisterClassW(&wc));
    HMENU bar=CreateMenu();file_menu=CreatePopupMenu();
    AppendMenuW(file_menu,MF_STRING,23,L"打开");AppendMenuW(bar,MF_POPUP,(UINT_PTR)file_menu,L"文件(&F)");
    AppendMenuW(bar,MF_STRING,24,L"编辑(&E)");
    HWND w=CreateWindowW(wc.lpszClassName,L"Menu DPI test",WS_OVERLAPPEDWINDOW,
        80,80,640,410,NULL,bar,wc.hInstance,NULL);
    CHECK(w!=NULL);if(!w)return 1;
    HMENU other_menu=CreateMenu();AppendMenuW(other_menu,MF_STRING,25,L"Other");
    HWND other=CreateWindowW(wc.lpszClassName,L"Control",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
        80,510,460,130,NULL,other_menu,wc.hInstance,NULL);
    CHECK(other!=NULL);UpdateWindow(other);
    COLORREF control=bar_pixel(other,1);
    ShowWindow(w,SW_SHOW);SetForegroundWindow(w);UpdateWindow(w);
    RECT native;CHECK(GetMenuItemRect(w,bar,0,&native));
    HIGHCONTRASTW hc={sizeof(hc)};
    CHECK(SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0));
    int contrast=(hc.dwFlags&HCF_HIGHCONTRASTON)!=0;
    int widths[3],heights[3],ink[3];
    for(int i=0;i<3;++i){
        int dpi=i==1?144:96;
        leave_menu(w);
        CHECK(ui_native_window_set_menu_layout(w,(uint32_t)dpi,13,6)==UI_STATUS_OK);
        RECT r;CHECK(GetMenuItemRect(w,bar,0,&r));widths[i]=r.right-r.left;heights[i]=r.bottom-r.top;
        RedrawWindow(w,NULL,NULL,RDW_INVALIDATE|RDW_FRAME|RDW_UPDATENOW);
        ink[i]=title_ink(w,r);
        COLORREF initial=bar_pixel(w,1),item=bar_pixel(w,0);
        COLORREF seam=check_seam(w,CLR_INVALID);
        CHECK(ui_native_window_set_menu_background(w,0xffffff)==UI_STATUS_OK);
        COLORREF white_tail=bar_pixel(w,1),white_item=bar_pixel(w,0);
        check_seam(w,contrast?seam:RGB(255,255,255));
        CHECK(white_tail==(contrast?initial:RGB(255,255,255)) &&
              white_item==(contrast?item:RGB(255,255,255)));
        CHECK(ui_native_window_set_menu_background(w,0x203448)==UI_STATUS_OK);
        SendMessageW(w,WM_THEMECHANGED,0,0);
        COLORREF dark_tail=bar_pixel(w,1),dark_item=bar_pixel(w,0);
        check_seam(w,contrast?seam:RGB(32,52,72));
        CHECK(dark_tail==(contrast?initial:RGB(32,52,72)) &&
              dark_item==(contrast?item:RGB(32,52,72)));
        CHECK(bar_pixel(other,1)==control);
        check_names(w,bar);
        CHECK(ui_native_window_set_fullscreen(w,1)==UI_STATUS_OK);
        CHECK(ui_native_window_set_fullscreen(w,0)==UI_STATUS_OK);
        RECT restored;CHECK(GetMenuItemRect(w,bar,0,&restored) && EqualRect(&restored,&r));
        open_close(w,0);open_close(w,1);
        leave_menu(w);
        check_seam(w,contrast?seam:RGB(32,52,72));
        CHECK(ui_native_window_set_menu_background(w,-1)==UI_STATUS_OK);
        COLORREF reset_tail=bar_pixel(w,1),reset_item=bar_pixel(w,0);
        check_seam(w,seam);
        printf("pixels COLORREF item/tail: before %06lx/%06lx white %06lx/%06lx dark %06lx/%06lx reset %06lx/%06lx\n",
               item,initial,white_item,white_tail,dark_item,dark_tail,reset_item,reset_tail);
        CHECK(reset_tail==initial && reset_item==item);
        printf("logical=%d monitor=%u item=%dx%d failures=%d\n",dpi,GetDpiForWindow(w),widths[i],heights[i],failures);
    }
    CHECK(ink[1]>ink[0] && ink[2]==ink[0]);
    CHECK(widths[1]>widths[0] && heights[1]>heights[0]);
    CHECK(widths[2]==widths[0] && heights[2]==heights[0]);
    CHECK(ui_native_window_set_menu_layout(w,0,0,0)==UI_STATUS_OK);
    RECT original={0};GetMenuItemRect(w,bar,0,&original);printf("native=(%ld,%ld,%ld,%ld) restored=(%ld,%ld,%ld,%ld)\n",native.left,native.top,native.right,native.bottom,original.left,original.top,original.right,original.bottom);CHECK(GetMenuItemRect(w,bar,0,&original) && EqualRect(&original,&native));
    check_names(w,bar);DestroyWindow(w);DestroyWindow(other);CoUninitialize();return failures!=0;
}
