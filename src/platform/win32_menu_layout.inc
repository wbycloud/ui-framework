#include <oleacc.h>
#include <wchar.h>

typedef struct bar_item {
    MSAAMENUINFO accessible;
    wchar_t *label;
    UINT width,height;
    HBITMAP size_bitmap;
} bar_item;
typedef struct bar_layout {
    HMENU menu;
    HFONT font;
    HBRUSH background,original_background;
    int32_t rgb;
    int high_contrast;
    uint32_t dpi;int font_px,inset_px;
    int count;
    bar_item *items;
} bar_layout;

static int bar_high_contrast(void)
{
    HIGHCONTRASTW hc={sizeof(hc)};
    return !SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) ||
           (hc.dwFlags&HCF_HIGHCONTRASTON);
}

static BOOL bar_background(HMENU menu,HBRUSH brush)
{
    MENUINFO info={sizeof(info)};
    info.fMask=MIM_BACKGROUND;info.hbrBack=brush;
    return SetMenuInfo(menu,&info);
}

static bar_item *bar_find(bar_layout *bar,ULONG_PTR data)
{
    for(int i=0;i<bar->count;++i)
        if(data==(ULONG_PTR)&bar->items[i])return &bar->items[i];
    return NULL;
}

static void bar_free(bar_layout *bar)
{
    for(int i=0;i<bar->count;++i){
        if(bar->items[i].size_bitmap)DeleteObject(bar->items[i].size_bitmap);
        free(bar->items[i].label);free(bar->items[i].accessible.pszWText);
    }
    if(bar->font)DeleteObject(bar->font);
    if(bar->background)DeleteObject(bar->background);
    free(bar->items);free(bar);
}

/* Restore by identity, including when only a prefix was installed. */
static int bar_restore(bar_layout *bar)
{
    if(bar->background && IsMenu(bar->menu) &&
       !bar_background(bar->menu,bar->original_background))return 0;
    int count=GetMenuItemCount(bar->menu);
    for(int i=0;i<count;++i){
        MENUITEMINFOW mi={sizeof(mi)};
        mi.fMask=MIIM_FTYPE|MIIM_DATA;
        if(!GetMenuItemInfoW(bar->menu,(UINT)i,TRUE,&mi))return 0;
        if(!bar_find(bar,mi.dwItemData))continue;
        mi.fMask|=MIIM_BITMAP;mi.hbmpItem=NULL;mi.fType &= ~MFT_OWNERDRAW;mi.dwItemData=0;
        if(!SetMenuItemInfoW(bar->menu,(UINT)i,TRUE,&mi))return 0;
    }
    return 1;
}

/* USER32 paints a separate physical pixel between the menu and the client. */
static void bar_draw_seam(HWND w,bar_layout *bar)
{
    RECT last,client,frame;POINT origin={0};
    if(!bar->background || bar->high_contrast || GetMenu(w)!=bar->menu ||
       !GetMenuItemRect(w,bar->menu,(UINT)(bar->count-1),&last) ||
       !ClientToScreen(w,&origin) || last.bottom!=origin.y-1 ||
       !GetClientRect(w,&client) || !GetWindowRect(w,&frame))return;
    RECT seam={origin.x-frame.left,last.bottom-frame.top,
               origin.x-frame.left+client.right,origin.y-frame.top};
    HDC dc=GetWindowDC(w);
    if(dc){FillRect(dc,&seam,bar->background);ReleaseDC(w,dc);}
}

static LRESULT CALLBACK bar_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    bar_layout *bar=(bar_layout *)data;
    if((msg==WM_NCPAINT || (msg==WM_NCACTIVATE && lp!=-1)) && bar->background && !bar->high_contrast){
        LRESULT result=DefSubclassProc(w,msg,wp,lp);
        DWORD_PTR current;
        if(GetWindowSubclass(w,bar_proc,id,&current))bar_draw_seam(w,(bar_layout *)current);
        return result;
    }else if(msg==WM_NCDESTROY){
        bar_restore(bar);RemoveWindowSubclass(w,bar_proc,id);bar_free(bar);
    }else if((msg==WM_SETTINGCHANGE || msg==WM_THEMECHANGED || msg==WM_SYSCOLORCHANGE) && bar->background){
        bar->high_contrast=bar_high_contrast();
        bar_background(bar->menu,bar->high_contrast?NULL:bar->background);
        DrawMenuBar(w);
    }else if(msg==WM_MEASUREITEM && lp){
        MEASUREITEMSTRUCT *m=(MEASUREITEMSTRUCT *)lp;
        bar_item *item=m->CtlType==ODT_MENU?bar_find(bar,m->itemData):NULL;
        if(item){m->itemWidth=item->width;m->itemHeight=item->height;return TRUE;}
    }else if(msg==WM_DRAWITEM && lp){
        DRAWITEMSTRUCT *d=(DRAWITEMSTRUCT *)lp;
        bar_item *item=d->CtlType==ODT_MENU?bar_find(bar,d->itemData):NULL;
        if(item){
            int active=d->itemState&(ODS_SELECTED|ODS_HOTLIGHT);
            int bg=active?COLOR_HIGHLIGHT:COLOR_MENUBAR;
            int fg=d->itemState&(ODS_DISABLED|ODS_GRAYED)?COLOR_GRAYTEXT:active?COLOR_HIGHLIGHTTEXT:COLOR_MENUTEXT;
            int save=SaveDC(d->hDC);if(!save)return FALSE;
            int custom=bar->background && !bar->high_contrast && !active;
            COLORREF text=GetSysColor(fg);
            if(custom && fg==COLOR_MENUTEXT){
                int luma=299*((bar->rgb>>16)&255)+587*((bar->rgb>>8)&255)+114*(bar->rgb&255);
                text=luma<128000?RGB(255,255,255):RGB(0,0,0);
            }
            FillRect(d->hDC,&d->rcItem,custom?bar->background:GetSysColorBrush(bg));
            SelectObject(d->hDC,bar->font);SetTextColor(d->hDC,text);
            SetBkMode(d->hDC,TRANSPARENT);
            RECT r=d->rcItem;
            DrawTextW(d->hDC,item->label,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|
                      ((d->itemState&ODS_NOACCEL)?DT_HIDEPREFIX:0));
            RestoreDC(d->hDC,save);return TRUE;
        }
    }
    return DefSubclassProc(w,msg,wp,lp);
}

