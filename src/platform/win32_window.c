#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <stdlib.h>
#include "ui_framework/native.h"

typedef struct fullscreen_state {
    WINDOWPLACEMENT placement;
    LONG_PTR frame;
    int hide_frame, changing;
} fullscreen_state;

static int valid_window(HWND w)
{
    return w && GetWindowThreadProcessId(w,NULL)==GetCurrentThreadId() &&
           !(GetWindowLongPtrW(w,GWL_STYLE)&WS_CHILD);
}

static LRESULT CALLBACK fullscreen_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp,
                                        UINT_PTR id,DWORD_PTR data)
{
    fullscreen_state *s=(fullscreen_state *)data;
    if(msg==WM_NCDESTROY){
        RemoveWindowSubclass(w,fullscreen_proc,id);
        free(s);
    }else if(s->hide_frame && (msg==WM_NCCALCSIZE || msg==WM_NCPAINT)){
        /* Keep the application-owned HMENU attached, including across tab switches. */
        return 0;
    }
    return DefSubclassProc(w,msg,wp,lp);
}

static fullscreen_state *get_state(HWND w)
{
    DWORD_PTR data=0;
    return GetWindowSubclass(w,fullscreen_proc,1,&data)?(fullscreen_state *)data:NULL;
}

ui_status_t ui_native_window_get_state(void *window,int *fullscreen,int *topmost)
{
    HWND w=(HWND)window;
    if(!valid_window(w)||!fullscreen||!topmost)return UI_STATUS_INVALID_ARGUMENT;
    *fullscreen=get_state(w)!=NULL;
    *topmost=(GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;
    return UI_STATUS_OK;
}

ui_status_t ui_native_window_set_topmost(void *window,int enabled)
{
    HWND w=(HWND)window;
    if(!valid_window(w))return UI_STATUS_INVALID_ARGUMENT;
    if(((GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0)==!!enabled)return UI_STATUS_OK;
    return SetWindowPos(w,enabled?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,
        SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE)?UI_STATUS_OK:UI_STATUS_PLATFORM_ERROR;
}

static int set_frame(HWND w,LONG_PTR frame)
{
    LONG_PTR style=GetWindowLongPtrW(w,GWL_STYLE);
    SetLastError(0);
    return SetWindowLongPtrW(w,GWL_STYLE,(style&~(LONG_PTR)WS_OVERLAPPEDWINDOW)|frame)!=0 ||
           GetLastError()==0;
}

ui_status_t ui_native_window_set_fullscreen(void *window,int enabled)
{
    HWND w=(HWND)window;
    const UINT flags=SWP_FRAMECHANGED|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_NOACTIVATE;
    if(!valid_window(w))return UI_STATUS_INVALID_ARGUMENT;
    fullscreen_state *s=get_state(w);
    if(s && s->changing)return UI_STATUS_PENDING;
    if(!!enabled==(s!=NULL))return UI_STATUS_OK;
    if(enabled){
        MONITORINFO monitor={sizeof(monitor)};
        if(IsIconic(w)||!IsWindowVisible(w))return UI_STATUS_INVALID_ARGUMENT;
        if(!GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&monitor))
            return UI_STATUS_PLATFORM_ERROR;
        s=calloc(1,sizeof(*s));
        if(!s)return UI_STATUS_OUT_OF_MEMORY;
        s->placement.length=sizeof(s->placement);
        s->frame=GetWindowLongPtrW(w,GWL_STYLE)&WS_OVERLAPPEDWINDOW;
        s->changing=s->hide_frame=1;
        if(!GetWindowPlacement(w,&s->placement)||!SetWindowSubclass(w,fullscreen_proc,1,(DWORD_PTR)s)){
            free(s);return UI_STATUS_PLATFORM_ERROR;
        }
        if(IsZoomed(w))ShowWindow(w,SW_RESTORE);
        RECT r=monitor.rcMonitor;
        if(get_state(w)!=s)return UI_STATUS_PLATFORM_ERROR;
        if(set_frame(w,0) && SetWindowPos(w,NULL,r.left,r.top,r.right-r.left,r.bottom-r.top,flags)){
            if(get_state(w)!=s)return UI_STATUS_PLATFORM_ERROR;
            s->changing=0;return UI_STATUS_OK;
        }
        if(get_state(w)!=s)return UI_STATUS_PLATFORM_ERROR;
    }
    /* Restore from a local copy since window callbacks may destroy the HWND. */
    WINDOWPLACEMENT placement=s->placement;
    s->changing=1;s->hide_frame=0;
    int ok=set_frame(w,s->frame) && get_state(w)==s && SetWindowPlacement(w,&placement) &&
        get_state(w)==s && SetWindowPos(w,NULL,0,0,0,0,flags|SWP_NOMOVE|SWP_NOSIZE);
    if(get_state(w)!=s)return UI_STATUS_PLATFORM_ERROR;
    if(!ok){s->changing=0;return UI_STATUS_PLATFORM_ERROR;}
    RemoveWindowSubclass(w,fullscreen_proc,1);free(s);
    return enabled?UI_STATUS_PLATFORM_ERROR:UI_STATUS_OK;
}

#include "win32_menu_layout.inc"
