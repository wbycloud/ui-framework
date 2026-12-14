/* Public layout/state regression; real visibility/SendInput is a separate probe. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_framework/components.h"
#include "ui_framework/theme.h"
#ifdef UI_EXPERIENCE_WEBVIEW2
#include "ui_framework/webview2.h"
#include <objbase.h>
#endif
static int failures;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"layout line%d: %s\n",__LINE__,#x);++failures;}}while(0)
static void pump(DWORD ms)
{ULONGLONG end=GetTickCount64()+ms;MSG m;do{while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(1);}while(GetTickCount64()<end);}
static ui_status_t present(ui_component_t *c,const char *id,ui_element_presentation_t *p)
{ULONGLONG end=GetTickCount64()+10000;ui_status_t s;do{s=ui_component_get_presentation(c,id,p);if(s!=UI_STATUS_PENDING)return s;pump(1);}while(GetTickCount64()<end);return s;}
static void field_click(HWND view,const ui_element_presentation_t *p,int dpi)
{
    LPARAM point=MAKELPARAM(MulDiv(p->clip.x+p->clip.width/2,dpi,96),MulDiv(p->clip.y+p->clip.height/2,dpi,96));
    SendMessageW(view,WM_LBUTTONDOWN,MK_LBUTTON,point);
    SendMessageW(view,WM_LBUTTONUP,0,point);
}
static void field_key(HWND view,WPARAM key)
{
    SendMessageW(view,WM_KEYDOWN,key,1);
    SendMessageW(view,WM_KEYUP,key,1);
}
/* Inspect the actual Light frame from the public capture API, in device pixels. */
static ui_pixel_buffer_t field_frame(ui_component_t *c,int dpi)
{
    ui_pixel_buffer_t b={0};b.size=sizeof(b);
    CHECK(ui_component_capture_rgba(c,440,350,(uint32_t)dpi,&b)==UI_STATUS_OK);
    b.capacity=b.stride*b.height;b.pixels=malloc(b.capacity);
    CHECK(b.pixels!=NULL);
    if(b.pixels)CHECK(ui_component_capture_rgba(c,440,350,(uint32_t)dpi,&b)==UI_STATUS_OK);
    return b;
}
static int frame_color(const ui_pixel_buffer_t *b,int x,int y)
{
    if(!b->pixels||x<0||y<0||(unsigned)x>=b->width||(unsigned)y>=b->height)return -1;
    const unsigned char *p=b->pixels+(size_t)y*b->stride+4*(size_t)x;
    return (int)p[0]*65536+(int)p[1]*256+p[2];
}
static void check_mark(ui_component_t *c,int dpi,int mixed,int fill)
{
    ui_element_presentation_t box={0};box.size=sizeof(box);
    CHECK(present(c,"check-box-backup",&box)==UI_STATUS_OK&&(box.clip.width==15||box.clip.width==13));
    ui_pixel_buffer_t b=field_frame(c,dpi);
    int rows=0,white=0,background=0,blended=0;
    for(int y=MulDiv(box.rect.y+2,dpi,96);y<MulDiv(box.rect.y+box.rect.height-2,dpi,96);++y){
        int lit=0;
        for(int x=MulDiv(box.rect.x+2,dpi,96);x<MulDiv(box.rect.x+box.rect.width-2,dpi,96);++x){
            int color=frame_color(&b,x,y);
            lit+=color==0xffffff;background+=color==fill;
            blended+=color>fill&&color<0xffffff;
        }
        rows+=lit>0;white+=lit;
    }
    CHECK(white>0&&background>0&&blended>0);
    printf("box=%d dpi=%d mixed=%d fill=%06x core=%d blended=%d rows=%d\n",box.rect.width,dpi,mixed,fill,white,blended,rows);
    CHECK(mixed?rows<=MulDiv(3,dpi,96):rows>=MulDiv(box.rect.height/3,dpi,96));
    free(b.pixels);
}
static void check_focus_band(ui_component_t *c,const ui_rect_t *rect,int dpi,int expected)
{
    ui_pixel_buffer_t b=field_frame(c,dpi);
    int bands=0,last=0,x=MulDiv(rect->x+rect->width/2,dpi,96);
    for(int y=MulDiv(rect->y,dpi,96);y<MulDiv(rect->y+6,dpi,96);++y){
        int ink=frame_color(&b,x,y)==0x466c9a;
        bands+=ink&&!last;last=ink;
    }
    CHECK(bands==expected);
    free(b.pixels);
}
static void field_controls(ui_host_t *host,int dpi)
{
    const char *options[]={"Auto","Use the document directory for each new workspace"};
    ui_field_desc_t fields[3]={0};
    const char *ids[]={"backup","mode","path"},*labels[]={"备份 / Backup","Mode","Document path"};
    ui_component_desc_t desc={0};ui_component_t *c=NULL;ui_dialog_layout_t layout={0};ui_cell_t value={0};
    ui_element_presentation_t p={0},button={0},arrow={0},caption={0};
    for(int i=0;i<3;++i){fields[i].size=sizeof(fields[i]);fields[i].id=ids[i];fields[i].title=labels[i];}
    fields[0].kind=UI_VALUE_BOOLEAN;fields[1].kind=UI_VALUE_ENUM;fields[2].kind=UI_VALUE_TEXT;
    fields[1].options=options;fields[1].option_count=2;
    desc.size=sizeof(desc);desc.id="controls";desc.title="Field controls";desc.kind=UI_COMPONENT_DIALOG;desc.fields=fields;desc.field_count=3;
    CHECK(ui_host_set_dpi(host,(uint32_t)dpi)==UI_STATUS_OK);
    CHECK(ui_component_register(host,&desc,&c)==UI_STATUS_OK);if(!c)return;
    layout.size=sizeof(layout);layout.preferred_width=440;layout.preferred_height=350;
    CHECK(ui_component_set_dialog_layout(c,&layout)==UI_STATUS_OK);
    CHECK(ui_component_set_field_placement(c,"backup",UI_FIELD_INLINE,100)==UI_STATUS_OK);
    CHECK(ui_component_set_field_placement(c,"mode",UI_FIELD_INLINE,104)==UI_STATUS_OK);
    CHECK(ui_component_set_field_placement(c,"path",UI_FIELD_STACKED,0)==UI_STATUS_OK);
    CHECK(ui_component_set_field_placement(c,"path",UI_FIELD_INLINE,-1)==UI_STATUS_INVALID_ARGUMENT);
    value.size=sizeof(value);value.kind=UI_VALUE_BOOLEAN;value.flags=UI_VALUE_MIXED;value.text="false";
    CHECK(ui_component_set_field(c,"backup",&value)==UI_STATUS_OK);
    value.kind=UI_VALUE_ENUM;value.flags=0;value.text=options[0];CHECK(ui_component_set_field(c,"mode",&value)==UI_STATUS_OK);
    value.kind=UI_VALUE_TEXT;value.text="C:/Documents/Project notes/Review drafts/Workspace settings.md";CHECK(ui_component_set_field(c,"path",&value)==UI_STATUS_OK);
    CHECK(ui_component_show_dialog(c)==UI_STATUS_OK);pump(20);
    HWND dialog=FindWindowW(L"UIFrameworkWebDialog3",L"Field controls");
    HWND view=dialog?FindWindowExW(dialog,NULL,L"UIFrameworkLightWeb",NULL):NULL;
    CHECK(view!=NULL);
    p.size=button.size=arrow.size=caption.size=sizeof(p);
    if(view){
        CHECK(ui_host_set_theme(host,UI_THEME_DARK)==UI_STATUS_OK);
        for(int dark=1;dark>=0;--dark){
            if(!dark)CHECK(ui_host_set_theme(host,UI_THEME_LIGHT)==UI_STATUS_OK);
            for(int disabled=0;disabled<=1;++disabled)for(int mixed=0;mixed<=1;++mixed){
                value.kind=UI_VALUE_BOOLEAN;value.flags=(disabled?UI_VALUE_DISABLED:0)|(mixed?UI_VALUE_MIXED:0);
                value.text="true";CHECK(ui_component_set_field(c,"backup",&value)==UI_STATUS_OK);
                check_mark(c,dpi,mixed,disabled?0xa5b4c5:dark?0x40618a:0x466c9a);
            }
        }
        value.kind=UI_VALUE_BOOLEAN;value.flags=UI_VALUE_MIXED;value.text="false";
        CHECK(ui_component_set_field(c,"backup",&value)==UI_STATUS_OK);
        CHECK(present(c,"label-backup",&p)==UI_STATUS_OK&&p.clip.width>0);
        CHECK(present(c,"choice-backup",&button)==UI_STATUS_OK&&button.rect.width==100&&button.rect.y==p.rect.y);
        check_mark(c,dpi,1,0x466c9a);
        field_click(view,&p,dpi);
        check_mark(c,dpi,0,0x466c9a);
        check_focus_band(c,&button.rect,dpi,0);
        CHECK(ui_component_get_field(c,"backup",&value)==UI_STATUS_OK&&!strcmp(value.text,"true")&&!(value.flags&UI_VALUE_MIXED));
        field_key(view,VK_SPACE);
        CHECK(ui_component_get_field(c,"backup",&value)==UI_STATUS_OK&&!strcmp(value.text,"false"));
        field_key(view,VK_TAB);
        CHECK(present(c,"choice-mode",&button)==UI_STATUS_OK&&button.focused&&button.rect.width==104);
        check_focus_band(c,&button.rect,dpi,1);
        CHECK(present(c,"arrow-mode",&arrow)==UI_STATUS_OK&&arrow.clip.width==arrow.rect.width&&arrow.rect.width>0);
        field_click(view,&arrow,dpi);field_key(view,VK_END);field_key(view,VK_RETURN);
        CHECK(ui_component_get_field(c,"mode",&value)==UI_STATUS_OK&&!strcmp(value.text,options[1]));
        CHECK(present(c,"arrow-mode",&p)==UI_STATUS_OK&&p.rect.x==arrow.rect.x);
        CHECK(present(c,"value-mode",&caption)==UI_STATUS_OK&&caption.rect.width>0&&caption.rect.x+caption.rect.width<=arrow.rect.x);
        CHECK(present(c,"label-path",&p)==UI_STATUS_OK&&present(c,"field-path",&button)==UI_STATUS_OK&&button.rect.width>300&&button.rect.y>=p.rect.y+p.rect.height);
        /* The unfocused long path must leave the actual right inset clean. */
        ui_pixel_buffer_t path_frame=field_frame(c,dpi);
        int right=button.rect.x+button.rect.width,mid=button.rect.y+button.rect.height/2;
        int stray=0,ink=0;
        for(int y=MulDiv(mid-7,dpi,96);y<MulDiv(mid+7,dpi,96);++y){
            for(int x=MulDiv(right-7,dpi,96);x<MulDiv(right-2,dpi,96);++x)
                stray+=frame_color(&path_frame,x,y)!=0xffffff;
            for(int x=MulDiv(button.rect.x+10,dpi,96);x<MulDiv(right-10,dpi,96);++x)
                ink+=frame_color(&path_frame,x,y)!=0xffffff;
        }
        CHECK(!stray&&ink>0);free(path_frame.pixels);
        field_click(view,&button,dpi);
        check_focus_band(c,&button.rect,dpi,1);
        value.kind=UI_VALUE_BOOLEAN;value.flags=UI_VALUE_DISABLED;value.text="false";CHECK(ui_component_set_field(c,"backup",&value)==UI_STATUS_OK);
        CHECK(present(c,"label-backup",&p)==UI_STATUS_OK);field_click(view,&p,dpi);
        CHECK(ui_component_get_field(c,"backup",&value)==UI_STATUS_OK&&!strcmp(value.text,"false"));
        ui_density_t density;
        CHECK(ui_host_get_density(host,&density)==UI_STATUS_OK&&density==UI_DENSITY_COMPACT);
        CHECK(ui_host_set_density(host,UI_DENSITY_FOLLOW_HOST)==UI_STATUS_INVALID_ARGUMENT);
        CHECK(ui_host_set_density(host,UI_DENSITY_COMFORTABLE)==UI_STATUS_OK);
        CHECK(present(c,"field-path",&button)==UI_STATUS_OK&&button.rect.height==28);
        CHECK(ui_component_set_density(c,UI_DENSITY_FOLLOW_HOST)==UI_STATUS_OK);
        CHECK(present(c,"field-path",&button)==UI_STATUS_OK&&button.rect.height==32);
        CHECK(present(c,"choice-mode",&p)==UI_STATUS_OK&&p.rect.height==32&&p.rect.width==104);
        CHECK(present(c,"arrow-mode",&arrow)==UI_STATUS_OK&&arrow.clip.width==arrow.rect.width);
        field_click(view,&arrow,dpi);field_key(view,VK_HOME);field_key(view,VK_RETURN);
        CHECK(ui_component_get_field(c,"mode",&value)==UI_STATUS_OK&&!strcmp(value.text,options[0]));
        CHECK(ui_host_set_density(host,UI_DENSITY_COMPACT)==UI_STATUS_OK);
        CHECK(present(c,"choice-mode",&p)==UI_STATUS_OK&&p.rect.height==28);
        CHECK(ui_component_set_density(c,(ui_density_t)99)==UI_STATUS_INVALID_ARGUMENT);
        CHECK(ui_component_set_density(c,UI_DENSITY_COMFORTABLE)==UI_STATUS_OK);
        CHECK(ui_host_set_density(host,UI_DENSITY_COMFORTABLE)==UI_STATUS_OK);
        CHECK(ui_host_set_density(host,UI_DENSITY_COMPACT)==UI_STATUS_OK);
        CHECK(present(c,"choice-mode",&p)==UI_STATUS_OK&&p.rect.height==32);
    }
    printf("Field controls: dpi=%d arrow=%d value-width=%d path-width=%d failures=%d\n",dpi,arrow.rect.x,caption.rect.width,button.rect.width,failures);
    CHECK(ui_component_close_dialog(c)==UI_STATUS_OK);CHECK(ui_component_unregister(c)==UI_STATUS_OK);
}
int main(int argc,char **argv)
{
    ui_host_config_t hc={0};ui_host_t *host;ui_web_backend_t *backend=NULL;HWND root;int runtime=argc>1&&!strcmp(argv[1],"--webview2");char text[4096];size_t used=0;
    CHECK(ui_framework_initialize()==UI_STATUS_OK);root=CreateWindowW(L"STATIC",L"Public layout regression",WS_OVERLAPPEDWINDOW,50,50,800,600,NULL,NULL,NULL,NULL);ShowWindow(root,SW_SHOW);
#ifdef UI_EXPERIENCE_WEBVIEW2
    if(runtime){ui_webview2_backend_config_t config={0};ui_status_t status;CHECK(SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED)));config.size=sizeof(config);config.framework_components=1;backend=ui_webview2_backend_create(&config,&status);CHECK(backend&&status==UI_STATUS_OK);if(!backend)return 1;}
