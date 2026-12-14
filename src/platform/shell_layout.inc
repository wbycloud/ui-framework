/* Versioned layout persistence and logical gestures. Included after the shell
 * implementation so both native and Web chrome retain their existing slots. */
#define LAYOUT_HEADER 96u
#define LAYOUT_RECORD 112u
#define PANEL_V6_SIZE 48u
_Static_assert(offsetof(ui_panel_layout_t,tab_group_id)==48,"API7 panel append");
_Static_assert(offsetof(ui_panel_layout_t,tab_active)==56,"API7 full field boundary");
static uint32_t layout_read(const unsigned char *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void layout_write(unsigned char *p,uint32_t n)
{p[0]=(unsigned char)n;p[1]=(unsigned char)(n>>8);p[2]=(unsigned char)(n>>16);p[3]=(unsigned char)(n>>24);}
static uint64_t layout_read64(const unsigned char *p)
{return layout_read(p)|((uint64_t)layout_read(p+4)<<32);}
static void layout_write64(unsigned char *p,uint64_t v)
{layout_write(p,(uint32_t)v);layout_write(p+4,(uint32_t)(v>>32));}
static int panel_tab_visible(const ui_native_panel_t *p)
{return !p->tab_group||p->tab_active||p->manual_floating;}
static void select_group_tab(ui_native_panel_t *panels,size_t count,uint64_t group)
{
    ui_native_panel_t *active=NULL;
    for(size_t i=0;i<count;++i){
        ui_native_panel_t *p=&panels[i];
        if(p->tab_group==group&&!p->closed&&!p->manual_floating&&(!active||p->tab_active))active=p;
    }
    if(active)for(size_t i=0;i<count;++i)if(panels[i].tab_group==group)panels[i].tab_active=&panels[i]==active;
}
static void prepare_layout(ui_native_shell_t *s)
{
 size_t i;int bottom=0;
 if(!s->bottom_extent)s->bottom_extent=220;if(!s->next_tab_group)s->next_tab_group=1;
 for(i=0;i<s->panel_count;++i){ui_native_panel_t *p=&s->panels[i];
  if(p->tab_group)select_group_tab(s->panels,s->panel_count,p->tab_group);
  if(p->dock_region==UI_LAYOUT_REGION_BOTTOM&&!p->closed&&!p->manual_floating)bottom=s->bottom_extent;
 }
 if(s->host->bottom_height!=bottom){s->host->bottom_height=bottom;(void)ui_layout_recompute(s->host);}
}
static int layout_allowed(ui_native_shell_t *s)
{return s&&!s->host->dispatch_blocked&&!s->host->modal_component;}
static ui_status_t layout_changed(ui_native_shell_t *s)
{
    HWND focus=s->offscreen?NULL:GetFocus();ui_status_t status;(void)ui_host_hide_tooltip(s->host);status=ui_native_shell_reflow(s);
    if(focus&&s->active&&!s->host->modal_component&&IsWindowVisible(focus)&&IsWindowEnabled(focus))SetFocus(focus);
    if(status==UI_STATUS_OK)(void)ui_host_emit_event(s->host,"ui.shell.changed","{}");return status;
}
static ui_rect_t panel_dock_rect(const ui_native_panel_t *panels,size_t panel_count,const ui_native_panel_t *panel,ui_rect_t side)
{
    size_t i,count=0;int before=0,total=0,min_height=28,room;ui_rect_t r=side;
    if(panel->tab_group&&!panel->tab_active)for(i=0;i<panel_count;++i)if(panels[i].tab_group==panel->tab_group&&panels[i].tab_active)return panel_dock_rect(panels,panel_count,&panels[i],side);
    for(i=0;i<panel_count;++i){const ui_native_panel_t *p=&panels[i];int weight;
        if(p->kind!=UI_PANEL_SIDEBAR||p->manual_floating||p->closed||!panel_tab_visible(p)||p->dock_region!=panel->dock_region)continue;
        weight=p->collapsed?0:(p->height>28?p->height-28:100);total+=weight;++count;
        if(p->order<panel->order||(p->order==panel->order&&p<panel))before+=weight;}
    if(!count)return r;if(side.height<(int)count*28)min_height=side.height/(int)count;
    room=side.height-(int)count*min_height;{
        int ordinal=0,weight=panel->collapsed?0:(panel->height>28?panel->height-28:100);
        for(i=0;i<panel_count;++i){const ui_native_panel_t *p=&panels[i];
            if(p->kind==UI_PANEL_SIDEBAR&&!p->manual_floating&&!p->closed&&panel_tab_visible(p)&&p->dock_region==panel->dock_region&&
              (p->order<panel->order||(p->order==panel->order&&p<panel)))++ordinal;}
        r.y+=ordinal*min_height+(total?(int)((int64_t)room*before/total):0);
        r.height=min_height+(total?(int)((int64_t)room*(before+weight)/total)-(int)((int64_t)room*before/total):room/(int)count);
    }return r;
}
static void position_panel(ui_native_shell_t *s,ui_native_panel_t *p,HWND window)
{
    RECT wr;MONITORINFO monitor={0};POINT origin={0,0};uint32_t dpi=p->saved_dpi?p->saved_dpi:s->host->dpi;
    int width=logical_to_pixels(p->saved_float.width?p->saved_float.width:(p->preferred_width>0?p->preferred_width:320),dpi);
    int height=logical_to_pixels(p->saved_float.height?p->saved_float.height:240,dpi);
    if(width<logical_to_pixels(160,dpi))width=logical_to_pixels(160,dpi);
    if(height<logical_to_pixels(120,dpi))height=logical_to_pixels(120,dpi);
    if(p->saved_float.width){origin.x=logical_to_pixels(p->saved_float.x,dpi);origin.y=logical_to_pixels(p->saved_float.y,dpi);}
    else{ClientToScreen(s->parent,&origin);origin.x+=40;origin.y+=48;}
    wr=(RECT){origin.x,origin.y,origin.x+width,origin.y+height};monitor.cbSize=sizeof(monitor);
    if(GetMonitorInfoW(MonitorFromRect(&wr,MONITOR_DEFAULTTONEAREST),&monitor)){
        RECT work=monitor.rcWork;if(width>work.right-work.left)width=work.right-work.left;if(height>work.bottom-work.top)height=work.bottom-work.top;
        if(origin.x>work.right-width)origin.x=work.right-width;if(origin.x<work.left)origin.x=work.left;
        if(origin.y>work.bottom-height)origin.y=work.bottom-height;if(origin.y<work.top)origin.y=work.top;
    }
    (void)SetWindowPos(window,NULL,origin.x,origin.y,width,height,SWP_NOACTIVATE|SWP_NOZORDER);p->positioned=1;
}
ui_status_t ui_shell_get_panel_layout(ui_shell_t *shell,const char *id,ui_panel_layout_t *out)
{
    ui_native_panel_t *p;RECT r;uint32_t dpi;
    if(!shell||!shell->native||!id||!out||out->size<PANEL_V6_SIZE)return UI_STATUS_INVALID_ARGUMENT;
    p=find_panel(shell->native,id);if(!p)return UI_STATUS_NOT_FOUND;
    out->dock_region=p->dock_region;out->floating=p->kind==UI_PANEL_FLOATING||p->manual_floating;
    out->collapsed=p->collapsed;out->closed=p->closed;out->order=p->order;out->height=p->height;
    if(out->size>=56)out->tab_group_id=p->tab_group;if(out->size>=60)out->tab_active=p->tab_active;
    out->floating_rect=p->saved_float;out->dpi=p->saved_dpi?p->saved_dpi:shell->native->host->dpi;
    if(!shell->native->offscreen&&p->floating&&GetWindowRect(p->popup?p->popup:p->hwnd,&r)){
        dpi=p->floating_dpi?p->floating_dpi:out->dpi;out->dpi=dpi;
        if(shell->native->drag_active && shell->native->drag_window==(p->popup?p->popup:p->hwnd)){
            r=shell->native->drag_origin;dpi=out->dpi=shell->native->drag_origin_dpi;
        }
        out->floating_rect=(ui_rect_t){MulDiv(r.left,96,(int)dpi),MulDiv(r.top,96,(int)dpi),MulDiv(r.right-r.left,96,(int)dpi),MulDiv(r.bottom-r.top,96,(int)dpi)};
    }return UI_STATUS_OK;
}
static int valid_panel_layout(const ui_panel_layout_t *p)
{
    return p&&p->size>=PANEL_V6_SIZE&&(p->dock_region==UI_LAYOUT_REGION_LEFT_SIDEBAR||p->dock_region==UI_LAYOUT_REGION_RIGHT_SIDEBAR||p->dock_region==UI_LAYOUT_REGION_BOTTOM)&&
      (p->floating==0||p->floating==1)&&(p->collapsed==0||p->collapsed==1)&&(p->closed==0||p->closed==1)&&
      p->order>=0&&p->order<=511&&p->height>=0&&p->height<=32767&&p->dpi>0&&p->dpi<=768&&
      p->floating_rect.x>=-1000000&&p->floating_rect.x<=1000000&&p->floating_rect.y>=-1000000&&p->floating_rect.y<=1000000&&
      p->floating_rect.width>=0&&p->floating_rect.width<=32767&&p->floating_rect.height>=0&&p->floating_rect.height<=32767&&(p->size<60||p->tab_active==0||p->tab_active==1)&&(p->size<56||p->tab_group_id!=UINT64_MAX)&&(p->size<56||!p->tab_group_id||!p->floating);
}
static void assign_panel(ui_native_panel_t *p,const ui_panel_layout_t *v)
{if(v->size>=56)p->tab_group=v->tab_group_id;else if(p->dock_region!=v->dock_region||v->floating)p->tab_group=0;if(v->size>=60)p->tab_active=v->tab_active;
 p->kind=UI_PANEL_SIDEBAR;p->dock_region=v->dock_region;p->manual_floating=v->floating;p->collapsed=v->collapsed;p->closed=v->closed;p->order=v->order;p->height=v->height;p->saved_float=v->floating_rect;p->saved_dpi=v->dpi;p->positioned=0;}
ui_status_t ui_shell_set_panel_layout(ui_shell_t *shell,const char *id,const ui_panel_layout_t *v)
{
    ui_native_shell_t *s;ui_native_panel_t *p;if(!shell||!shell->native||!id||!valid_panel_layout(v))return UI_STATUS_INVALID_ARGUMENT;
    s=shell->native;if(!layout_allowed(s))return UI_STATUS_CANCELLED;p=find_panel(s,id);if(!p)return UI_STATUS_NOT_FOUND;
    if(v->size>=56&&v->tab_group_id){size_t i;for(i=0;i<s->panel_count;++i){ui_native_panel_t *q=&s->panels[i];if(q!=p&&q->tab_group==v->tab_group_id&&q->dock_region!=v->dock_region)return UI_STATUS_INVALID_ARGUMENT;}
      if(v->size>=60&&v->tab_active)for(i=0;i<s->panel_count;++i)if(s->panels[i].tab_group==v->tab_group_id)s->panels[i].tab_active=0;
      if(v->tab_group_id>=s->next_tab_group)s->next_tab_group=v->tab_group_id==UINT64_MAX?UINT64_MAX:v->tab_group_id+1;}
    s->layout_enabled=1;assign_panel(p,v);return layout_changed(s);
}
ui_status_t ui_shell_save_layout(ui_shell_t *shell,void *buffer,size_t capacity,size_t *required)
{
 ui_native_shell_t *s;unsigned char *data=buffer;size_t i,j,n,header,record;int fields[16],v2;
 if(!shell||!shell->native||!required)return UI_STATUS_INVALID_ARGUMENT;s=shell->native;v2=s->host->api_version>=7;
 for(i=0;i<s->panel_count;++i)if(s->panels[i].tab_group||s->panels[i].dock_region==UI_LAYOUT_REGION_BOTTOM)v2=1;
 header=v2?96:80;record=v2?112:104;n=header+s->panel_count*record;
 if(n>65536||s->panel_count>512)return UI_STATUS_LIMIT_EXCEEDED;*required=n;
 for(i=0;i<s->panel_count;++i){if(strlen(s->panels[i].id)>63)return UI_STATUS_LIMIT_EXCEEDED;if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s->panels[i].id,-1,NULL,0))return UI_STATUS_INVALID_ARGUMENT;}
 if(!buffer)return UI_STATUS_OK;if(capacity<n)return UI_STATUS_LIMIT_EXCEEDED;memset(data,0,n);memcpy(data,"ULYT",4);
 layout_write(data+4,v2?2:1);layout_write(data+8,(uint32_t)s->panel_count);layout_write(data+12,(uint32_t)n);
 memcpy(fields,&s->host->layout.menu_bar_height,sizeof(fields));for(j=0;j<16;++j)layout_write(data+16+j*4,(uint32_t)fields[j]);
 if(v2){layout_write(data+80,(uint32_t)(s->bottom_extent?s->bottom_extent:220));layout_write64(data+88,s->next_tab_group?s->next_tab_group:1);}
 for(i=0;i<s->panel_count;++i){ui_panel_layout_t v={0};unsigned char *r=data+header+i*record;v.size=sizeof(v);
  (void)ui_shell_get_panel_layout(shell,s->panels[i].id,&v);memcpy(r,s->panels[i].id,strlen(s->panels[i].id));
  layout_write(r+64,(uint32_t)v.dock_region);layout_write(r+68,(uint32_t)(v.floating|v.collapsed<<1|v.closed<<2|(v2?v.tab_active<<3:0)));
  layout_write(r+72,(uint32_t)v.order);layout_write(r+76,(uint32_t)v.height);layout_write(r+80,(uint32_t)v.floating_rect.x);layout_write(r+84,(uint32_t)v.floating_rect.y);
  layout_write(r+88,(uint32_t)v.floating_rect.width);layout_write(r+92,(uint32_t)v.floating_rect.height);layout_write(r+96,v.dpi);if(v2)layout_write64(r+104,v.tab_group_id);
 }return UI_STATUS_OK;
}
static ui_panel_layout_t read_panel_layout(const unsigned char *r,int v2)
{
 ui_panel_layout_t v={0};uint32_t flags=layout_read(r+68);v.size=sizeof(v);v.dock_region=(ui_layout_region_t)layout_read(r+64);
 v.floating=(int)(flags&1);v.collapsed=(int)((flags>>1)&1);v.closed=(int)((flags>>2)&1);v.order=(int)layout_read(r+72);v.height=(int)layout_read(r+76);
 v.floating_rect=(ui_rect_t){(int)layout_read(r+80),(int)layout_read(r+84),(int)layout_read(r+88),(int)layout_read(r+92)};v.dpi=layout_read(r+96);
 if(v2){v.tab_group_id=layout_read64(r+104);v.tab_active=(int)((flags>>3)&1);}return v;
}
ui_status_t ui_shell_restore_layout(ui_shell_t *shell,const void *buffer,size_t bytes)
{
 const unsigned char *data=buffer;ui_native_shell_t *s;uint32_t count,version;size_t i,j,header,record;ui_layout_desc_t layout={0};int fields[16],bottom=220;
 ui_host_config_t config={0};ui_host_t *validator;ui_status_t status;uint64_t next=1;
 if(!shell||!shell->native||!data||bytes<80||bytes>65536||memcmp(data,"ULYT",4))return UI_STATUS_INVALID_ARGUMENT;
 version=layout_read(data+4);if(version!=1&&version!=2)return UI_STATUS_UNSUPPORTED;s=shell->native;if(!layout_allowed(s))return UI_STATUS_CANCELLED;
 header=version==2?96:80;record=version==2?112:104;count=layout_read(data+8);if(count>512||bytes!=header+(size_t)count*record||layout_read(data+12)!=bytes)return UI_STATUS_INVALID_ARGUMENT;
 if(version==2){bottom=(int)layout_read(data+80);next=layout_read64(data+88);if(bottom<28||bottom>32767||layout_read(data+84)||!next)return UI_STATUS_INVALID_ARGUMENT;}
 for(i=0;i<count;++i){const unsigned char *r=data+header+i*record;ui_panel_layout_t v=read_panel_layout(r,version==2);
  if(!r[0]||!memchr(r,0,64)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(const char *)r,-1,NULL,0)||layout_read(r+68)>(version==2?15u:7u)||layout_read(r+100)||!valid_panel_layout(&v))return UI_STATUS_INVALID_ARGUMENT;
  if(version==1&&v.dock_region==UI_LAYOUT_REGION_BOTTOM)return UI_STATUS_INVALID_ARGUMENT;
  if(v.tab_group_id&&(v.tab_group_id>=next||v.floating))return UI_STATUS_INVALID_ARGUMENT;
  for(j=0;j<i;++j){const unsigned char *q=data+header+j*record;ui_panel_layout_t prior=read_panel_layout(q,version==2);
   if(!strcmp((const char *)r,(const char *)q))return UI_STATUS_INVALID_ARGUMENT;
   if(v.tab_group_id&&v.tab_group_id==prior.tab_group_id&&(v.dock_region!=prior.dock_region||(v.tab_active&&prior.tab_active)))return UI_STATUS_INVALID_ARGUMENT;}
 }
 layout.size=sizeof(layout);for(j=0;j<16;++j){fields[j]=(int)layout_read(data+16+j*4);if(fields[j]<0||fields[j]>32767)return UI_STATUS_INVALID_ARGUMENT;}memcpy(&layout.menu_bar_height,fields,sizeof(fields));
 config.size=sizeof(config);config.api_version=UI_FRAMEWORK_API_VERSION;validator=ui_host_create(&config);if(!validator)return UI_STATUS_OUT_OF_MEMORY;
 status=ui_host_set_layout(validator,&layout);ui_host_destroy(validator);if(status!=UI_STATUS_OK)return status;
 /* Validate associations with new panels that are absent from the saved bytes. */
 for(i=0;i<count;++i){ui_panel_layout_t v=read_panel_layout(data+header+i*record,version==2);
  if(v.tab_group_id)for(j=0;j<s->panel_count;++j){ui_native_panel_t *q=&s->panels[j];size_t k;for(k=0;k<count;++k)if(!strcmp(q->id,(const char *)(data+header+k*record)))break;
   if(k==count&&q->tab_group==v.tab_group_id&&q->dock_region!=v.dock_region)return UI_STATUS_INVALID_ARGUMENT;}}
 s->layout_enabled=1;s->bottom_extent=bottom;s->next_tab_group=next;
 for(i=0;i<count;++i){const unsigned char *r=data+header+i*record;ui_native_panel_t *p=find_panel(s,(const char *)r);ui_panel_layout_t v=read_panel_layout(r,version==2);if(p)assign_panel(p,&v);}
 for(i=0;i<s->panel_count;++i)if(s->panels[i].tab_group>=s->next_tab_group)s->next_tab_group=s->panels[i].tab_group+1;
 status=ui_host_set_layout(s->host,&layout);return status==UI_STATUS_OK?layout_changed(s):status;
}
ui_status_t ui_shell_set_bottom_height(ui_shell_t *shell,int extent)
{
 ui_native_shell_t *s;if(!shell||!shell->native||extent<28||extent>32767)return UI_STATUS_INVALID_ARGUMENT;s=shell->native;
 if(!layout_allowed(s))return UI_STATUS_CANCELLED;s->bottom_extent=extent;s->layout_enabled=1;return layout_changed(s);
}
ui_status_t ui_shell_activate_panel(ui_shell_t *shell,const char *id)
{
 ui_native_shell_t *s;ui_native_panel_t *p;size_t i;if(!shell||!shell->native||!id)return UI_STATUS_INVALID_ARGUMENT;s=shell->native;
 if(!layout_allowed(s)||!s->active)return UI_STATUS_CANCELLED;p=find_panel(s,id);if(!p)return UI_STATUS_NOT_FOUND;
 if(p->tab_group)for(i=0;i<s->panel_count;++i)if(s->panels[i].tab_group==p->tab_group)s->panels[i].tab_active=0;
 p->tab_active=1;p->closed=p->collapsed=0;s->layout_enabled=1;return layout_changed(s);
}
static ui_status_t join_panel_tab(ui_native_panel_t *panels,size_t count,uint64_t *next_group,
                                  ui_native_panel_t *moving,ui_native_panel_t *anchor)
{
    uint64_t group=anchor->tab_group;
    if(moving==anchor)return UI_STATUS_INVALID_ARGUMENT;
    if(anchor->manual_floating||anchor->kind==UI_PANEL_FLOATING)return UI_STATUS_UNSUPPORTED;
    if(!group){
        if(*next_group==UINT64_MAX)return UI_STATUS_LIMIT_EXCEEDED;
        if(!*next_group)*next_group=1;
        anchor->tab_group=group=(*next_group)++;
    }
    for(size_t i=0;i<count;++i)if(panels[i].tab_group==group)panels[i].tab_active=0;
    moving->kind=UI_PANEL_SIDEBAR;moving->manual_floating=moving->closed=moving->collapsed=0;
    moving->tab_group=group;moving->tab_active=1;moving->dock_region=anchor->dock_region;
    moving->order=anchor->order;moving->height=anchor->height;
    return UI_STATUS_OK;
}