static ui_status_t bar_prepare_item(bar_layout *bar,int index,HDC dc,int pad,int height_pad)
{
    MENUITEMINFOW mi={sizeof(mi)};
    mi.fMask=MIIM_FTYPE|MIIM_DATA|MIIM_BITMAP|MIIM_STRING;
    if(!GetMenuItemInfoW(bar->menu,(UINT)index,TRUE,&mi))return UI_STATUS_PLATFORM_ERROR;
    if(!mi.cch||mi.dwItemData||mi.hbmpItem||(mi.fType&(MFT_OWNERDRAW|MFT_SEPARATOR|MFT_BITMAP)))
        return UI_STATUS_UNSUPPORTED;
    bar_item *item=&bar->items[index];
    size_t chars=(size_t)mi.cch+1;
    item->label=calloc(chars,sizeof(wchar_t));
    wchar_t *name=calloc(chars,sizeof(wchar_t));item->accessible.pszWText=name;
    if(!item->label||!name)return UI_STATUS_OUT_OF_MEMORY;
    if(!GetMenuStringW(bar->menu,(UINT)index,item->label,(int)chars,MF_BYPOSITION))
        return UI_STATUS_PLATFORM_ERROR;
    for(const wchar_t *p=item->label;*p;++p){
        if(*p==L'&'){if(p[1]!=L'&')continue;++p;}
        *name++=*p;
    }
    item->accessible.dwMSAASignature=MSAA_MENU_SIG;
    item->accessible.cchWText=(DWORD)(name-item->accessible.pszWText);
    RECT r={0};
    if(!DrawTextW(dc,item->label,-1,&r,DT_SINGLELINE|DT_CALCRECT))return UI_STATUS_PLATFORM_ERROR;
    item->width=(UINT)max(1,r.right+pad);item->height=(UINT)(r.bottom+height_pad);
    /* With a top-level HMENU, USER32 takes row height from the bitmap and
     * adds two system character widths around each item's measured width. */
    int margin=2*(int)LOWORD(GetDialogBaseUnits());
    item->size_bitmap=CreateBitmap(max(1,(int)item->width-margin),(int)item->height,1,1,NULL);
    return item->size_bitmap?UI_STATUS_OK:UI_STATUS_PLATFORM_ERROR;
}

ui_status_t ui_native_window_set_menu_background(void *window,int32_t rgb)
{
    HWND w=(HWND)window;DWORD_PTR data=0;
    if(!valid_window(w)||rgb < -1||rgb>0xffffff)return UI_STATUS_INVALID_ARGUMENT;
    if(!GetWindowSubclass(w,bar_proc,1,&data))return rgb<0?UI_STATUS_OK:UI_STATUS_NOT_FOUND;
    bar_layout *bar=(bar_layout *)data;
    if(!bar->background && rgb<0)return UI_STATUS_OK;
    if(!bar->background){
        MENUINFO info={sizeof(info)};info.fMask=MIM_BACKGROUND;
        if(!GetMenuInfo(bar->menu,&info))return UI_STATUS_PLATFORM_ERROR;
        bar->original_background=info.hbrBack;
    }
    HBRUSH next=rgb<0?NULL:CreateSolidBrush(RGB(rgb>>16,rgb>>8,rgb));
    if(rgb>=0 && !next)return UI_STATUS_OUT_OF_MEMORY;
    int hc=bar_high_contrast();
    HBRUSH effective=next?(hc?NULL:next):bar->original_background;
    if(!bar_background(bar->menu,effective)){
        if(next)DeleteObject(next);
        return UI_STATUS_PLATFORM_ERROR;
    }
    if(bar->background)DeleteObject(bar->background);
    bar->background=next;bar->rgb=rgb;bar->high_contrast=hc;
    return DrawMenuBar(w)?UI_STATUS_OK:UI_STATUS_PLATFORM_ERROR;
}

