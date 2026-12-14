/* One public SDK package, two views. The reader has no edit registration. */
#include "ui_framework/application.h"
#include "ui_framework/shell.h"
#include "ui_framework/light_web.h"
#include "ui_framework/theme.h"
#include "ui_framework/ai_operation.h"
#include "../p2_support.h"

typedef struct swatch { const char *id,*title;unsigned rgb[5]; } swatch_t;
static const swatch_t palettes[]={
    {"tide","海潮",{0x173F52,0x326978,0x68A49E,0xADD2C6,0xF0E7D3}},
    {"dawn","朝霞",{0x56364F,0xB45766,0xE78A6C,0xF6BB8A,0xFDE9CD}},
    {"dusk","暮色",{0x2F3157,0x555D91,0x8C89BC,0xCBB5D8,0xF6E0DD}}
};
enum { STRIPE=64, HEIGHT=128, WIDTH=STRIPE*5 };
typedef struct card_state { uint64_t revision;const swatch_t *current; } card_state_t;
typedef struct card {
    p2_app_t app;
    card_state_t state;
    int reader;
    ui_web_backend_t *backend;
    ui_web_view_t *view;
    unsigned char frame[WIDTH*HEIGHT*4];
} card_t;

static const char input[]=
    "{\"type\":\"object\",\"properties\":{\"scheme\":{\"type\":\"string\",\"enum\":[\"tide\",\"dawn\",\"dusk\"]}},"
    "\"required\":[\"scheme\"],\"additionalProperties\":false}";
static const char output[]=
    "{\"type\":\"object\",\"properties\":{\"scheme\":{\"type\":\"string\"},\"revision\":{\"type\":\"string\"}},"
    "\"required\":[\"scheme\",\"revision\"],\"additionalProperties\":false}";
static const p2_spec_t caps[]={
    {"colors.read","查看色卡 (tide 海潮 / dawn 朝霞 / dusk 暮色)","read",p2_empty_schema,output,"document",0},
    {"colors.apply","设置整张色卡 (tide 海潮 / dawn 朝霞 / dusk 暮色)","write",input,output,"document",0},
    {"colors.replace","整张替换已采用的色卡","write",input,output,"document",0}
};
#define CARD "{\"version\":1,\"id\":\"colors.card\",\"title\":\"当前色卡\",\"resource\":\"colors.sheet\"," \
             "\"observe\":{\"capability\":\"colors.read\",\"fields\":"
static const char reader_spec[]=CARD "[\"scheme\",\"revision\"]},\"actions\":[],\"max_actions\":0}";
static const char editor_spec[]=CARD "{\"scheme\":\"value\"}},"
    "\"actions\":[{\"capability\":\"colors.apply\",\"identity\":[],\"sources\":{}},"
    "{\"capability\":\"colors.replace\",\"identity\":[],\"sources\":{}}],"
    "\"adopted_revision_action\":\"colors.replace\",\"max_actions\":1}";
#undef CARD

static ui_status_t revision(void *data,unsigned index,char out[128])
{
    const card_t *card=data;(void)index;
    snprintf(out,128,"card-%llu",(unsigned long long)card->state.revision);
    return UI_STATUS_OK;
}

static const swatch_t *lookup(yyjson_val *params)
{
    for(size_t i=0;i<_countof(palettes);++i)
        if(yyjson_equals_str(yyjson_obj_get(params,"scheme"),palettes[i].id))return &palettes[i];
    return NULL;
}

static ui_status_t describe(void *data,unsigned index,yyjson_mut_doc *d,yyjson_mut_val *o)
{
    card_t *card=data;char version[128];revision(data,index,version);
    return yyjson_mut_obj_add_str(d,o,"scheme",card->state.current->id)&&
        yyjson_mut_obj_add_strcpy(d,o,"revision",version)?UI_STATUS_OK:UI_STATUS_OUT_OF_MEMORY;
}

