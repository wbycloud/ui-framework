/* Minimal native-host companion. No private headers, database, key access
 * or network implementation. A page message can only cancel the current run. */
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_panel.h"
#include "ui_framework/capability_inputs.h"
#include "yyjson.h"

#define SCOPE "仅发送本条文字 · 无历史、附件或应用数据"
static const char page[]=
    "<style>body,div{display:flex;flex-direction:column;gap:12px}"
    "body{font-family:Microsoft YaHei UI;padding:16px;height:100%;margin:0;background:#fff;color:#243349}"
    "span{font-size:14px;line-height:22px;white-space:pre-wrap}#title{font-size:16px;font-weight:600}"
    "#scope{color:#536477;font-size:12px}#feed{flex:1;overflow-y:auto}"
    "textarea{height:84px;padding:10px;border:1px solid #becddd;border-radius:12px;font-size:14px}"
    "button{height:32px;background:#466c9a;color:#fff;border-radius:8px;border:0}button:hover{background:#385b86}"
    "button:focus-visible,textarea:focus{outline:2px solid #739ed3}button:active{background:#304f76}"
    ".dark{color:#dee6ee;background:#1e2732}.dark #scope{color:#acc1d9}"
    ".dark textarea{background:#19222d;color:#dee6ee;border-color:#485a72}"
    ".dark button{background:#89aedd;color:#162434}.dark button:hover{background:#a1c1e7}"
    ".dark button:active{background:#759ac8}</style><body>"
    "<span id='title'>玄枢</span><div id='feed'><span id='reply'>有什么可以帮你？</span></div>"
    "<span id='scope'>" SCOPE "</span><textarea id='message' placeholder='给玄枢发消息'></textarea>"
    "<button id='submit'>发送</button><button id='stop' style='display:none'>停止</button></body>"
    "<script>function el(id){return document.getElementById(id)}"
    "el('stop').addEventListener('click',function(){ui.postMessage({stop:true})});"
    "ui.onmessage=function(m){if(m.theme){document.body.className=m.theme;return}el('submit').style.display=m.busy?'none':'flex';"
    "el('stop').style.display=m.busy?'flex':'none';"
    "el('message').disabled=m.busy;"
    "if(m.clear&&el('message').value===m.input)el('message').value='';"
    "var feed=el('feed');while(feed.firstChild)feed.removeChild(feed.firstChild);"
    "for(var i=0;i<m.text.length;){var part=document.createElement('span');"
    "var end=Math.min(i+1200,m.text.length);if(end<m.text.length&&m.text.charCodeAt(end-1)>=55296&&m.text.charCodeAt(end-1)<=56319)end--;"
    "part.id=i?'reply-'+i:'reply';part.textContent=m.text.slice(i,end);feed.appendChild(part);i=end;}}</script>";

static int visible(ui_web_view_t *v,const char *id,ui_element_presentation_t *p)
{
    p->size=sizeof(*p);
    return !ui_web_view_get_presentation(v,id,p)&&p->visible&&p->enabled&&p->clip.width==p->rect.width&&
        p->clip.height==p->rect.height&&p->rect.height>0&&p->rect.width>0;
}

static ui_status_t submit(void *user)
{
    example_chat_panel_t *p=user;
    ui_element_presentation_t input={0};
    if(p->busy)return UI_STATUS_PENDING;
    p->dirty=1;
    p->notice="请完整显示输入区并填写文字。";
    if(!visible(p->view,"scope",&input)||strcmp(input.text_utf8,SCOPE)||input.text_overflow||
       !visible(p->view,"submit",&input)||!visible(p->view,"message",&input)||
       !input.text_utf8[strspn(input.text_utf8," \r\n\t")])return UI_STATUS_VALIDATION_FAILED;
    p->notice="请在主窗口检查模型和凭据设置。";
    char *state=NULL;
    ui_status_t status=ui_ai_model_get_state(p->service,&state);
    if(status)return status;
    yyjson_doc *d=yyjson_read(state,strlen(state),0);
    yyjson_val *model=yyjson_doc_get_root(d);
    uint64_t revision=yyjson_get_uint(yyjson_obj_get(model,"revision"));
    int ready=revision&&yyjson_is_true(yyjson_obj_get(model,"ready"))&&yyjson_equals_str(yyjson_obj_get(model,"profile_id"),"deepseek");
    yyjson_doc_free(d);ui_ai_release(state);
    if(!ready)return UI_STATUS_VALIDATION_FAILED;

    GUID uuid;char token[33];
    p->notice="消息未被接纳。请检查助手的配置和计价有效期。";
    if(FAILED(CoCreateGuid(&uuid)))return UI_STATUS_PLATFORM_ERROR;
    for(size_t i=0;i<sizeof(uuid);++i)snprintf(token+2*i,3,"%02x",(unsigned)((const unsigned char *)&uuid)[i]);
    ui_ai_assistant_request_t q={0};q.size=sizeof(q);q.version=1;
    q.task.size=sizeof(q.task);q.task.version=1;q.task.client_request_id=token;q.task.input_utf8=input.text_utf8;
    q.task.profile_id="deepseek";q.task.profile_revision=revision;q.task.history_selection_json="[]";
    q.task.disclosure_projection_json="{\"capabilities\":[],\"fields\":[]}";q.permissions_json="[]";
    status=ui_ai_assistant_propose(p->service,&q,p->run);
    if(!status){p->busy=1;p->notice="正在处理…";}
    return status;
}