ui_status_t ui_shell_dock_panel_tab(ui_shell_t *shell,const char *moving,const char *anchor)
{
 ui_native_shell_t *s;ui_native_panel_t *p,*q;ui_status_t status;
 if(!shell||!shell->native||!moving||!anchor)return UI_STATUS_INVALID_ARGUMENT;s=shell->native;
 if(!layout_allowed(s)||!s->active)return UI_STATUS_CANCELLED;p=find_panel(s,moving);q=find_panel(s,anchor);
 if(!p||!q)return UI_STATUS_NOT_FOUND;
 status=join_panel_tab(s->panels,s->panel_count,&s->next_tab_group,p,q);if(status!=UI_STATUS_OK)return status;
 s->layout_enabled=1;return layout_changed(s);
}
ui_status_t ui_shell_reset_layout(ui_shell_t *shell)
{
    ui_native_shell_t *s;size_t i;if(!shell||!shell->native)return UI_STATUS_INVALID_ARGUMENT;s=shell->native;if(!layout_allowed(s))return UI_STATUS_CANCELLED;
    if(s->drag_active)(void)ui_shell_end_panel_drag(shell,0);s->layout_enabled=1;s->bottom_extent=220;s->next_tab_group=1;
    for(i=0;i<s->panel_count;++i){ui_native_panel_t *p=&s->panels[i];ui_panel_entry_t *e;for(e=s->host->panels;e&&strcmp(e->id,p->id);e=e->next){}
        if(e){p->kind=e->kind;p->dock_region=e->dock_region;p->manual_floating=p->collapsed=p->closed=p->positioned=0;p->order=(int)i;p->height=0;p->saved_float=(ui_rect_t){0,0,0,0};p->saved_dpi=0;p->tab_group=0;p->tab_active=0;}}
    {ui_status_t status=ui_host_set_layout(s->host,&s->default_layout);return status==UI_STATUS_OK?layout_changed(s):status;}
}
ui_status_t ui_shell_resize_splitter(ui_shell_t *shell,ui_layout_region_t region,const char *id,int extent)
{
    ui_native_shell_t *s;ui_layout_desc_t l;int min,max;if(!shell||!shell->native||(region!=UI_LAYOUT_REGION_LEFT_SIDEBAR&&region!=UI_LAYOUT_REGION_RIGHT_SIDEBAR&&region!=UI_LAYOUT_REGION_BOTTOM))return UI_STATUS_INVALID_ARGUMENT;
    s=shell->native;if(!layout_allowed(s))return UI_STATUS_CANCELLED;s->layout_enabled=1;l=s->host->layout;
    if(id){ui_native_panel_t *p=find_panel(s,id),*next=NULL;ui_rect_t r;size_t i;if(!p||p->dock_region!=region||p->floating)return UI_STATUS_NOT_FOUND;
        for(i=0;i<s->panel_count;++i){ui_native_panel_t *n=&s->panels[i];if(n->dock_region==region&&!n->floating&&!n->closed&&panel_tab_visible(n)&&n!=p&&n->order>p->order&&(!next||n->order<next->order))next=n;}
        if(!next)return UI_STATUS_NOT_FOUND;r=p->slot->frame_rect;min=72;max=r.height+next->slot->frame_rect.height-72;if(max<min)return UI_STATUS_CANCELLED;
        if(extent<min)extent=min;if(extent>max)extent=max;
        for(i=0;i<s->panel_count;++i){ui_native_panel_t *n=&s->panels[i];if(n->dock_region==region&&!n->floating&&!n->closed&&panel_tab_visible(n)&&!n->collapsed)n->height=n->slot->frame_rect.height;}
        p->height=extent;next->height=r.height+next->slot->frame_rect.height-extent;
    }else if(region==UI_LAYOUT_REGION_BOTTOM){return ui_shell_set_bottom_height(shell,extent<28?28:extent>32767?32767:extent);}else{int available=s->host->host_rect.width-(l.main_min_width?l.main_min_width:400)-28;
        min=region==UI_LAYOUT_REGION_LEFT_SIDEBAR?l.left_sidebar_min_width:l.right_sidebar_min_width;if(!min)min=80;
        max=region==UI_LAYOUT_REGION_LEFT_SIDEBAR?l.left_sidebar_max_width:l.right_sidebar_max_width;if(!max)max=32767;if(max>available)max=available;if(max<min)return UI_STATUS_CANCELLED;
        if(extent<min)extent=min;if(extent>max)extent=max;
        if(s->split_active&&extent==(region==UI_LAYOUT_REGION_LEFT_SIDEBAR?l.left_sidebar_width:l.right_sidebar_width)&&
           extent==(region==UI_LAYOUT_REGION_LEFT_SIDEBAR?l.left_sidebar_preferred_width:l.right_sidebar_preferred_width))return UI_STATUS_OK;
        if(region==UI_LAYOUT_REGION_LEFT_SIDEBAR)l.left_sidebar_width=l.left_sidebar_preferred_width=extent;else l.right_sidebar_width=l.right_sidebar_preferred_width=extent;
        {ui_status_t status=ui_host_set_layout(s->host,&l);if(status!=UI_STATUS_OK)return status;}}
    return layout_changed(s);
}
static void clamp_floating_windows(ui_native_shell_t *s)
{
    size_t i;if(s->offscreen||!s->layout_enabled)return;
    for(i=0;i<s->panel_count;++i){ui_native_panel_t *p=&s->panels[i];HWND window=p->popup?p->popup:p->hwnd;RECT r;MONITORINFO m={0};int width,height,x,y;
        if(!p->floating||!window||!GetWindowRect(window,&r))continue;m.cbSize=sizeof(m);if(!GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST),&m))continue;
        width=r.right-r.left;height=r.bottom-r.top;if(width<logical_to_pixels(160,p->floating_dpi))width=logical_to_pixels(160,p->floating_dpi);if(height<logical_to_pixels(120,p->floating_dpi))height=logical_to_pixels(120,p->floating_dpi);if(width>m.rcWork.right-m.rcWork.left)width=m.rcWork.right-m.rcWork.left;if(height>m.rcWork.bottom-m.rcWork.top)height=m.rcWork.bottom-m.rcWork.top;
        x=r.left;y=r.top;if(x>m.rcWork.right-width)x=m.rcWork.right-width;if(x<m.rcWork.left)x=m.rcWork.left;if(y>m.rcWork.bottom-height)y=m.rcWork.bottom-height;if(y<m.rcWork.top)y=m.rcWork.top;
        if(x!=r.left||y!=r.top||width!=r.right-r.left||height!=r.bottom-r.top)(void)SetWindowPos(window,NULL,x,y,width,height,SWP_NOACTIVATE|SWP_NOZORDER);
    }
}
static const wchar_t drag_preview_class[]=L"UIFrameworkPanelDragPreview";
static const wchar_t drag_outline_class[]=L"UIFrameworkPanelDockOutline";
/* The outline window keys out its center. Each layer can then have its own
   opacity without sampling or repainting the application behind the preview. */
