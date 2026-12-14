/* Complete framework-owned application: reuse the integration scene and its
 * worker/GL lifecycle; only storage and its semantic commands are added here. */
#include <stdint.h>

/* Synthetic series, keyed by the item id. The worker owns these pixels until
 * post_thumbnail copies them. Leave the surround transparent in both themes. */
static void series_thumbnail(uint64_t item,uint8_t *rgba)
{
    const uint8_t colors[][3]={{92,131,173},{147,175,205},{255,128,0}};
    for(unsigned bar=0;bar<3;bar++){
        unsigned top=bar==2?9:4+(unsigned)((item*(bar+3)+bar)%10);
        for(unsigned y=top;y<20;y++)for(unsigned x=0;x<5;x++){
            uint8_t *p=rgba+4*(24*y+2+bar*7+x);
            for(unsigned c=0;c<3;c++)p[c]=colors[bar][c];
            p[3]=y==top&&(x==0||x==4)?64:255;
        }
    }
}

#define UI_FIXTURE_EMBEDDED 1
#define UI_FIXTURE_P2 1
#include "../../tests/api7_fixture.c"
#include "ui_framework/language.h"
#include "ui_framework/theme.h"
#include "../p2_support.h"
#include <math.h>
#define STATE_LIMIT 70000u
#define STATE_HEADER 32u
typedef struct state_cell {uint64_t id;char column[12],text[4097];} state_cell_t;
typedef struct state_form state_form_t;
typedef struct state_app {
    fixture_t *scene;
    ui_image_id_t theme_icon;
    char series[2][20][12];
    HANDLE profile_lock;
    wchar_t path[4096];
    unsigned char profile;
    wchar_t language_path[4096];
    ui_status_t language_load;
    p2_app_t capabilities;uint64_t revision,view_revision,settings_revision;
    char name[4097],mode[16],color[16];state_cell_t cells[64];size_t cell_count;
    uint64_t selected[512],selection_anchor;size_t selected_count;char sort[12];int direction;
    state_form_t *forms;HANDLE io;int io_kind,io_changed,close_posted;
    unsigned char *io_data;size_t io_bytes;ui_status_t io_status,last_io_status;char io_language[8];

} state_app_t;
static uint32_t read32(const unsigned char *p)
{return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void write32(unsigned char *p,uint32_t v)
{for(unsigned i=0;i<4;++i)p[i]=(unsigned char)(v>>(i*8));}
static uint32_t checksum(const unsigned char *p,size_t bytes)
{uint32_t v=2166136261u;for(size_t i=0;i<bytes;++i)if(i<20||i>=24){v^=p[i];v*=16777619u;}return v;}
#include "language.inc"
static ui_status_t snapshot(state_app_t *s,unsigned char **out,size_t *bytes)
{
    size_t columns=0,layout_bytes=0;ui_status_t status;ui_shell_t *shell=ui_host_get_shell(s->scene->context.host);unsigned char *p;
    *out=NULL;status=ui_component_save_columns(s->scene->table,NULL,0,&columns);if(status!=UI_STATUS_OK)return status;
    status=ui_shell_save_layout(shell,NULL,0,&layout_bytes);if(status!=UI_STATUS_OK)return status;
    if(columns>2640||layout_bytes>65536||STATE_HEADER+columns+layout_bytes>STATE_LIMIT)return UI_STATUS_LIMIT_EXCEEDED;
    *bytes=STATE_HEADER+columns+layout_bytes;p=calloc(1,*bytes);if(!p)return UI_STATUS_OUT_OF_MEMORY;
    memcpy(p,"UST1",4);write32(p+4,1);write32(p+8,(uint32_t)columns);write32(p+12,(uint32_t)layout_bytes);p[16]=s->profile;
    status=ui_component_save_columns(s->scene->table,p+STATE_HEADER,columns,&columns);
    if(status==UI_STATUS_OK)status=ui_shell_save_layout(shell,p+STATE_HEADER+columns,layout_bytes,&layout_bytes);
    if(status!=UI_STATUS_OK){free(p);return status;}write32(p+20,checksum(p,*bytes));*out=p;return UI_STATUS_OK;
}
static ui_status_t apply_snapshot(state_app_t *s,const unsigned char *p,size_t bytes)
{
    unsigned char *prior=NULL;size_t prior_bytes=0;uint32_t columns,layout_bytes;ui_status_t status,rollback;
    ui_shell_t *shell=ui_host_get_shell(s->scene->context.host);
    if(bytes<STATE_HEADER||bytes>STATE_LIMIT||memcmp(p,"UST1",4))return UI_STATUS_INVALID_ARGUMENT;
    if(read32(p+4)!=1)return UI_STATUS_UNSUPPORTED;
    columns=read32(p+8);layout_bytes=read32(p+12);
    if(columns<80||columns>2640||layout_bytes<80||layout_bytes>65536||bytes!=STATE_HEADER+(size_t)columns+layout_bytes||p[16]!=s->profile||p[17]||p[18]||p[19]||read32(p+24)||read32(p+28)||checksum(p,bytes)!=read32(p+20))return UI_STATUS_INVALID_ARGUMENT;
    status=snapshot(s,&prior,&prior_bytes);if(status!=UI_STATUS_OK)return status;
    /* UI thread, no message pump between apply and rollback. Each framework
     * restore validates its whole payload. Keep both final states atomic. */
    status=ui_component_restore_columns(s->scene->table,p+STATE_HEADER,columns);
    if(status==UI_STATUS_OK)status=ui_shell_restore_layout(shell,p+STATE_HEADER+columns,layout_bytes);
    if(status!=UI_STATUS_OK){rollback=ui_component_restore_columns(s->scene->table,prior+STATE_HEADER,read32(prior+8));
        if(rollback==UI_STATUS_OK)rollback=ui_shell_restore_layout(shell,prior+STATE_HEADER+read32(prior+8),read32(prior+12));
        if(rollback!=UI_STATUS_OK)status=rollback;}
    free(prior);return status;
}
static void report(state_app_t *s,const char *operation,ui_status_t status,ui_status_t language_status)
{char text[224];if(status==UI_STATUS_OK)snprintf(text,sizeof(text),app_text(s,"State %s: profile %c","状态%s：档案 %c"),app_text(s,operation,!strcmp(operation,"saved")?"已保存":!strcmp(operation,"loaded")?"已恢复":"已重置"),s->profile);
 else if(status==UI_STATUS_NOT_FOUND)snprintf(text,sizeof(text),app_text(s,"No user state: profile %c; current state retained","没有用户状态：档案 %c；保留当前状态"),s->profile);
 else snprintf(text,sizeof(text),app_text(s,"State rejected: profile %c, status %d","状态被拒绝：档案 %c，状态码 %d"),s->profile,status);
 if(language_status!=UI_STATUS_OK&&language_status!=UI_STATUS_NOT_FOUND){size_t length=strlen(text);
    snprintf(text+length,sizeof(text)-length,app_text(s,". Language preference rejected: status %d","。语言偏好被拒绝，状态码 %d"),language_status);}
 (void)ui_component_set_text(s->scene->status,text);}
/* Caller-owned icon: the host supplies semantic foreground, the application
   keeps the image ID and refreshes its pixels without re-registering menus. */
static void theme_changed(ui_host_t *host,const ui_theme_info_t *theme,void *data)
{
    state_app_t *s=data;unsigned char pixels[16*16*4]={0};ui_rgba_desc_t image={0};uint32_t color=theme->icon_rgba;
    for(int y=3;y<13;++y)for(int x=3;x<13;++x)if(x==y||x==y+1||x==15-y){size_t at=((size_t)y*16+(size_t)x)*4;pixels[at]=(unsigned char)(color>>24);pixels[at+1]=(unsigned char)(color>>16);pixels[at+2]=(unsigned char)(color>>8);pixels[at+3]=255;}
    image.size=sizeof(image);image.width=image.height=16;image.stride=64;image.bytes=sizeof(pixels);image.pixels=pixels;
    if(s->theme_icon)(void)ui_image_update(host,s->theme_icon,&image);else (void)ui_image_create(host,&image,&s->theme_icon);
}
static ui_status_t acquire_profile(state_app_t *s)
{
    wchar_t root[4000],lock_path[4096],explicit_profile[8];DWORD n=GetEnvironmentVariableW(L"UI_STATE_EXAMPLE_HOME",root,4000),selected=GetEnvironmentVariableW(L"UI_STATE_EXAMPLE_PROFILE",explicit_profile,8);
    if(n>=4000||selected>=8||(selected&&(selected!=1||(explicit_profile[0]!=L'A'&&explicit_profile[0]!=L'B'))))return UI_STATUS_INVALID_ARGUMENT;
    if(!n){n=GetEnvironmentVariableW(L"LOCALAPPDATA",root,4000);if(!n||n>=3900)return UI_STATUS_INVALID_ARGUMENT;wcscat_s(root,4000,L"\\UiFrameworkStateExample");}
    if(!CreateDirectoryW(root,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return UI_STATUS_PLATFORM_ERROR;
    for(unsigned char profile='A';profile<='B';++profile){if(selected&&explicit_profile[0]!=profile)continue;
        if(_snwprintf_s(lock_path,4096,_TRUNCATE,L"%s\\profile-%c.lock",root,profile)<0)return UI_STATUS_INVALID_ARGUMENT;
        s->profile_lock=CreateFileW(lock_path,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
        if(s->profile_lock!=INVALID_HANDLE_VALUE){s->profile=profile;return _snwprintf_s(s->path,4096,_TRUNCATE,L"%s\\profile-%c.ust",root,profile)<0?UI_STATUS_INVALID_ARGUMENT:UI_STATUS_OK;}
        if(GetLastError()!=ERROR_SHARING_VIOLATION)return UI_STATUS_PLATFORM_ERROR;
    }return UI_STATUS_ALREADY_EXISTS;
}
static ui_status_t schema_variant(fixture_t *scene)
{
    char variant[32];ui_column_desc_t columns[64]={0};ui_component_desc_t d={0};ui_status_t status;DWORD length=GetEnvironmentVariableA("UI_STATE_EXAMPLE_SCHEMA",variant,sizeof(variant));
    if(!length)return UI_STATUS_OK;if(length>=sizeof(variant))return UI_STATUS_INVALID_ARGUMENT;
    if(strcmp(variant,"reorder")&&strcmp(variant,"evolve"))return UI_STATUS_INVALID_ARGUMENT;
    columns[0]=(ui_column_desc_t){sizeof(columns[0]),"name","Name",UI_VALUE_TEXT,200};columns[1]=(ui_column_desc_t){sizeof(columns[1]),"value","Value",UI_VALUE_NUMBER,120};
    if(!strcmp(variant,"evolve"))strcpy_s(scene->column_ids[63],12,"added");
    for(size_t i=2;i<64;++i){columns[i].size=sizeof(columns[i]);columns[i].id=columns[i].title=scene->column_ids[i];columns[i].kind=UI_VALUE_TEXT;columns[i].width=180;}
    if(!strcmp(variant,"reorder")){ui_column_desc_t swap=columns[0];columns[0]=columns[1];columns[1]=swap;}
    status=ui_component_unregister(scene->table);scene->table=NULL;if(status!=UI_STATUS_OK)return status;
    d.size=sizeof(d);d.id="table";d.title="Complete 100000 row source";d.kind=UI_COMPONENT_TABLE;d.columns=columns;d.column_count=64;d.source=source;d.user_data=scene;d.commands.select="test.select";d.commands.edit="test.edit";d.sort_command="test.sort";d.selection_flags=UI_SELECTION_MULTIPLE;
    return ui_component_register(scene->context.host,&d,&scene->table);
}
#include "capabilities.inc"
static ui_status_t UI_APP_CALL state_create(const ui_app_context_t *context,void **out,ui_assistant_config_t *assistant)
{
    state_app_t *s=calloc(1,sizeof(*s));ui_status_t status;void *scene=NULL;const char *ids[]={"state.save","state.load","state.reset-column","state.reset","state.title","state.theme-system"},*titles[]={"Save interface state","Reload interface state","Reset Name width","Reset widths and layout","Use draft as tab title","Follow system theme"};
    if(!s)return UI_STATUS_OUT_OF_MEMORY;*out=s;status=acquire_profile(s);if(status!=UI_STATUS_OK)return status;
    for(unsigned i=0;i<20;i++){
        snprintf(s->series[0][i],12,"%c-%02u",'A'+i/5,i%5+1);
        snprintf(s->series[1][i],12,"%c-%02u.1",'A'+i/5,i%5+1);
    }
    status=prepare_language(s,context->host);if(status!=UI_STATUS_OK)return status;
    status=create(context,&scene,assistant);s->scene=scene;if(status!=UI_STATUS_OK)return status;s->scene->application_data=s;s->scene->adapt_rows=state_rows;status=schema_variant(s->scene);if(status!=UI_STATUS_OK)return status;
    ui_component_t *panes[]={s->scene->table,s->scene->tree,s->scene->form,s->scene->dialog};
    for(size_t i=0;i<sizeof(panes)/sizeof(panes[0]);++i){
        status=ui_component_set_density(panes[i],UI_DENSITY_FOLLOW_HOST);
        if(status!=UI_STATUS_OK)return status;
    }
    {ui_dialog_layout_t layout={0};layout.size=sizeof(layout);layout.preferred_width=440;layout.min_width=240;layout.min_height=120;
        status=ui_component_set_dialog_layout(s->scene->dialog,&layout);if(status!=UI_STATUS_OK)return status;}
    {ui_theme_info_t theme={0};theme.size=sizeof(theme);status=ui_host_get_theme(context->host,&theme);if(status!=UI_STATUS_OK)return status;theme_changed(context->host,&theme,s);if(!s->theme_icon)return UI_STATUS_OUT_OF_MEMORY;}
    status=state_capabilities(s,context);if(status!=UI_STATUS_OK)return status;
    for(size_t i=0;i<6;++i){ui_menu_item_desc_t item={0};
        item.size=sizeof(item);item.id=ids[i];item.menu_path="State";item.title=titles[i];item.command_id=ids[i];item.order=(int)i;if(i==4)item.image_id=s->theme_icon;status=ui_host_register_menu_item(context->host,&item);if(status!=UI_STATUS_OK)return status;
        status=p2_bind_menu(&s->capabilities,ids[i],ids[i],i==4?state_title_params:NULL);if(status!=UI_STATUS_OK)return status;
    }
    {ui_menu_item_desc_t item={0};item.size=sizeof(item);item.id="state.properties";item.menu_path="State";
        item.title="Edit properties...";item.command_id="test.modal";item.order=6;
        status=ui_host_register_menu_item(context->host,&item);if(status!=UI_STATUS_OK)return status;}
    status=p2_bind_menu(&s->capabilities,"state.properties","test.modal",NULL);if(status!=UI_STATUS_OK)return status;
    status=register_language(s);if(status!=UI_STATUS_OK)return status;
    status=ui_host_set_language_callback(context->host,language_changed,s);return status==UI_STATUS_OK?ui_host_set_theme_callback(context->host,theme_changed,s):status;
}
static ui_status_t UI_APP_CALL state_mount(void *data,const ui_app_context_t *context)
{
    state_app_t *s=data;ui_status_t status=mount(s->scene,context);if(status)return status;
    status=p2_mount(&s->capabilities,context);if(status)return status;status=state_bindings(s);if(status)return status;
    s->scene->stop=CreateEventW(NULL,TRUE,FALSE,NULL);if(!s->scene->stop)return UI_STATUS_PLATFORM_ERROR;
    s->scene->worker=CreateThread(NULL,0,thumbnails,s->scene,0,NULL);if(!s->scene->worker)return UI_STATUS_PLATFORM_ERROR;
    /* No fallible mount operations after starting application workers. */
    (void)state_io_start(s,4);return UI_STATUS_OK;
}
static void UI_APP_CALL state_active(void *data,int enabled){state_app_t *s=data;active(s->scene,enabled);}
static ui_app_close_decision_t UI_APP_CALL state_close(void *data,ui_app_close_reason_t reason){state_app_t *s=data;s->capabilities.closing=1;if(s->scene->stop)SetEvent(s->scene->stop);(void)reason;return (s->io||(s->scene->worker&&WaitForSingleObject(s->scene->worker,0)!=WAIT_OBJECT_0))?UI_APP_CLOSE_WAIT:UI_APP_CLOSE_ALLOW;}
static void UI_APP_CALL state_unmount(void *data){state_app_t *s=data;(void)ui_host_set_language_callback(s->scene->context.host,NULL,NULL);(void)ui_host_set_theme_callback(s->scene->context.host,NULL,NULL);if(s->theme_icon){(void)ui_image_release(s->scene->context.host,s->theme_icon);s->theme_icon=0;}unmount(s->scene);}
static void UI_APP_CALL state_destroy(void *data)
{state_app_t *s=data;p2_dispose(&s->capabilities);free(s->forms);free(s->io_data);if(s->scene)destroy(s->scene);if(s->profile_lock&&s->profile_lock!=INVALID_HANDLE_VALUE)CloseHandle(s->profile_lock);free(s);}
UI_APP_EXPORT const ui_app_descriptor_t *UI_APP_CALL ui_app_query_v1(void)
{static const ui_app_descriptor_t d={sizeof(d),1,UI_FRAMEWORK_API_VERSION,state_create,state_mount,state_active,state_close,state_unmount,state_destroy,shutdown_module};return &d;}
