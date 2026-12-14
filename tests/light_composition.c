/* Opt-in, interactive test. Read only points inside the test's own uncovered
 * child. A compositor must finish the transition without a UI message pump. */
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>
#include <string.h>
#include "ui_framework/light_web.h"

static int failures;
int occupy_target(HWND child);
#define CHECK(x) do { if(!(x)){ printf("FAIL line %d: %s\n",__LINE__,#x); ++failures; } } while(0)

static double clock_ms(void)
{
    LARGE_INTEGER t,f;
    QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);
    return 1000.0*(double)t.QuadPart/(double)f.QuadPart;
}

static int sample(HWND window,int x,int y)
{
    POINT point={x,y};
    if(!ClientToScreen(window,&point)||WindowFromPoint(point)!=window)return -1;
    HDC dc=GetDC(NULL);
    if(!dc)return -1;
    COLORREF color=GetPixel(dc,point.x,point.y);
    ReleaseDC(NULL,dc);
    return color==CLR_INVALID?-1:GetRValue(color);
}

static int wait_pixel(HWND child,int x,int y,int value)
{
    double end=clock_ms()+1500;
    int actual;
    do{
        if(FAILED(DwmFlush()))return 0;
        actual=sample(child,x,y);
        if(actual==value)return 1;
    }while(clock_ms()<end);
    printf("expected=%d actual=%d\n",value,actual);
    return 0;
}

static void point(ui_web_view_t *view,HWND child,int inside)
{
    ui_input_event_t event={0};
    event.size=sizeof(event);event.kind=UI_INPUT_POINTER_MOVE;
    event.x=inside?32:94;event.y=32;
    CHECK(ui_web_view_dispatch_input(view,&event)==UI_STATUS_OK);
    UpdateWindow(child);
}

static int settle(HWND child,int x,int y,int target)
{
    /* Let a delayed software timer invalidate its own pixels. */
    double end=clock_ms()+500;
    while(clock_ms()<end){
        MSG msg;
        if(PeekMessageW(&msg,child,WM_TIMER,WM_TIMER,PM_REMOVE)) DispatchMessageW(&msg);
        UpdateWindow(child);
        if(FAILED(DwmFlush()))break;
        if(sample(child,x,y)==target)return 1;
    }
    return 0;
}

static void observe(HWND child,int x,int y,int accelerated,int target)
{
    int values[64],n=0,last=-1,middle=0;
    double times[64],start=clock_ms();
    /* DwmFlush is a measurement barrier only. No DispatchMessage or drawing. */
    while(n<64&&clock_ms()-start<260){
        if(FAILED(DwmFlush()))break;
        int v=sample(child,x,y);
        if(v==last)continue;
        if(v<0){CHECK(v>=0);break;}
        if(last>=0)CHECK(target==192?v>last:v<last);
        if(v>32&&v<192)middle=1;
        times[n]=clock_ms()-start;values[n++]=last=v;
        if(last==target)break;
    }
    printf("no-pump target=%d ms:red",target);
    for(int i=0;i<n;++i)printf(" %.2f:%d",times[i],values[i]);
    puts("");
    if(accelerated){CHECK(middle);CHECK(last==target);}
    else CHECK(last!=target);
    CHECK(settle(child,x,y,target));
}

/* Optional comparison with a responsive UI. Count only dispatched timer
 * messages. Desktop pixel sampling is synchronous, not a frame counter. */
static void compare(ui_web_view_t *view,HWND child,int dpi,int x)
{
    for(int i=0;i<30;++i){
        int inside=!(i%2),target=inside?192:32,timers=0,v=-1;
        double start=clock_ms();
        point(view,child,inside);
        double ui=clock_ms()-start;
        while(clock_ms()-start<600){
            MSG msg;
            double tick=clock_ms();
            while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE)){
                if(msg.message==WM_TIMER&&msg.hwnd==child)++timers;
                if(msg.message!=WM_MOUSEMOVE&&msg.message!=WM_MOUSELEAVE)DispatchMessageW(&msg);
            }
            UpdateWindow(child);
            ui+=clock_ms()-tick;
            v=sample(child,x,x);
            if(v==target||v<0)break;
        }
        CHECK(v==target);
        printf("sample dpi=%d cycle=%d uiMs=%.3f observedMs=%.3f timers=%d red=%d\n",
               dpi,i,ui,clock_ms()-start,timers,v);
        if(failures)return;
    }
}