#define DOCK_TRANSPARENT_KEY RGB(255,0,255)

static BYTE drag_preview_alpha(const ui_native_shell_t *s)
{return s->preview_docked?(s->host->menu_dark?20:18):45;}

static void sync_drag_preview_theme(ui_native_shell_t *s)
{
    if(!s->drag_preview)return;
    InvalidateRect(s->drag_preview,NULL,FALSE);
    if(s->drag_outline)InvalidateRect(s->drag_outline,NULL,FALSE);
    if(IsWindowVisible(s->drag_preview))ui_window_fade_to(s->drag_preview,&s->preview_fade,drag_preview_alpha(s),s->preview_motion);
}

static LRESULT CALLBACK drag_preview_proc(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    ui_native_shell_t *s=(ui_native_shell_t *)GetWindowLongPtrW(window,GWLP_USERDATA);
    if(message==WM_NCCREATE){
        s=(ui_native_shell_t *)((CREATESTRUCTW *)lp)->lpCreateParams;
        SetWindowLongPtrW(window,GWLP_USERDATA,(LONG_PTR)s);
    }
    if(message==WM_NCHITTEST)return HTTRANSPARENT;
    if(message==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
    if(!s)return DefWindowProcW(window,message,wp,lp);
    if(message==WM_TIMER && wp==UI_WINDOW_FADE_TIMER && window==s->drag_preview){ui_window_fade_tick(window,&s->preview_fade);return 0;}
    if(message==WM_SETTINGCHANGE&&window==s->drag_preview){
        s->preview_motion=ui_window_motion_enabled();
        if(!s->preview_motion && s->preview_fade.running)
            ui_window_fade_to(window,&s->preview_fade,s->preview_fade.target,FALSE);
    }
    if(message==WM_NCDESTROY&&window==s->drag_preview)ui_window_fade_stop(window,&s->preview_fade);
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_PAINT||message==WM_PRINTCLIENT){
        PAINTSTRUCT paint;HDC dc=message==WM_PAINT?BeginPaint(window,&paint):(HDC)wp;RECT rect;
        ui_theme_info_t theme={0};theme.size=sizeof(theme);(void)ui_host_get_theme(s->host,&theme);
        BOOL outline=window==s->drag_outline;
        uint32_t fill=s->preview_docked?theme.accent_rgba:theme.muted_text_rgba;
        HBRUSH brush=(HBRUSH)GetStockObject(DC_BRUSH);
        GetClientRect(window,&rect);SetDCBrushColor(dc,outline?DOCK_TRANSPARENT_KEY:RGB(fill>>24,fill>>16,fill>>8));FillRect(dc,&rect,brush);
        if(outline||!s->preview_docked){
            uint32_t edge=outline?theme.accent_rgba:theme.text_rgba;SetDCBrushColor(dc,RGB(edge>>24,edge>>16,edge>>8));
            int border=logical_to_pixels(2,s->host->dpi);
            for(int i=0;i<border&&!IsRectEmpty(&rect);++i){FrameRect(dc,&rect,brush);InflateRect(&rect,-1,-1);}
        }
        if(message==WM_PAINT)EndPaint(window,&paint);return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}

static HWND create_drag_layer(ui_native_shell_t *s,const wchar_t *name,HWND owner)
{
    WNDCLASSW wc={0};wc.lpfnWndProc=drag_preview_proc;wc.lpszClassName=name;wc.style=CS_HREDRAW|CS_VREDRAW;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           name,&wc.hInstance))return NULL;
    if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return NULL;
    HWND window=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        name,L"",WS_POPUP,0,0,0,0,owner,NULL,wc.hInstance,s);
    if(window)ui_window_system_frame(window,TRUE);else UnregisterClassW(name,wc.hInstance);
    return window;
}

