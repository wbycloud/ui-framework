#ifndef UI_WIN32_MOTION_H
#define UI_WIN32_MOTION_H

#include <windows.h>
#include <dwmapi.h>

/* Transient visuals have their own HWND. The application, GL and WebView
   windows keep a normal frame and the system move/size loop. */
static inline BOOL ui_window_motion_enabled(void)
{
    BOOL enabled = FALSE;
    HIGHCONTRASTW hc={0};hc.cbSize=sizeof(hc);
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0)&&enabled&&
        SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0)&&!(hc.dwFlags&HCF_HIGHCONTRASTON);
}

static inline void ui_window_system_frame(HWND window, BOOL compact_corners)
{
    BOOL disabled = !ui_window_motion_enabled();
    /* DWMWA_WINDOW_CORNER_PREFERENCE, also buildable with a pre-Win11 SDK. */
    int corners = compact_corners ? 3 : 2;
    (void)DwmSetWindowAttribute(window,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));
    (void)DwmSetWindowAttribute(window,33,&corners,sizeof(corners));
}

/* Sample the elapsed time, independently of WM_TIMER coalescing. A 16 ms
   minimum can turn into two desktop timer ticks on a 15.6 ms clock. */
static inline ULONGLONG ui_motion_ms(void)
{
    LARGE_INTEGER time, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&time);
    return (ULONGLONG)(time.QuadPart / frequency.QuadPart) * 1000 +
           (time.QuadPart % frequency.QuadPart) * 1000 / frequency.QuadPart;
}

enum { UI_WINDOW_FADE_TIMER = 0x5857, UI_WINDOW_FADE_MS = 120 };
typedef struct ui_window_fade {
    ULONGLONG start;
    BYTE from, current, target;
    BOOL running;
} ui_window_fade_t;

static inline void ui_window_fade_stop(HWND window, ui_window_fade_t *fade)
{
    if (fade->running) KillTimer(window,UI_WINDOW_FADE_TIMER);
    fade->running=FALSE;
}

static inline BOOL ui_window_fade_apply(HWND window, ui_window_fade_t *fade, BYTE alpha)
{
    if (!SetLayeredWindowAttributes(window,0,alpha,LWA_ALPHA)) return FALSE;
    fade->current=alpha;
    return TRUE;
}

static inline void ui_window_fade_tick(HWND window, ui_window_fade_t *fade)
{
    if (!fade->running) return;
    ULONGLONG elapsed=ui_motion_ms()-fade->start;
    if (elapsed>=UI_WINDOW_FADE_MS) {
        ui_window_fade_stop(window,fade);
        (void)ui_window_fade_apply(window,fade,fade->target);
        return;
    }
    int left=UI_WINDOW_FADE_MS-(int)elapsed;
    /* Truncate progress toward the starting alpha. Rounding the remainder
       can expose the terminal value while the timer is still running. */
    int span=UI_WINDOW_FADE_MS*UI_WINDOW_FADE_MS;
    int alpha=fade->from+((int)fade->target-fade->from)*(span-left*left)/span;
    if (alpha!=fade->current) (void)ui_window_fade_apply(window,fade,(BYTE)alpha);
}

static inline void ui_window_fade_to(HWND window, ui_window_fade_t *fade, BYTE target, BOOL animate)
{
    if (animate && fade->target==target && (fade->running || fade->current==target)) return;
    ui_window_fade_stop(window,fade);
    fade->target=target;
    if (animate && fade->current!=target) {
        fade->from=fade->current;
        fade->start=ui_motion_ms();
        fade->running=SetTimer(window,UI_WINDOW_FADE_TIMER,USER_TIMER_MINIMUM,NULL)!=0;
    }
    if (!fade->running) (void)ui_window_fade_apply(window,fade,target);
}
#endif