static ui_status_t run(void *data,const char *id,yyjson_val *params,yyjson_mut_doc *d,yyjson_mut_val *o,uint64_t call)
{
    card_t *card=data;(void)call;
    if(strcmp(id,"colors.read")){
        const swatch_t *next=lookup(params);
        if(!next||card->reader||!card->app.staging||card->state.revision==UINT64_MAX||
           (strcmp(id,"colors.apply")&&strcmp(id,"colors.replace")))return UI_STATUS_VALIDATION_FAILED;
        card->state.current=next;++card->state.revision;
    }
    return describe(data,0,d,o);
}

static ui_status_t capture(void *data,void **out,size_t *bytes)
{
    const card_t *card=data;*bytes=sizeof(card->state);*out=malloc(*bytes);
    if(!*out)return UI_STATUS_OUT_OF_MEMORY;
    /* The swatch is immutable module data. Snapshots live only in this instance. */
    memcpy(*out,&card->state,*bytes);return UI_STATUS_OK;
}
static ui_status_t restore(void *data,const void *snapshot,size_t bytes,int publish)
{
    card_t *card=data;uint64_t prior=card->state.revision;
    if(!snapshot||bytes!=sizeof(card->state))return UI_STATUS_INVALID_ARGUMENT;
    if(publish&&prior==UINT64_MAX)return UI_STATUS_LIMIT_EXCEEDED;
    memcpy(&card->state,snapshot,bytes);
    if(publish)card->state.revision=prior+1;
    return UI_STATUS_OK;
}

/* A preview borrows the same color table as publish(). It never changes state. */
static ui_status_t preview(const ui_ai_operation_preview_request_t *r,ui_rgba_desc_t *image,void *data)
{
    card_t *card=data;char version[128];revision(data,0,version);
    if(card->reader||r->version!=1||!r->generation||strcmp(version,r->target->expected_revision)||
       (strcmp(r->capability_id,"colors.apply")&&strcmp(r->capability_id,"colors.replace")))
        return UI_STATUS_VALIDATION_FAILED;
    yyjson_doc *d=yyjson_read(r->parameters_json,strlen(r->parameters_json),0);
    const swatch_t *p=lookup(yyjson_doc_get_root(d));yyjson_doc_free(d);
    if(!p)return UI_STATUS_VALIDATION_FAILED;
    for(int y=0;y<HEIGHT;++y)for(int x=0;x<WIDTH;++x){
        unsigned rgb=p->rgb[x/STRIPE];
        unsigned char *rgba=card->frame+4*(y*WIDTH+x);
        rgba[0]=(unsigned char)(rgb>>16);rgba[1]=(unsigned char)(rgb>>8);rgba[2]=(unsigned char)rgb;rgba[3]=255;
    }
    *image=(ui_rgba_desc_t){sizeof(*image),WIDTH,HEIGHT,WIDTH*4,sizeof(card->frame),card->frame};
    return UI_STATUS_OK;
}

static ui_status_t publish(void *data)
{
    card_t *card=data;if(!card->view)return UI_STATUS_OK;
    ui_theme_info_t t={0};t.size=sizeof(t);
    ui_status_t status=ui_host_get_theme(card->app.context.host,&t);
    if(status)return status;
    const swatch_t *p=card->state.current;char json[320];
    /* Only the fixed strings and colors in palettes[] are formatted here. */
    snprintf(json,sizeof(json),"{\"reader\":%d,\"dark\":%d,\"revision\":%llu,\"title\":\"%s\",\"colors\":"
        "[\"#%06X\",\"#%06X\",\"#%06X\",\"#%06X\",\"#%06X\"]}",card->reader,t.effective==UI_THEME_DARK,
        (unsigned long long)card->state.revision,p->title,p->rgb[0],p->rgb[1],p->rgb[2],p->rgb[3],p->rgb[4]);
    return ui_web_view_post_json(card->view,json);
}
static void changed(ui_host_t *host,const ui_theme_info_t *theme,void *data)
{(void)host;(void)theme;(void)publish(data);}