static void message(ui_web_view_t *view,const char *json,void *user)
{
    example_chat_panel_t *p=user;
    if(p->view==view&&p->busy&&!strcmp(json,"{\"stop\":true}")&&!ui_ai_cancel(p->service,p->run)){
        p->notice="正在停止…";p->dirty=1;
    }
}

ui_status_t example_chat_attach(example_chat_panel_t *p,ui_workspace_t *w,ui_ai_service_t *s,ui_web_view_t *v)
{
    if(!p||p->view||!w||!s||!v)return UI_STATUS_INVALID_ARGUMENT;
    ui_status_t status=ui_capability_workspace_input_bind(w,v);
    if(status)return status;
    p->view=v;p->service=s;
    status=ui_web_view_load_html(v,page);
    if(!status)status=ui_web_view_set_message_callback(v,message,p);
    ui_ai_assistant_send_binding_t b={0};b.size=sizeof(b);b.version=1;
    b.view=v;b.control_id="submit";b.submit=submit;b.user_data=p;
    if(!status)status=ui_ai_assistant_bind_light_send(s,&b,&p->send);
    if(status)(void)example_chat_detach(p);
    return status;
}

ui_status_t example_chat_theme(example_chat_panel_t *p,int dark)
{
    if(!p||!p->view)return UI_STATUS_INVALID_ARGUMENT;
    return ui_web_view_post_json(p->view,dark?"{\"theme\":\"dark\"}":"{\"theme\":\"light\"}");
}

/* Call after the normal service poll. No nested pumping in the input callback. */
ui_status_t example_chat_tick(example_chat_panel_t *p)
{
    if(!p||!p->view)return UI_STATUS_INVALID_ARGUMENT;
    if(!p->busy&&!p->dirty)return UI_STATUS_OK;
    char *run=NULL;yyjson_doc *d=NULL;int terminal=0,clear=0;
    const char *text=p->notice,*input=NULL;
    if(p->busy){
        ui_status_t status=ui_ai_get_run(p->service,p->run,&run);
        if(status)return status;
        d=yyjson_read(run,strlen(run),0);ui_ai_release(run);
        yyjson_val *r=yyjson_doc_get_root(d);
        if(!yyjson_equals_str(yyjson_obj_get(r,"run_id"),p->run)){yyjson_doc_free(d);return UI_STATUS_VALIDATION_FAILED;}
        terminal=yyjson_is_true(yyjson_obj_get(r,"terminal"));
        if(!terminal&&!p->dirty){yyjson_doc_free(d);return UI_STATUS_OK;}
        if(terminal){
            const char *reply=yyjson_get_str(yyjson_obj_get(r,"reply"));
            if(yyjson_equals_str(yyjson_obj_get(r,"outcome"),"completed")&&reply&&*reply){
                text=reply;input=yyjson_get_str(yyjson_obj_get(r,"input"));clear=input!=NULL;
            }else if(yyjson_equals_str(yyjson_obj_get(r,"remote_delivery"),"not_sent"))text="本次未发送，原文已保留。";
            else text="任务已停止或未完成。请先核对记录，切勿重复发送。";
        }
    }
    yyjson_mut_doc *out=yyjson_mut_doc_new(NULL);yyjson_mut_val *o=out?yyjson_mut_obj(out):NULL;
    int ok=o&&yyjson_mut_obj_add_str(out,o,"text",text)&&yyjson_mut_obj_add_bool(out,o,"busy",p->busy&&!terminal)&&
        yyjson_mut_obj_add_bool(out,o,"clear",clear)&&(!clear||yyjson_mut_obj_add_str(out,o,"input",input));
    char *data=ok?yyjson_mut_val_write(o,0,NULL):NULL;
    ui_status_t result=data?ui_web_view_post_json(p->view,data):UI_STATUS_OUT_OF_MEMORY;
    free(data);yyjson_mut_doc_free(out);yyjson_doc_free(d);
    if(!result){p->dirty=0;if(terminal)p->busy=0;}
    return result;
}

ui_status_t example_chat_detach(example_chat_panel_t *p)
{
    if(!p||!p->view)return UI_STATUS_INVALID_ARGUMENT;
    if(p->send){
        ui_status_t status=ui_ai_model_unbind(p->service,p->send);
        if(status)return status;
        p->send=0;
    }
    if(p->busy)(void)ui_ai_cancel(p->service,p->run);
    ui_status_t status=ui_web_view_set_message_callback(p->view,NULL,NULL);
    if(!status)status=ui_capability_workspace_input_unbind(p->view);
    if(!status)memset(p,0,sizeof(*p));
    return status;
}