static void place_drag_layer(HWND window,POINT at,int width,int height)
{
    RECT r;
    if(!IsWindowVisible(window)||!GetWindowRect(window,&r)||r.left!=at.x||r.top!=at.y||r.right-r.left!=width||r.bottom-r.top!=height)
        SetWindowPos(window,HWND_TOP,at.x,at.y,width,height,SWP_SHOWWINDOW|SWP_NOACTIVATE);
}

static void hide_drag_preview(ui_native_shell_t *s)
{
    if(s->drag_outline&&IsWindowVisible(s->drag_outline))ShowWindow(s->drag_outline,SW_HIDE);
    if(s->drag_preview&&IsWindowVisible(s->drag_preview)){
        ui_window_fade_stop(s->drag_preview,&s->preview_fade);ShowWindow(s->drag_preview,SW_HIDE);
    }
}

static void show_drag_preview(ui_native_shell_t *s,POINT at,int width,int height)
{
    const BOOL docked=s->drag_region!=UI_LAYOUT_REGION_NONE;
    if(width<=0||height<=0||!IsWindowVisible(s->parent)){hide_drag_preview(s);return;}
    if(!s->drag_preview){
        s->drag_preview=create_drag_layer(s,drag_preview_class,GetAncestor(s->parent,GA_ROOT));
        if(!s->drag_preview)return;
    }
    if(!IsWindowVisible(s->drag_preview)){
        if(!ui_window_fade_apply(s->drag_preview,&s->preview_fade,docked?4:24))return;
    }
    if(s->preview_docked!=docked){s->preview_docked=docked;InvalidateRect(s->drag_preview,NULL,FALSE);}
    ui_window_fade_to(s->drag_preview,&s->preview_fade,drag_preview_alpha(s),s->preview_motion);
    place_drag_layer(s->drag_preview,at,width,height);
    if(docked){
        if(!s->drag_outline){
            s->drag_outline=create_drag_layer(s,drag_outline_class,s->drag_preview);
            if(!s->drag_outline)return;
            if(!SetLayeredWindowAttributes(s->drag_outline,DOCK_TRANSPARENT_KEY,230,LWA_COLORKEY|LWA_ALPHA)){
                DestroyWindow(s->drag_outline);s->drag_outline=NULL;return;
            }
        }
        place_drag_layer(s->drag_outline,at,width,height);
    }else if(s->drag_outline&&IsWindowVisible(s->drag_outline))ShowWindow(s->drag_outline,SW_HIDE);
}