int main(int argc,char **argv)
{
    const char *html="<style>body{margin:0;background:#ffffff}"
        "button{position:absolute;left:12px;top:12px;width:60px;height:40px;padding:0;border:0;"
        "border-radius:12px;background:#202020;transition:background-color 120ms ease-out}"
        "button:hover{background:#c0c0c0}</style>"
        "<button id='b'></button><span style='position:absolute;left:80px;top:12px;width:20px;height:20px;background:#707070'></span>";
    BOOL motion=FALSE;
    HIGHCONTRASTW hc={0};hc.cbSize=sizeof(hc);
    if(!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0)||!motion||
       !SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0)||(hc.dwFlags&HCF_HIGHCONTRASTON))return 77;
    int compare_mode=argc==3&&!strcmp(argv[2],"--compare");
    if(argc!=2&&!compare_mode)return 2;
    int dx=!strcmp(argv[1],"dx");
    int busy=argc==2&&!strcmp(argv[1],"busy");
    if(!dx&&!busy&&strcmp(argv[1],"gdi"))return 2;
    SetEnvironmentVariableW(L"UI_LIGHT_RENDERER",dx||busy?L"dx":L"gdi");
    SetEnvironmentVariableW(L"UI_UX_TRACE",compare_mode?NULL:L"1");
    if(ui_framework_initialize()!=UI_STATUS_OK)return 1;
    HWND root=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST,L"STATIC",L"Light composition test",
        WS_POPUP|WS_CLIPCHILDREN,40,60,172,112,NULL,NULL,GetModuleHandleW(NULL),NULL);
    if(!root)return 1;
    ui_host_config_t hc_host={0};hc_host.size=sizeof(hc_host);hc_host.api_version=UI_FRAMEWORK_API_VERSION;hc_host.native_parent=root;
    ui_host_t *host=ui_host_create(&hc_host);
    ui_light_web_config_t cfg={0};cfg.size=sizeof(cfg);cfg.parent_hwnd=root;
    ui_web_backend_t *backend=ui_light_web_backend_create(&cfg);
    ShowWindow(root,SW_SHOWNOACTIVATE);
    for(int pass=0;pass<(compare_mode?1:2);++pass){
        ui_web_view_t *view=ui_web_view_create(host,backend);
        if(!view){CHECK(view!=NULL);break;}
        HWND child=(HWND)ui_web_view_native_handle(view);
        if(busy)CHECK(occupy_target(child));
        CHECK(ui_web_view_load_html(view,html)==UI_STATUS_OK);
        for(int dpi=96;dpi<=144;dpi+=48){
            printf("path=%s pass=%d dpi=%d\n",argv[1],pass,dpi);
            int x=MulDiv(32,dpi,96),other=MulDiv(90,dpi,96),y=MulDiv(22,dpi,96);
            CHECK(ui_web_view_resize(view,112,72,(uint32_t)dpi)==UI_STATUS_OK);
            UpdateWindow(child);
            if(!wait_pixel(child,x,x,32)){CHECK(0);break;}
            CHECK(sample(child,other,y)==112);
            if(compare_mode){compare(view,child,dpi,x);continue;}
            point(view,child,1);
            observe(child,x,x,dx,192);
            CHECK(sample(child,other,y)==112);
            point(view,child,0);
            observe(child,x,x,dx,32);
            point(view,child,1);DwmFlush();point(view,child,0);
            CHECK(settle(child,x,x,32));
            CHECK(sample(child,other,y)==112);
            if(failures)break;
        }
        if(busy)CHECK(occupy_target(NULL));
        ui_web_view_destroy(view);
        CHECK(!IsWindow(child));
        if(failures)break;
    }
    ui_light_web_backend_destroy(backend);ui_host_destroy(host);DestroyWindow(root);
    printf("failures=%d\n",failures);return failures?1:0;
}