static ui_status_t UI_APP_CALL create(const ui_app_context_t *context,void **out,ui_assistant_config_t *assistant)
{
    int reader=context->view&&!strcmp(context->view,"reader");
    if(!reader&&context->view&&*context->view)return UI_STATUS_INVALID_ARGUMENT;
    card_t *card=calloc(1,sizeof(*card));if(!card)return UI_STATUS_OUT_OF_MEMORY;
    *out=card;card->state.revision=1;card->state.current=palettes;card->reader=reader;
    card->app.revision=revision;card->app.describe=describe;card->app.run=run;
    if(!reader){card->app.capture_business=capture;card->app.restore_business=restore;card->app.project_business=publish;}
    const char *resources[]={"colors.sheet"};ui_cap_resource_kind_t kinds[]={UI_CAP_DOCUMENT};
    ui_status_t status=p2_register(&card->app,context,card,caps,reader?1:3,resources,kinds,1);
    if(status)return status;
    assistant->source_id="colors.assistant";
    assistant->max_permission=reader?UI_ASSISTANT_PERMISSION_READ:UI_ASSISTANT_PERMISSION_EDIT;
    if(reader)return ui_ai_operation_register(context->host,reader_spec);
    return ui_ai_operation_register_with_preview(context->host,editor_spec,NULL,preview,card);
}

static ui_status_t UI_APP_CALL mount(void *data,const ui_app_context_t *context)
{
    card_t *card=data;
    ui_content_slot_t *slot=ui_shell_get_content_slot(ui_host_get_shell(context->host),NULL);
    if(!slot)return UI_STATUS_UNSUPPORTED;
    ui_light_web_config_t config={0};config.size=sizeof(config);config.enable_native_input=1;
    config.parent_hwnd=ui_content_slot_native_handle(slot);
    card->backend=ui_light_web_backend_create(&config);
    if(!card->backend)return UI_STATUS_OUT_OF_MEMORY;
    card->view=ui_web_view_create(context->host,card->backend);
    if(!card->view)return UI_STATUS_PLATFORM_ERROR;
    void *page=NULL;size_t length=0;
    ui_status_t status=ui_app_resource_read(context,"page.html",&page,&length);
    if(status)return status;
    status=ui_web_view_load_html(card->view,page);ui_app_resource_release(page);
    if(!status)status=ui_content_slot_attach_web_view(slot,card->view);
    if(!status)status=p2_mount(&card->app,context);
    if(!status)status=ui_host_set_theme_callback(context->host,changed,card);
    if(!status)status=ui_workspace_set_instance_title(context->workspace,context->instance_id,card->reader?"四时色卡 · 只读":"四时色卡");
    return status?status:publish(card);
}

static void UI_APP_CALL active(void *data,int value){(void)data;(void)value;}
static ui_app_close_decision_t UI_APP_CALL close_app(void *data,ui_app_close_reason_t reason)
{card_t *card=data;(void)reason;card->app.closing=1;return UI_APP_CLOSE_ALLOW;}
static void UI_APP_CALL unmount(void *data)
{
    card_t *card=data;
    (void)ui_host_set_theme_callback(card->app.context.host,NULL,NULL);
    if(card->view)ui_web_view_destroy(card->view);
    if(card->backend)ui_light_web_backend_destroy(card->backend);
}
static void UI_APP_CALL destroy(void *data)
{card_t *card=data;if(card){p2_dispose(&card->app);free(card);}}
static ui_status_t UI_APP_CALL shutdown_module(void){return UI_STATUS_OK;}
UI_APP_EXPORT const ui_app_descriptor_t *UI_APP_CALL ui_app_query_v1(void)
{
    static const ui_app_descriptor_t api={sizeof(api),UI_APPLICATION_ABI_VERSION,UI_FRAMEWORK_API_VERSION,
        create,mount,active,close_app,unmount,destroy,shutdown_module};
    return &api;
}