static HWND live_drag_window(ui_native_shell_t *s)
{
    ui_native_panel_t *p=s->drag_window?find_panel(s,s->drag_id):NULL;
    return p && p->floating && !p->closed && (p->popup?p->popup:p->hwnd)==s->drag_window &&
           IsWindow(s->drag_window)?s->drag_window:NULL;
}

/* Use the same insertion and tab operations on the preview copy and on drop.
   Slot rectangles are the pre-drop hit targets; these operations never move a window. */
static void insert_panel_in_stack(ui_native_panel_t *panels,size_t panel_count,ui_native_panel_t *moving,
                                  ui_layout_region_t region,int pointer_y)
{
    size_t order[512],count=0,insert=0;
    for(size_t i=0;i<panel_count;++i){
        if(&panels[i]==moving||panels[i].dock_region!=region)continue;
        size_t j=count;
        while(j&&panels[order[j-1]].order>panels[i].order){order[j]=order[j-1];--j;}
        order[j]=i;++count;
    }
    for(size_t i=0;i<count;++i){
        const ui_native_panel_t *p=&panels[order[i]];
        ui_rect_t frame=p->slot->frame_rect;
        if(p->kind==UI_PANEL_SIDEBAR&&!p->manual_floating&&!p->closed&&panel_tab_visible(p)&&
           pointer_y>=frame.y+frame.height/2)insert=i+1;
    }
    for(size_t i=0;i<count;++i)panels[order[i]].order=(int)(i+(i>=insert));
    moving->kind=UI_PANEL_SIDEBAR;moving->manual_floating=moving->closed=moving->collapsed=0;
    moving->dock_region=region;moving->order=(int)insert;moving->tab_group=0;moving->tab_active=0;
}

