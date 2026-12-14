/* Animate the clipped, full-width assistant. A docked application's surface
 * changes size once. No intermediate frame qualifies as a visible review. */
enum { HOST_DRAWER_TIMER=0x504, HOST_DRAWER_MS=176 };

static int drawer_extent(host_window_t *s)
{
    RECT client;GetClientRect(s->hwnd,&client);
    return assistant_width(s,MulDiv(client.right,96,(int)s->dpi));
}

static void finish_drawer(host_window_t *s)
{
    KillTimer(s->hwnd,HOST_DRAWER_TIMER);s->drawer.running=0;
    if(!s->workspace||s->exiting)return;
    s->drawer.width=assistant_visible(s)?drawer_extent(s):0;
    ai_projection_invalidate(s);layout(s);
    if(s->ai_unified&&IsWindowVisible(s->hwnd)&&GetForegroundWindow()==s->hwnd){
        if(assistant_visible(s)&&s->drawer.focus_input){
            ui_element_presentation_t p={0};p.size=sizeof(p);
            if(!ui_web_view_get_presentation(s->view,"ai-input",&p)&&p.visible&&p.enabled){
                SetFocus(s->web_hwnd);
                (void)ui_web_view_post_json(s->view,"{\"type\":\"focus-composer\"}");
            }
        }else if(!assistant_visible(s)&&s->drawer.instance==ui_workspace_active(s->workspace)){
            HWND focus=s->drawer.previous_focus;
            if(focus&&IsChild(s->hwnd,focus)&&IsWindowVisible(focus)&&IsWindowEnabled(focus))SetFocus(focus);
        }
    }
    if(!assistant_visible(s))s->drawer.previous_focus=NULL;
    s->drawer.focus_input=0;
}

static void drawer_frame(host_window_t *s)
{
    if(!s->drawer.running)return;
    ULONGLONG elapsed=ui_motion_ms()-s->drawer.started;
    if(elapsed>=(unsigned)s->drawer.duration||!s->workspace||s->exiting){finish_drawer(s);return;}
    double left=1.0-(double)elapsed/s->drawer.duration;
    int to=s->assistant_expanded>0?drawer_extent(s):0;
    int width=(int)(to+(s->drawer.from-to)*left*left*left+0.5);
    if(width==s->drawer.width)return;
    s->drawer.width=width;
    char packet[80];snprintf(packet,sizeof(packet),"{\"type\":\"drawer\",\"width\":%d}",width);
    if(ui_web_view_post_json(s->view,packet)){finish_drawer(s);return;}
    update_region(s,1);
}

static void toggle_assistant(host_window_t *s)
{
    if(s->app_window||s->exiting||!s->workspace||s->confirm_waiting)return;
    int open=s->assistant_expanded<=0,extent=drawer_extent(s);
    if(!s->drawer.running)s->drawer.width=open?0:extent;
    if(open){
        HWND focus=GetFocus();
        if(focus&&focus!=s->web_hwnd&&IsChild(s->hwnd,focus))s->drawer.previous_focus=focus;
        s->drawer.instance=ui_workspace_active(s->workspace);
    }
    s->drawer.focus_input=open;s->assistant_expanded=open?1:-1;
    ai_projection_invalidate(s);
    s->drawer.from=s->drawer.width;
    int distance=abs((open?extent:0)-s->drawer.width);
    if(!s->ai_unified||!extent||!distance||!IsWindowVisible(s->hwnd)||IsIconic(s->hwnd)||
       !ui_window_motion_enabled()||!SetTimer(s->hwnd,HOST_DRAWER_TIMER,10,NULL)){
        finish_drawer(s);return;
    }
    s->drawer.duration=48+MulDiv(HOST_DRAWER_MS-48,distance,extent);
    s->drawer.running=1;layout(s);
    s->drawer.started=ui_motion_ms();
}
