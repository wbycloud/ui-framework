/* A compositor frame uses the same Light painter as the CPU and capture
 * paths. Only the changing patch is uploaded to DirectComposition. */
static HBITMAP lw_patch(lw_view_t *view,HDC target,RECT client,RECT area,
                        ULONGLONG now,void **bits)
{
    int width=area.right-area.left,height=area.bottom-area.top;
    HDC dc=CreateCompatibleDC(target);
    if(!dc)return NULL;
    HBITMAP bitmap=lw_paint_bitmap(target,width,height,bits);
    HGDIOBJ old=bitmap?SelectObject(dc,bitmap):NULL;
    if(old&&SetViewportOrgEx(dc,-area.left,-area.top,NULL)){
        lw_paint(view,dc,client,*bits,width,now);
        GdiFlush();
        SelectObject(dc,old);
        DeleteDC(dc);
        return bitmap;
    }
    DeleteDC(dc);
    if(bitmap)DeleteObject(bitmap);
    return NULL;
}

/* Only simultaneous color transitions have one common quadratic curve.
 * Staggered changes still use the Light timer. Limit the extra layer to 4 MiB. */
static unsigned lw_fade_area(lw_view_t *view,RECT client,ULONGLONG now,RECT *area)
{
    ULONGLONG end=0;
    int staggered=0;
    SetRectEmpty(area);
    for(int i=0;i<view->node_count;++i){
        lw_node_t *node=&view->nodes[i];
        if(!node->used||!node->visible||!node->fade_start)continue;
        ULONGLONG until=node->fade_start+(unsigned)node->style.transition_ms;
        if(until<=now){node->fade_start=0;continue;}
        RECT bounds=lw_pixel_rect(view,node->clip),part;
        if(!IntersectRect(&part,&bounds,&client))continue;
        UnionRect(area,area,&part);
        if(end&&end!=until)staggered=1;
        end=until;
    }
    if(staggered||!end||!view->motion_enabled||
       (uint64_t)(area->right-area->left)*(area->bottom-area->top)>1024*1024)return 0;
    return (unsigned)(end-now);
}

/* Keep the final pixels in the HWND's DC for callers that read it directly.
 * The temporary hardware layer covers that exact region and fades away.
 * On fallback, paint the current time and let the original timer continue. */
static ULONGLONG lw_present_fade(lw_view_t *view,HDC dc,RECT client,ULONGLONG now)
{
    RECT area;
    void *pixels=NULL;
    HBITMAP current=NULL;
    HRESULT hr=S_OK;
    if(!view->motion_enabled&&!view->dx)return now;
    if(!view->dx)hr=lw_dx_create(view->hwnd,&view->dx);
    /* Do not rescan the node list on scroll, layout and static repaints. */
    if(SUCCEEDED(hr)&&!view->motion_timer&&!view->dx_fading)return now;
    now=ui_motion_ms();
    unsigned ms=lw_fade_area(view,client,now,&area);
    if(SUCCEEDED(hr)&&ms){
        current=lw_patch(view,dc,client,area,now,&pixels);
        if(!current)hr=E_OUTOFMEMORY;
        else{
            ULONGLONG elapsed=ui_motion_ms()-now;
            ms=elapsed<ms?ms-(unsigned)elapsed:0;
            now+=elapsed;
        }
    }
    if(SUCCEEDED(hr))hr=lw_dx_fade(view->dx,area,pixels,ms);
    if(current)DeleteObject(current);
    if(FAILED(hr)){
        if(view->trace_enabled)fprintf(stderr,"UX_LIGHT_DX fallback=GDI hr=0x%08lx\n",(unsigned long)hr);
        view->dx_enabled=0;
        lw_dx_destroy(view->dx);
        view->dx=NULL;
        InvalidateRect(view->hwnd,NULL,FALSE);
        if(view->dx_fading&&view->motion_enabled)lw_motion_start(view);
        return now;
    }
    view->dx_fading=ms!=0;
    if(ms){
        if(view->trace_enabled)fprintf(stderr,"UX_LIGHT_DX hardware=1 patch=%ldx%ld fadeMs=%u\n",
            area.right-area.left,area.bottom-area.top,ms);
        lw_motion_stop(view);
    }else if(!IsRectEmpty(&area)&&view->motion_enabled)lw_motion_start(view);
    return now+ms;
}
