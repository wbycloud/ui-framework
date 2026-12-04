#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include "ui_framework/application.h"
#include "ui_framework/native.h"

static int failures;
#define CHECK(x) do { if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);++failures;} } while(0)

static void check_window(HWND w,int fullscreen,int topmost)
{
    int fs=-1,top=-1;
    CHECK(ui_native_window_get_state(w,&fs,&top)==UI_STATUS_OK);
    CHECK(fs==fullscreen && top==topmost);
    CHECK(!!(GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOPMOST)==topmost);
}

static void exercise(int dpi,int maximized,int pinned)
{
    HMENU menu=CreateMenu();
    CHECK(AppendMenuW(menu,MF_STRING,1,L"Document"));
    HWND w=CreateWindowW(L"UiWindowStateTest",L"Window state",WS_OVERLAPPEDWINDOW,
        42,55,MulDiv(460,dpi,96),MulDiv(300,dpi,96),NULL,menu,GetModuleHandleW(NULL),NULL);
    CHECK(w!=NULL);if(!w){DestroyMenu(menu);return;}
    ShowWindow(w,maximized?SW_SHOWMAXIMIZED:SW_SHOWNORMAL);
    ui_workspace_config_t config={0};config.size=sizeof(config);config.native_parent=w;
    ui_workspace_t *ws=ui_workspace_create(&config);
    ui_rect_t rect={0,0,420,240};
    CHECK(ws && ui_workspace_set_rect(ws,&rect,(uint32_t)dpi)==UI_STATUS_OK);
    CHECK(ui_native_window_set_topmost(w,pinned)==UI_STATUS_OK);
    WINDOWPLACEMENT before={sizeof(before)},after={sizeof(after)};
    RECT outer,restored,client;
    CHECK(GetWindowPlacement(w,&before) && GetWindowRect(w,&outer));
    MONITORINFO m={sizeof(m)};
    CHECK(GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&m));
    for(int i=0;i<2;++i){
        CHECK(ui_native_window_set_fullscreen(w,1)==UI_STATUS_OK);
        check_window(w,1,pinned);
        CHECK(GetClientRect(w,&client));MapWindowPoints(w,NULL,(POINT *)&client,2);
        CHECK(EqualRect(&client,&m.rcMonitor));CHECK(GetMenu(w)==menu);
    }
    for(int i=0;i<2;++i)CHECK(ui_native_window_set_topmost(w,!pinned)==UI_STATUS_OK);
    for(int i=0;i<2;++i){
        CHECK(ui_native_window_set_fullscreen(w,0)==UI_STATUS_OK);
        check_window(w,0,!pinned);
        CHECK(GetMenu(w)==menu && GetMenuItemID(menu,0)==1);
        CHECK(GetWindowPlacement(w,&after) && before.showCmd==after.showCmd);
        CHECK(EqualRect(&before.rcNormalPosition,&after.rcNormalPosition));
        CHECK(GetWindowRect(w,&restored) && EqualRect(&outer,&restored));
        CHECK(!!IsZoomed(w)==maximized);
    }
    printf("workspace DPI=%d monitor DPI=%u maximized=%d topmost=%d failures=%d\n",
           dpi,GetDpiForWindow(w),maximized,pinned,failures);
    CHECK(ui_workspace_destroy(ws)==UI_STATUS_OK);DestroyWindow(w);
}

int main(void)
{
    CHECK(ui_framework_initialize()==UI_STATUS_OK);
    WNDCLASSW wc={0};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(NULL);
    wc.lpszClassName=L"UiWindowStateTest";CHECK(RegisterClassW(&wc));
    for(int dpi=96;dpi<=144;dpi+=48)for(int max=0;max<2;++max)
        for(int top=0;top<2;++top)exercise(dpi,max,top);
    return failures!=0;
}
