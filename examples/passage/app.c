/* An in-memory document with one replaceable selection. No private SDK headers. */
#include "ui_framework/application.h"
#include "ui_framework/shell.h"
#include "ui_framework/light_web.h"
#include "ui_framework/theme.h"
#include "ui_framework/ai_operation.h"
#include "../p2_support.h"

typedef struct passage {
    uint64_t revision;
    unsigned selected;
    char paragraphs[2][2049];
} passage_t;

typedef struct page {
    p2_app_t app;
    passage_t doc;
    ui_web_backend_t *backend;
    ui_web_view_t *view;
} page_t;

static const char input[] =
    "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\",\"maxLength\":512}},"
    "\"required\":[\"text\"],\"additionalProperties\":false}";
static const char output[] =
    "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\"},\"revision\":{\"type\":\"string\"}},"
    "\"required\":[\"text\",\"revision\"],\"additionalProperties\":false}";
static const p2_spec_t capabilities[]={
    {"passage.read","读取当前选段","read",p2_empty_schema,output,"document",0},
    {"passage.replace","替换当前选段","write",input,output,"document",0}
};
static const char operation[]=
    "{\"version\":1,\"id\":\"passage.revise\",\"title\":\"当前选段\",\"resource\":\"passage.selection\","
    "\"selection_field\":\"text\",\"observe\":{\"capability\":\"passage.read\",\"fields\":{\"text\":\"value\"}},"
    "\"actions\":[{\"capability\":\"passage.replace\",\"identity\":[],\"sources\":{}}],\"max_actions\":1}";

static ui_status_t revision(void *data,unsigned index,char out[128])
{
    const page_t *page=data;(void)index;
    snprintf(out,128,"selection-%llu",(unsigned long long)page->doc.revision);
    return UI_STATUS_OK;
}

static ui_status_t describe(void *data,unsigned index,yyjson_mut_doc *d,yyjson_mut_val *root)
{
    const page_t *page=data;
    char id[128];revision(data,index,id);
    return yyjson_mut_obj_add_strcpy(d,root,"revision",id)&&
        yyjson_mut_obj_add_strcpy(d,root,"text",page->doc.paragraphs[page->doc.selected])
        ?UI_STATUS_OK:UI_STATUS_OUT_OF_MEMORY;
}

static ui_status_t run(void *data,const char *id,yyjson_val *params,yyjson_mut_doc *d,
                       yyjson_mut_val *root,uint64_t call)
{
    page_t *page=data;(void)call;
    if(!strcmp(id,"passage.replace")){
        const char *text=p2_text(params,"text");
        if(!page->app.staging||!text||!*text||strlen(text)>=sizeof(page->doc.paragraphs[0])||
           page->doc.revision==UINT64_MAX)return UI_STATUS_VALIDATION_FAILED;
        memcpy(page->doc.paragraphs[page->doc.selected],text,strlen(text)+1);
        ++page->doc.revision;
    }
    return describe(page,0,d,root);
}

static ui_status_t capture(void *data,void **out,size_t *bytes)
{
    page_t *page=data;
    *bytes=sizeof(page->doc);*out=malloc(*bytes);
    if(!*out)return UI_STATUS_OUT_OF_MEMORY;
    memcpy(*out,&page->doc,*bytes);
    return UI_STATUS_OK;
}

static ui_status_t restore(void *data,const void *snapshot,size_t bytes,int publish)
{
    page_t *page=data;
    uint64_t prior=page->doc.revision;
    if(!snapshot||bytes!=sizeof(page->doc))return UI_STATUS_INVALID_ARGUMENT;
    if(publish&&prior==UINT64_MAX)return UI_STATUS_LIMIT_EXCEEDED;
    memcpy(&page->doc,snapshot,bytes);
    if(publish)page->doc.revision=prior+1;
    return UI_STATUS_OK;
}

/* The application's own view receives both paragraphs. The separate capability
 * above exports only the selected text and its version. */
static ui_status_t publish(void *data)
{
    page_t *page=data;
    if(!page->view)return UI_STATUS_OK;
    ui_theme_info_t theme={0};theme.size=sizeof(theme);
    ui_status_t status=ui_host_get_theme(page->app.context.host,&theme);
    if(status)return status;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=d?yyjson_mut_obj(d):NULL,*items=o?yyjson_mut_obj_add_arr(d,o,"paragraphs"):NULL;
    int ok=items&&yyjson_mut_arr_add_str(d,items,page->doc.paragraphs[0])&&
        yyjson_mut_arr_add_str(d,items,page->doc.paragraphs[1])&&
        yyjson_mut_obj_add_uint(d,o,"selected",page->doc.selected)&&
        yyjson_mut_obj_add_uint(d,o,"revision",page->doc.revision)&&
        yyjson_mut_obj_add_bool(d,o,"dark",theme.effective==UI_THEME_DARK);
    char *json=ok?yyjson_mut_val_write(o,0,NULL):NULL;
    status=json?ui_web_view_post_json(page->view,json):UI_STATUS_OUT_OF_MEMORY;
    free(json);yyjson_mut_doc_free(d);
    return status;
}

static void theme_changed(ui_host_t *host,const ui_theme_info_t *info,void *data)
{
    (void)host;(void)info;(void)publish(data);
}