#else
    if(runtime)return 2;
#endif
    hc.size=sizeof(hc);hc.api_version=UI_FRAMEWORK_API_VERSION;hc.native_parent=root;host=ui_host_create(&hc);CHECK(host);if(!host)return 1;
    for(int i=1;i<=40;++i)used+=snprintf(text+used,sizeof(text)-used,"LINE %02d abcdefghijklmnopqrstuvwxyz long readable data\r\n",i);snprintf(text+used,sizeof(text)-used,"FINAL LINE 41: COMPLETE END MARKER");
    for(int dpi=96;dpi<=192;dpi+=48)for(int count=1;count<=3;count+=2)for(int width=260;width<=600;width+=340){
        ui_component_t *c;ui_component_desc_t desc={0};ui_field_desc_t fields[3]={0};ui_cell_t value={0},read={0};ui_dialog_layout_t layout={0},got={0};ui_field_layout_t field={0};ui_element_presentation_t p={0};ui_input_event_t event={0};RECT client;HWND dialog;
        CHECK(ui_host_set_dpi(host,(uint32_t)dpi)==UI_STATUS_OK);for(int i=0;i<count;++i){fields[i].size=sizeof(fields[i]);fields[i].id=i==0?"text":i==1?"other":"last";fields[i].title=i==0?"Read-only multiline":"A long field title in a narrow dialog";fields[i].help=count>1?"Long explanation remains independently scrollable and focusable; abcdefghijklmnopqrstuvwxyz abcdefghijklmnopqrstuvwxyz":"";fields[i].kind=UI_VALUE_TEXT;fields[i].flags=i==0?UI_VALUE_MULTILINE|UI_VALUE_READONLY:0;}
        desc.size=sizeof(desc);desc.id="layout";desc.title="Public layout";desc.kind=UI_COMPONENT_DIALOG;desc.fields=fields;desc.field_count=(size_t)count;desc.web_backend=backend;CHECK(ui_component_register(host,&desc,&c)==UI_STATUS_OK);
        value.size=sizeof(value);value.kind=UI_VALUE_TEXT;value.flags=UI_VALUE_READONLY|UI_VALUE_MULTILINE;value.text=text;CHECK(ui_component_set_field(c,"text",&value)==UI_STATUS_OK);CHECK(ui_component_set_error(c,"text",count>1?"Error text remains focusable":"")==UI_STATUS_OK);
        layout.size=sizeof(layout);layout.preferred_width=width;layout.min_width=240;layout.min_height=120;layout.max_width=640;layout.max_height=240;CHECK(ui_component_set_dialog_layout(c,&layout)==UI_STATUS_OK);got.size=sizeof(got);CHECK(ui_component_get_dialog_layout(c,&got)==UI_STATUS_OK);CHECK(got.preferred_width==width&&got.preferred_height>=120&&got.preferred_height<=240);
        layout.min_width=159;CHECK(ui_component_set_dialog_layout(c,&layout)==UI_STATUS_INVALID_ARGUMENT);layout.min_width=240;layout.min_height=119;CHECK(ui_component_set_dialog_layout(c,&layout)==UI_STATUS_INVALID_ARGUMENT);layout.min_height=120;
        layout.max_width=100;CHECK(ui_component_set_dialog_layout(c,&layout)==UI_STATUS_INVALID_ARGUMENT);CHECK(ui_component_get_dialog_layout(c,&got)==UI_STATUS_OK&&got.max_width==640);layout.max_width=640;
        field.size=sizeof(field);field.id="text";field.visible_rows=6;CHECK(ui_component_set_field_layout(c,&field)==UI_STATUS_OK);field.visible_rows=101;CHECK(ui_component_set_field_layout(c,&field)==UI_STATUS_INVALID_ARGUMENT);field.visible_rows=6;field.height=28;CHECK(ui_component_set_field_layout(c,&field)==UI_STATUS_INVALID_ARGUMENT);field.height=0;CHECK(ui_component_show_dialog(c)==UI_STATUS_OK);pump(runtime?180:20);dialog=FindWindowW(L"UIFrameworkWebDialog3",L"Public layout");CHECK(dialog!=NULL);GetClientRect(dialog,&client);printf("CASE runtime=%d dpi=%d fields=%d client=%ld,%ld\n",runtime,dpi,count,client.right,client.bottom);CHECK(abs(client.right-MulDiv(width,dpi,96))<=1);
        p.size=sizeof(p);CHECK(present(c,"field-text",&p)==UI_STATUS_OK);CHECK(p.rect.height==136);CHECK(present(c,"submit",&p)==UI_STATUS_OK&&p.visible&&p.clip.height>0);CHECK(present(c,"cancel",&p)==UI_STATUS_OK&&p.visible&&p.clip.height>0);
        field.visible_rows=0;field.height=42;CHECK(ui_component_set_field_layout(c,&field)==UI_STATUS_OK);CHECK(present(c,"field-text",&p)==UI_STATUS_OK&&p.rect.height==42);event.size=sizeof(event);event.kind=UI_INPUT_TEXT;event.text_utf8="MUST NOT CHANGE READONLY";(void)ui_component_dispatch_input(c,&event);read.size=sizeof(read);CHECK(ui_component_get_field(c,"text",&read)==UI_STATUS_OK&&!strcmp(read.text,text));
        value.text="UPDATED FIRST\nUPDATED LAST: FULL CONTENT";CHECK(ui_component_set_field(c,"text",&value)==UI_STATUS_OK);CHECK(ui_component_get_field(c,"text",&read)==UI_STATUS_OK&&!strcmp(read.text,value.text));CHECK(ui_component_close_dialog(c)==UI_STATUS_OK);CHECK(IsWindowEnabled(root));CHECK(ui_component_show_dialog(c)==UI_STATUS_OK);CHECK(ui_component_get_field(c,"text",&read)==UI_STATUS_OK&&!strcmp(read.text,value.text));CHECK(ui_component_close_dialog(c)==UI_STATUS_OK);CHECK(ui_component_unregister(c)==UI_STATUS_OK);
    }
    if(!runtime){field_controls(host,96);field_controls(host,120);field_controls(host,144);field_controls(host,192);}
    if(!runtime){ui_host_config_t off={0};ui_host_t *owner;ui_component_desc_t desc={0};ui_component_t *c;ui_dialog_layout_t layout={0};ui_element_presentation_t area={0};int initial_width;
        off.size=sizeof(off);off.api_version=UI_FRAMEWORK_API_VERSION;owner=ui_host_create(&off);CHECK(owner);desc.size=sizeof(desc);desc.id="off.dialog";desc.title="Offscreen layout";desc.kind=UI_COMPONENT_DIALOG;CHECK(ui_component_register(owner,&desc,&c)==UI_STATUS_OK);CHECK(ui_component_mount_offscreen(c,240,180,96)==UI_STATUS_OK);
        layout.size=sizeof(layout);layout.preferred_width=300;layout.preferred_height=150;layout.min_width=240;layout.min_height=120;layout.max_width=400;layout.max_height=200;CHECK(ui_component_set_dialog_layout(c,&layout)==UI_STATUS_OK);CHECK(ui_component_show_dialog(c)==UI_STATUS_OK);area.size=sizeof(area);CHECK(ui_component_get_presentation(c,"controls",&area)==UI_STATUS_OK&&area.visible);initial_width=area.rect.width;
        layout.preferred_width=360;layout.preferred_height=160;CHECK(ui_component_set_dialog_layout(c,&layout)==UI_STATUS_OK);CHECK(ui_component_get_presentation(c,"controls",&area)==UI_STATUS_OK&&area.rect.width==initial_width+60);CHECK(ui_component_close_dialog(c)==UI_STATUS_OK);ui_host_destroy(owner);
    }
    ui_host_destroy(host);
#ifdef UI_EXPERIENCE_WEBVIEW2
    if(backend){pump(100);ui_webview2_backend_destroy(backend);CoUninitialize();}
#endif
    DestroyWindow(root);printf("Public layout: runtime=%d failures=%d. State checks only.\n",runtime,failures);return failures?1:0;
}