ui_status_t ui_native_window_set_menu_layout(void *window,uint32_t dpi,int font_px,int inset_px)
{
    HWND w=(HWND)window;DWORD_PTR data=0;
    if(!valid_window(w)||(dpi&&(dpi>768||font_px<1||font_px>128||inset_px<0||inset_px>128)))
        return UI_STATUS_INVALID_ARGUMENT;
    int32_t rgb=-1;
    if(GetWindowSubclass(w,bar_proc,1,&data)){
        bar_layout *old=(bar_layout *)data;
        if(old->background)rgb=old->rgb;
        if(!bar_restore(old))return UI_STATUS_PLATFORM_ERROR;
        RemoveWindowSubclass(w,bar_proc,1);bar_free(old);DrawMenuBar(w);
    }
    if(!dpi)return UI_STATUS_OK;
    HMENU menu=GetMenu(w);int count=GetMenuItemCount(menu);
    if(count<1)return UI_STATUS_NOT_FOUND;
    bar_layout *bar=calloc(1,sizeof(*bar));if(!bar)return UI_STATUS_OUT_OF_MEMORY;
    bar->menu=menu;bar->items=calloc((size_t)count,sizeof(*bar->items));
    if(!bar->items){bar_free(bar);return UI_STATUS_OUT_OF_MEMORY;}
    bar->count=count;bar->dpi=dpi;bar->font_px=font_px;bar->inset_px=inset_px;
    NONCLIENTMETRICSW metrics={sizeof(metrics)};
    if(!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS,sizeof(metrics),&metrics,0)){
        bar_free(bar);return UI_STATUS_PLATFORM_ERROR;
    }
    metrics.lfMenuFont.lfHeight=-max(1,MulDiv(font_px,(int)dpi,96));
    bar->font=CreateFontIndirectW(&metrics.lfMenuFont);
    HDC dc=GetDC(w);
    ui_status_t status=UI_STATUS_PLATFORM_ERROR;
    if(dc && bar->font){
        HGDIOBJ old=SelectObject(dc,bar->font);
        if(old){
            for(int i=0;i<count;++i){
                status=bar_prepare_item(bar,i,dc,2*MulDiv(inset_px,(int)dpi,96),MulDiv(4,(int)dpi,96));
                if(status!=UI_STATUS_OK)break;
            }
            SelectObject(dc,old);
        }
    }
    if(dc)ReleaseDC(w,dc);
    if(status!=UI_STATUS_OK){bar_free(bar);return status;}
    if(!SetWindowSubclass(w,bar_proc,1,(DWORD_PTR)bar)){bar_free(bar);return UI_STATUS_PLATFORM_ERROR;}
    for(int i=0;i<count;++i){
        MENUITEMINFOW mi={sizeof(mi)};mi.fMask=MIIM_FTYPE;
        if(GetMenuItemInfoW(menu,(UINT)i,TRUE,&mi)){
            mi.fMask|=MIIM_DATA|MIIM_BITMAP;mi.hbmpItem=bar->items[i].size_bitmap;mi.fType|=MFT_OWNERDRAW;mi.dwItemData=(ULONG_PTR)&bar->items[i];
            if(SetMenuItemInfoW(menu,(UINT)i,TRUE,&mi))continue;
        }
        (void)ui_native_window_set_menu_layout(w,0,0,0);return UI_STATUS_PLATFORM_ERROR;
    }
    if(rgb>=0)return ui_native_window_set_menu_background(w,rgb);
    return DrawMenuBar(w)?UI_STATUS_OK:UI_STATUS_PLATFORM_ERROR;
}

/* A model update replaces the framework-owned HMENU. Carry forward the
 * caller's per-window metrics before the old menu is destroyed. */
ui_status_t ui_win32_replace_attached_menu(HWND w,HMENU menu)
{
    DWORD_PTR data=0;
    if(!GetWindowSubclass(w,bar_proc,1,&data))
        return SetMenu(w,menu)?UI_STATUS_OK:UI_STATUS_PLATFORM_ERROR;
    bar_layout *bar=(bar_layout *)data;
    uint32_t dpi=bar->dpi;int font=bar->font_px,inset=bar->inset_px;
    int32_t rgb=bar->background?bar->rgb:-1;
    HMENU old=GetMenu(w);
    ui_status_t status=ui_native_window_set_menu_layout(w,0,0,0);
    if(status!=UI_STATUS_OK)return status;
    status=SetMenu(w,menu)?UI_STATUS_OK:UI_STATUS_PLATFORM_ERROR;
    if(status==UI_STATUS_OK && GetMenuItemCount(menu)>0)
        status=ui_native_window_set_menu_layout(w,dpi,font,inset);
    if(status==UI_STATUS_OK && rgb>=0 && GetMenuItemCount(menu)>0)
        status=ui_native_window_set_menu_background(w,rgb);
    if(status!=UI_STATUS_OK){
        SetMenu(w,old);
        (void)ui_native_window_set_menu_layout(w,dpi,font,inset);
        if(rgb>=0)(void)ui_native_window_set_menu_background(w,rgb);
    }
    return status;
}