static ui_status_t passage_title(page_t *page)
{
    const ui_app_context_t *app=&page->app.context;
    return ui_workspace_set_instance_title(app->workspace,app->instance_id,
        page->doc.selected?"潮汐手记 · 第二段":"潮汐手记 · 第一段");
}

/* A page message can move the local selection. It cannot supply an edit,
 * send data, approve a proposal or advance an in-flight transaction. */
static void select_passage(ui_web_view_t *view,const char *json,void *data)
{
    page_t *page=data;
    if(view!=page->view||!json||page->app.closing||page->app.transaction_before||
       page->app.edit_pending_call||page->doc.revision==UINT64_MAX)return;
    yyjson_doc *d=yyjson_read(json,strlen(json),0);
    yyjson_val *item=yyjson_obj_get(yyjson_doc_get_root(d),"select");
    if(yyjson_is_uint(item)&&yyjson_get_uint(item)<2&&page->doc.selected!=yyjson_get_uint(item)){
        unsigned previous=page->doc.selected;
        page->doc.selected=(unsigned)yyjson_get_uint(item);
        ++page->doc.revision;
        if(passage_title(page)){--page->doc.revision;page->doc.selected=previous;}
        (void)publish(page);
    }
    yyjson_doc_free(d);
}

static ui_status_t UI_APP_CALL create(const ui_app_context_t *context,void **out,ui_assistant_config_t *assistant)
{
    page_t *page=calloc(1,sizeof(*page));if(!page)return UI_STATUS_OUT_OF_MEMORY;
    *out=page;
    page->doc.revision=1;
    strcpy_s(page->doc.paragraphs[0],sizeof(page->doc.paragraphs[0]),
        "早上我沿着海边走，潮水刚退下去，沙滩上留下了很多很小的水洼，里面映着天。");
    strcpy_s(page->doc.paragraphs[1],sizeof(page->doc.paragraphs[1]),
        "走到旧灯塔下面时，第一班渡船正驶出防波堤。岸上的人把围巾又绕紧了一圈。");
    page->app.capture_business=capture;page->app.restore_business=restore;page->app.project_business=publish;
    page->app.run=run;page->app.revision=revision;page->app.describe=describe;
    const char *resources[]={"passage.selection"};ui_cap_resource_kind_t kinds[]={UI_CAP_DOCUMENT};
    ui_status_t status=p2_register(&page->app,context,page,capabilities,2,resources,kinds,1);
    if(status)return status;
    assistant->max_permission=UI_ASSISTANT_PERMISSION_EDIT;
    assistant->source_id="passage.assistant";
    return ui_ai_operation_register(context->host,operation);
}

static ui_status_t UI_APP_CALL mount(void *data,const ui_app_context_t *context)
{
    page_t *page=data;ui_content_slot_t *slot=ui_shell_get_content_slot(ui_host_get_shell(context->host),NULL);
    if(!slot)return UI_STATUS_UNSUPPORTED;
    ui_light_web_config_t config={0};config.size=sizeof(config);
    config.parent_hwnd=ui_content_slot_native_handle(slot);config.enable_native_input=1;
    page->backend=ui_light_web_backend_create(&config);
    if(!page->backend)return UI_STATUS_OUT_OF_MEMORY;
    page->view=ui_web_view_create(context->host,page->backend);
    if(!page->view)return UI_STATUS_PLATFORM_ERROR;
    void *html=NULL;size_t bytes=0;
    ui_status_t status=ui_app_resource_read(context,"page.html",&html,&bytes);
    if(status)return status;
    status=ui_web_view_load_html(page->view,html);ui_app_resource_release(html);
    if(!status)status=ui_web_view_set_message_callback(page->view,select_passage,page);
    if(!status)status=ui_content_slot_attach_web_view(slot,page->view);
    if(!status)status=p2_mount(&page->app,context);
    if(!status)status=ui_host_set_theme_callback(context->host,theme_changed,page);
    if(!status)status=passage_title(page);
    return status?status:publish(page);
}

static void UI_APP_CALL active(void *data,int value){(void)data;(void)value;}
static ui_app_close_decision_t UI_APP_CALL close_app(void *data,ui_app_close_reason_t reason)
{
    page_t *page=data;(void)reason;page->app.closing=1;return UI_APP_CLOSE_ALLOW;
}
static void UI_APP_CALL unmount(void *data)
{
    page_t *page=data;
    (void)ui_host_set_theme_callback(page->app.context.host,NULL,NULL);
    if(page->view)ui_web_view_destroy(page->view);
    if(page->backend)ui_light_web_backend_destroy(page->backend);
}
static void UI_APP_CALL destroy(void *data)
{
    page_t *page=data;
    if(page){p2_dispose(&page->app);free(page);}
}
static ui_status_t UI_APP_CALL shutdown_module(void){return UI_STATUS_OK;}
UI_APP_EXPORT const ui_app_descriptor_t *UI_APP_CALL ui_app_query_v1(void)
{
    static const ui_app_descriptor_t api={sizeof(api),UI_APPLICATION_ABI_VERSION,UI_FRAMEWORK_API_VERSION,
        create,mount,active,close_app,unmount,destroy,shutdown_module};
    return &api;
}