static int dock_contains(ui_rect_t rect,int x,int y)
{return x>=rect.x&&y>=rect.y&&x<rect.x+rect.width&&y<rect.y+rect.height;}

static ui_layout_region_t dock_region_at(ui_native_shell_t *s,int x,int y,ui_rect_t *area)
{
    const ui_layout_region_t sides[]={UI_LAYOUT_REGION_LEFT_SIDEBAR,UI_LAYOUT_REGION_RIGHT_SIDEBAR};
    for(size_t i=0;i<2;++i){
        ui_sidebar_state_t state;
        if(ui_host_get_sidebar_state(s->host,sides[i],&state)==UI_STATUS_OK&&state==UI_SIDEBAR_VISIBLE&&
           ui_host_get_rect(s->host,sides[i],area)==UI_STATUS_OK&&dock_contains(*area,x,y))return sides[i];
    }
    ui_rect_t content,bottom;
    if(ui_host_get_rect(s->host,UI_LAYOUT_REGION_MAIN,&content)!=UI_STATUS_OK||
       ui_host_get_rect(s->host,UI_LAYOUT_REGION_BOTTOM,&bottom)!=UI_STATUS_OK)return UI_LAYOUT_REGION_NONE;
    content.height+=bottom.height;
    *area=ui_layout_bottom_rect(content,s->bottom_extent);
    return dock_contains(*area,x,y)?UI_LAYOUT_REGION_BOTTOM:UI_LAYOUT_REGION_NONE;
}

static ui_status_t project_dock_frame(ui_native_shell_t *s,int x,int y,ui_rect_t *frame)
{
    ui_rect_t area;
    ui_native_panel_t *moving=find_panel(s,s->drag_id),*anchor=NULL;
    if(!moving)return UI_STATUS_NOT_FOUND;
    if(s->panel_count>512)return UI_STATUS_LIMIT_EXCEEDED;
    s->drag_tab[0]=0;s->drag_region=dock_region_at(s,x,y,&area);
    if(s->drag_region==UI_LAYOUT_REGION_NONE)return UI_STATUS_OK;
    for(size_t i=0;i<s->panel_count;++i){
        ui_native_panel_t *p=&s->panels[i];ui_rect_t header=p->slot->frame_rect;
        if(p==moving||p->dock_region!=s->drag_region||p->kind!=UI_PANEL_SIDEBAR||p->manual_floating||
           p->closed||!panel_tab_visible(p)||strlen(p->id)>=sizeof(s->drag_tab))continue;
        if(header.height>28)header.height=28;
        if(dock_contains(header,x,y)){anchor=p;break;}
    }
    if(s->drag_layout_capacity<s->panel_count){
        ui_native_panel_t *copy=realloc(s->drag_layout,s->panel_count*sizeof(*copy));
        if(!copy)return UI_STATUS_OUT_OF_MEMORY;
        s->drag_layout=copy;s->drag_layout_capacity=s->panel_count;
    }
    ui_native_panel_t *copy=s->drag_layout;
    memcpy(copy,s->panels,s->panel_count*sizeof(*copy));
    ui_native_panel_t *placed=&copy[moving-s->panels];
    uint64_t old_group=placed->tab_group;
    if(anchor){
        uint64_t next=s->next_tab_group;
        ui_status_t status=join_panel_tab(copy,s->panel_count,&next,placed,&copy[anchor-s->panels]);
        if(status!=UI_STATUS_OK)return status;
        strcpy(s->drag_tab,anchor->id);
    }else insert_panel_in_stack(copy,s->panel_count,placed,s->drag_region,y);
    if(old_group&&old_group!=placed->tab_group)select_group_tab(copy,s->panel_count,old_group);
    ui_rect_t result=panel_dock_rect(copy,s->panel_count,placed,area);
    if(result.width>0&&result.height>0)*frame=result;
    else{s->drag_region=UI_LAYOUT_REGION_NONE;s->drag_tab[0]=0;}
    return UI_STATUS_OK;
}

ui_status_t ui_shell_begin_panel_drag(ui_shell_t *shell,const char *id)
{
    ui_native_shell_t *s;if(!shell||!shell->native||!id||strlen(id)>63)return UI_STATUS_INVALID_ARGUMENT;s=shell->native;
    if(!layout_allowed(s)||!s->active)return UI_STATUS_CANCELLED;if(s->drag_active||s->split_active)return UI_STATUS_ALREADY_EXISTS;if(!find_panel(s,id))return UI_STATUS_NOT_FOUND;if(s->panel_count>512)return UI_STATUS_LIMIT_EXCEEDED;
    s->drag_float=(ui_rect_t){20,14,320,240};s->drag_window=NULL;s->drag_moved=FALSE;
    {ui_native_panel_t *panel=find_panel(s,id);if(panel->saved_float.width){s->drag_float.width=panel->saved_float.width;s->drag_float.height=panel->saved_float.height;}
     if(!s->offscreen){RECT frame;POINT at;HWND window=panel->floating&&panel->popup?panel->popup:panel->hwnd;
       s->preview_motion=ui_window_motion_enabled();
       if(GetWindowRect(window,&frame)&&GetCursorPos(&at)){if(panel->floating){
            BOOL full=FALSE;
            if(IsWindowVisible(window)&&!(GetWindowLongPtrW(window,GWL_STYLE)&WS_CHILD)&&
               SystemParametersInfoW(SPI_GETDRAGFULLWINDOWS,0,&full,0)&&full){
                s->drag_window=window;s->drag_origin=frame;
                s->drag_origin_dpi=panel->floating_dpi?panel->floating_dpi:s->host->dpi;
            }
            s->drag_float=(ui_rect_t){MulDiv(at.x-frame.left,96,(int)s->host->dpi),MulDiv(at.y-frame.top,96,(int)s->host->dpi),MulDiv(frame.right-frame.left,96,(int)s->host->dpi),MulDiv(frame.bottom-frame.top,96,(int)s->host->dpi)};}
        else{ScreenToClient(s->parent,&at);s->drag_float.x=MulDiv(at.x,96,(int)s->host->dpi)-panel->slot->frame_rect.x;s->drag_float.y=MulDiv(at.y,96,(int)s->host->dpi)-panel->slot->frame_rect.y;if(!panel->saved_float.width){s->drag_float.width=panel->slot->frame_rect.width;s->drag_float.height=panel->slot->frame_rect.height;}}}}}
    (void)ui_host_hide_tooltip(s->host);s->drag_active=1;s->drag_region=UI_LAYOUT_REGION_NONE;s->drag_tab[0]=0;strcpy(s->drag_id,id);
    s->drag_waiting=FALSE;
    if(!s->offscreen){
        s->drag_waiting=GetCursorPos(&s->drag_press)&&ScreenToClient(s->parent,&s->drag_press);
        s->gesture_focus=GetFocus();SetFocus(s->parent);SetCapture(s->parent);
        SetCursor(LoadCursor(NULL,IDC_SIZEALL));
    }
    return UI_STATUS_OK;
}
ui_status_t ui_shell_update_panel_drag(ui_shell_t *shell,int x,int y,ui_rect_t *preview,ui_layout_region_t *region)
{
    ui_native_shell_t *s;ui_rect_t r;ui_status_t status;if(!shell||!shell->native||!preview||!region)return UI_STATUS_INVALID_ARGUMENT;s=shell->native;
    if(!s->drag_active)return UI_STATUS_NOT_FOUND;if(!layout_allowed(s)||!s->active){(void)ui_shell_end_panel_drag(shell,0);return UI_STATUS_CANCELLED;}
    s->drag_waiting=FALSE;s->drag_x=x;s->drag_y=y;r=(ui_rect_t){x-s->drag_float.x,y-s->drag_float.y,s->drag_float.width,s->drag_float.height};
    status=project_dock_frame(s,x,y,&r);
    if(status!=UI_STATUS_OK){(void)ui_shell_end_panel_drag(shell,0);return status;}
    *preview=r;*region=s->drag_region;
    if(!s->offscreen){RECT px=logical_rect_to_pixels(&r,s->host->dpi);POINT at={px.left,px.top};HWND moving=live_drag_window(s);
        ClientToScreen(s->parent,&at);
        if(moving){
            POINT origin={logical_to_pixels(x-s->drag_float.x,s->host->dpi),logical_to_pixels(y-s->drag_float.y,s->host->dpi)};
            RECT old;ClientToScreen(s->parent,&origin);
            if(GetWindowRect(moving,&old)&&(old.left!=origin.x||old.top!=origin.y)){
                s->drag_moved=TRUE;
                if(!SetWindowPos(moving,NULL,origin.x,origin.y,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER)){
                    if(s->drag_active)(void)ui_shell_end_panel_drag(shell,0);
                    return UI_STATUS_PLATFORM_ERROR;
                }
                if(!s->drag_active)return UI_STATUS_CANCELLED;
            }
        }
        if(!moving||s->drag_region!=UI_LAYOUT_REGION_NONE)show_drag_preview(s,at,px.right-px.left,px.bottom-px.top);
        else hide_drag_preview(s);}
    return UI_STATUS_OK;
}
ui_status_t ui_shell_end_panel_drag(ui_shell_t *shell,int commit)
{
    ui_native_shell_t *s;ui_panel_layout_t v={0};char id[64];ui_status_t status=UI_STATUS_OK;HWND moving;
    if(!shell||!shell->native)return UI_STATUS_INVALID_ARGUMENT;s=shell->native;if(!s->drag_active)return UI_STATUS_NOT_FOUND;
    if(s->drag_waiting)commit=0;
    strcpy(id,s->drag_id);moving=live_drag_window(s);s->drag_active=0;
    free(s->drag_layout);s->drag_layout=NULL;s->drag_layout_capacity=0;
    if(s->drag_preview){
        HINSTANCE module=(HINSTANCE)GetWindowLongPtrW(s->drag_preview,GWLP_HINSTANCE);
        DestroyWindow(s->drag_preview);s->drag_preview=s->drag_outline=NULL;
        if(module){UnregisterClassW(drag_outline_class,module);UnregisterClassW(drag_preview_class,module);}
    }
    if(!s->offscreen&&GetCapture()==s->parent)ReleaseCapture();
    if(commit){if(!layout_allowed(s)||!s->active){status=UI_STATUS_CANCELLED;goto finished_drag;}v.size=sizeof(v);status=ui_shell_get_panel_layout(shell,id,&v);if(status!=UI_STATUS_OK)goto finished_drag;
        if(s->drag_tab[0]){status=ui_shell_dock_panel_tab(shell,id,s->drag_tab);goto finished_drag;}
        v.tab_group_id=0;v.tab_active=0;v.floating=s->drag_region==UI_LAYOUT_REGION_NONE;v.closed=v.collapsed=0;
        if(!v.floating){ui_native_panel_t *p=find_panel(s,id);
            if(s->panel_count>512){status=UI_STATUS_LIMIT_EXCEEDED;goto finished_drag;}
            if(moving){RECT r=s->drag_origin;int dpi=(int)s->drag_origin_dpi;v.dpi=s->drag_origin_dpi;
                v.floating_rect=(ui_rect_t){MulDiv(r.left,96,dpi),MulDiv(r.top,96,dpi),MulDiv(r.right-r.left,96,dpi),MulDiv(r.bottom-r.top,96,dpi)};}
            insert_panel_in_stack(s->panels,s->panel_count,p,s->drag_region,s->drag_y);
            s->layout_enabled=1;p->saved_float=v.floating_rect;p->saved_dpi=v.dpi;p->positioned=0;
            status=layout_changed(s);goto finished_drag;
        }
        else if(!moving){POINT p={logical_to_pixels(s->drag_x-s->drag_float.x,s->host->dpi),logical_to_pixels(s->drag_y-s->drag_float.y,s->host->dpi)};if(!s->offscreen)ClientToScreen(s->parent,&p);v.dpi=s->host->dpi;v.floating_rect=(ui_rect_t){MulDiv(p.x,96,(int)v.dpi),MulDiv(p.y,96,(int)v.dpi),s->drag_float.width,s->drag_float.height};}
        status=ui_shell_set_panel_layout(shell,id,&v);
    }
finished_drag:
    if((!commit||status!=UI_STATUS_OK)&&s->drag_moved&&live_drag_window(s)){
        RECT r=s->drag_origin;
        SetWindowPos(s->drag_window,NULL,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
    }
    s->drag_window=NULL;s->drag_moved=FALSE;
    if(s->gesture_focus&&s->active&&layout_allowed(s)&&IsWindowVisible(s->gesture_focus)&&IsWindowEnabled(s->gesture_focus))SetFocus(s->gesture_focus);s->gesture_focus=NULL;return status;
}

static void end_splitter(ui_native_shell_t *s,int commit)
{
    void *data=s->split_snapshot;size_t bytes=s->split_bytes;s->split_snapshot=NULL;s->split_active=0;
    if(GetCapture()==s->parent)ReleaseCapture();if(!commit&&layout_allowed(s))(void)ui_shell_restore_layout(&s->shell,data,bytes);free(data);
    if(s->gesture_focus&&s->active&&layout_allowed(s)&&IsWindowVisible(s->gesture_focus)&&IsWindowEnabled(s->gesture_focus))SetFocus(s->gesture_focus);s->gesture_focus=NULL;
}
ui_status_t ui_shell_begin_splitter_drag(ui_shell_t *shell,ui_layout_region_t region,const char *id)
{
    ui_native_shell_t *s;ui_status_t status;size_t n=0;
    if(!shell||!shell->native||(region!=UI_LAYOUT_REGION_LEFT_SIDEBAR&&region!=UI_LAYOUT_REGION_RIGHT_SIDEBAR&&region!=UI_LAYOUT_REGION_BOTTOM)||(id&&strlen(id)>63))return UI_STATUS_INVALID_ARGUMENT;
    s=shell->native;if(s->offscreen)return UI_STATUS_UNSUPPORTED;if(!s->active||!layout_allowed(s))return UI_STATUS_CANCELLED;
    if(s->drag_active||s->split_active)return UI_STATUS_ALREADY_EXISTS;if(id&&!find_panel(s,id))return UI_STATUS_NOT_FOUND;
    status=ui_shell_save_layout(shell,NULL,0,&n);if(status!=UI_STATUS_OK)return status;s->split_snapshot=malloc(n);if(!s->split_snapshot)return UI_STATUS_OUT_OF_MEMORY;
    status=ui_shell_save_layout(shell,s->split_snapshot,n,&n);if(status!=UI_STATUS_OK){free(s->split_snapshot);s->split_snapshot=NULL;return status;}
    s->split_bytes=n;s->split_active=1;s->split_region=region;s->split_id[0]=0;if(id)strcpy(s->split_id,id);
    s->gesture_focus=GetFocus();SetFocus(s->parent);SetCapture(s->parent);
    SetCursor(LoadCursor(NULL,id||region==UI_LAYOUT_REGION_BOTTOM?IDC_SIZENS:IDC_SIZEWE));return UI_STATUS_OK;
}
static int panel_drag_started(const ui_native_shell_t *s,LPARAM position)
{
    return !s->drag_waiting||abs(GET_X_LPARAM(position)-s->drag_press.x)>=GetSystemMetrics(SM_CXDRAG)||
           abs(GET_Y_LPARAM(position)-s->drag_press.y)>=GetSystemMetrics(SM_CYDRAG);
}
static LRESULT CALLBACK layout_subclass(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR subclass,DWORD_PTR data)
{
    ui_native_shell_t *s=(ui_native_shell_t *)data;int handled=0;(void)subclass;
    if(message==WM_DISPLAYCHANGE||(message==WM_SETTINGCHANGE&&wp==SPI_SETWORKAREA))clamp_floating_windows(s);
    if(s->drag_active||s->split_active){
        if(message==WM_SETCURSOR&&LOWORD(lp)==HTCLIENT){
            SetCursor(LoadCursor(NULL,s->drag_active?IDC_SIZEALL:(s->split_id[0]||s->split_region==UI_LAYOUT_REGION_BOTTOM?IDC_SIZENS:IDC_SIZEWE)));
            return TRUE;
        }
        ui_dispatch_enter(s->host);
        if(message==WM_MOUSEMOVE){int x=MulDiv((short)LOWORD(lp),96,(int)s->host->dpi),y=MulDiv((short)HIWORD(lp),96,(int)s->host->dpi);handled=1;
            if(!layout_allowed(s)||!s->active){if(s->drag_active)(void)ui_shell_end_panel_drag(&s->shell,0);if(s->split_active)end_splitter(s,0);}
            else if(s->drag_active){ui_rect_t r;ui_layout_region_t region;if(panel_drag_started(s,lp))(void)ui_shell_update_panel_drag(&s->shell,x,y,&r,&region);}
            else if(s->split_id[0]){ui_native_panel_t *p=find_panel(s,s->split_id);if(p)(void)ui_shell_resize_splitter(&s->shell,s->split_region,s->split_id,y-p->slot->frame_rect.y);}
            else {ui_rect_t side;if(ui_host_get_rect(s->host,s->split_region,&side)==UI_STATUS_OK){
                int extent=s->split_region==UI_LAYOUT_REGION_BOTTOM?side.y+side.height-y:s->split_region==UI_LAYOUT_REGION_LEFT_SIDEBAR?x-side.x:side.x+side.width-x;
                (void)ui_shell_resize_splitter(&s->shell,s->split_region,NULL,extent);
            }}
        }else if(message==WM_LBUTTONUP){handled=1;if(s->drag_active){
            ui_rect_t preview;ui_layout_region_t region;
            int x=MulDiv(GET_X_LPARAM(lp),96,(int)s->host->dpi),y=MulDiv(GET_Y_LPARAM(lp),96,(int)s->host->dpi);
            if(!panel_drag_started(s,lp))(void)ui_shell_end_panel_drag(&s->shell,0);
            else if(ui_shell_update_panel_drag(&s->shell,x,y,&preview,&region)==UI_STATUS_OK)
                (void)ui_shell_end_panel_drag(&s->shell,1);
        }if(s->split_active)end_splitter(s,1);}
        else if((message==WM_KEYDOWN&&wp==VK_ESCAPE)||message==WM_CANCELMODE||message==WM_CAPTURECHANGED){handled=1;if(s->drag_active)(void)ui_shell_end_panel_drag(&s->shell,0);if(s->split_active)end_splitter(s,0);}
        ui_dispatch_leave(s->host);
    }
    return handled?0:DefSubclassProc(window,message,wp,lp);
}
