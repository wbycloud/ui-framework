static const char visual_plan[]="{\"observations\":[{\"id\":\"document\",\"parameters\":{}}],"
    "\"actions\":[{\"id\":\"set\",\"capability\":\"memory.set\",\"readback\":\"document\","
    "\"parameters\":{\"value\":{\"value\":%d}}}],\"goal\":{\"observation\":\"document\","
    "\"field\":\"value\",\"equals\":{\"value\":%d}}}";

static int visual_fixture_responses(host_window_t *s,const char *const *responses,size_t count,int missing_usage)
{
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *items=doc?yyjson_mut_arr(doc):NULL;
    if(!items){yyjson_mut_doc_free(doc);return 0;}
    yyjson_mut_doc_set_root(doc,items);
    int ok=1;
    for(size_t i=0;i<count&&ok;++i){
        char *wire=general_wire(responses[i],i==0&&missing_usage);
        ok=wire&&yyjson_mut_arr_add_strcpy(doc,items,wire);free(wire);
    }
    char *script=ok?yyjson_mut_write(doc,0,NULL):NULL;
    ok=script&&!ui_ai_model_fixture(s->ai,1,script)&&
        !ui_ai_model_fixture(s->ai,5,"isolated-visual-fixture");
    free(script);yyjson_mut_doc_free(doc);return ok;
}

static int visual_fixture_open(host_window_t *s,const wchar_t *package,ui_app_instance_info_t *app)
{
    s->ai_unified=1;
    if(!SetEnvironmentVariableW(L"UI_TEST_OPERATION_PREFLIGHT",L"1")||
       !SetEnvironmentVariableW(L"UI_TEST_OPERATION_VISION",L"1"))return 0;
    open_path(s,package);pump(s);
    SetEnvironmentVariableW(L"UI_TEST_OPERATION_PREFLIGHT",NULL);
    SetEnvironmentVariableW(L"UI_TEST_OPERATION_VISION",NULL);
    return get_instance(s,ui_workspace_active(s->workspace),app)&&app->host;
}

static int visual_fixture_send(host_window_t *s,const char *message)
{
    schedule_refresh(s);pump(s);text(s,"ai-input",message);pump(s);
    ui_status_t status=ui_ai_model_fixture_light(s->ai,s->view,"ai-model-propose");
    if(status)fprintf(stderr,"Unified qualified send status=%d\n",status);
    return status==UI_STATUS_OK;
}

static int visual_fixture_draft(host_window_t *s,uint64_t generation,ui_ai_draft_check_t check,ui_ai_assistant_draft_t *draft)
{
    DWORD start=GetTickCount();
    do{
        pump(s);
        if(!ui_ai_assistant_get_draft(s->ai,s->ai_run,draft,NULL,0)&&draft->generation==generation&&
           draft->visual_check==check&&s->ai_assistant_binding&&ai_assistant_draft_displayed(s))return 1;
    }while(GetTickCount()-start<5000);
    char *status=NULL;(void)ui_ai_assistant_get(s->ai,s->ai_run,&status);
    fprintf(stderr,"Draft wait generation=%llu actual=%llu check=%d binding=%llu requests=%u\n%.4000s\n",
        (unsigned long long)generation,(unsigned long long)draft->generation,draft->visual_check,
        (unsigned long long)s->ai_assistant_binding,s->ai->model_config->requests,status?status:"");
    ui_ai_release(status);return 0;
}

static int visual_fixture_image(host_window_t *s,ui_ai_assistant_draft_t *draft,const char *adjustment)
{
    static const char prefix[]="data:image/png;base64,";
    yyjson_doc *doc=host_daily_json(s->ai->model_config->fixture_body);
    yyjson_val *root=yyjson_doc_get_root(doc),*items=yyjson_obj_get(root,"input");
    yyjson_val *parts=yyjson_obj_get(yyjson_arr_get(items,0),"content");
    yyjson_val *picture=yyjson_arr_get(parts,1);
    const char *url=yyjson_get_str(yyjson_obj_get(picture,"image_url"));
    const char *context=yyjson_get_str(yyjson_obj_get(yyjson_arr_get(parts,0),"text"));
    yyjson_doc *facts=context?yyjson_read(context,strlen(context),0):NULL;
    int ok=yyjson_arr_size(items)==1&&yyjson_arr_size(parts)==2&&yyjson_arr_size(yyjson_obj_get(root,"tools"))==0&&
        yyjson_equals_str(yyjson_obj_get(picture,"type"),"input_image")&&
        yyjson_equals_str(yyjson_obj_get(picture,"detail"),"low")&&url&&!strncmp(url,prefix,sizeof(prefix)-1)&&
        yyjson_equals_str(yyjson_obj_get(yyjson_doc_get_root(facts),"latest_adjustment"),adjustment);
    unsigned char png[UI_AI_PREVIEW_PNG_BYTES],posted[UI_AI_PREVIEW_PNG_BYTES];DWORD bytes=sizeof(posted);
    if(ok)ok=CryptStringToBinaryA(url+sizeof(prefix)-1,0,CRYPT_STRING_BASE64,posted,&bytes,NULL,NULL)&&
        bytes==draft->png_bytes&&!ui_ai_assistant_get_draft(s->ai,s->ai_run,draft,png,sizeof(png))&&
        bytes>=8&&!memcmp(png,"\x89PNG\r\n\x1a\n",8)&&!memcmp(png,posted,bytes);
    if(ok)fprintf(stderr,"Draft image generation=%llu png_bytes=%lu sha256=%s wire=identical\n",
        (unsigned long long)draft->generation,(unsigned long)bytes,draft->sha256);
    yyjson_doc_free(facts);yyjson_doc_free(doc);return ok;
}

static const char visual_reference_png[]="iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAFElEQVR4nGP48F/w/zsll/8MMAYAYvIKpQpGH1IAAAAASUVORK5CYII=";

static int visual_fixture_select_reference(host_window_t *s)
{
    unsigned char png[128];DWORD length=sizeof(png);
    if(!CryptStringToBinaryA(visual_reference_png,0,CRYPT_STRING_BASE64,png,&length,NULL,NULL))return 0;
    assistant_attachment_t attachment={0};
    attachment.bytes=malloc(length);if(!attachment.bytes)return 0;
    attachment.length=length;memcpy(attachment.bytes,png,length);
    strcpy_s(attachment.name,sizeof(attachment.name),"isolated-reference.png");
    strcpy_s(attachment.media,sizeof(attachment.media),"image/png");
    ui_ai_assistant_attachment_t selected={0};selected.size=sizeof(selected);selected.version=1;
    selected.name_utf8=attachment.name;selected.media_type=attachment.media;selected.bytes=png;selected.byte_count=length;
    if(ui_ai_assistant_attachment_hash(&selected,attachment.hash)||
       ui_image_load_png(s->chrome_host,png,length,&attachment.image)){free(attachment.bytes);return 0;}
    s->ai_attachments[s->ai_attachment_count++]=attachment;
    return 1;
}

static int visual_fixture_reference(host_window_t *s)
{
    const char *reply[]={"{\"reply\":\"已收到选定参考图。\"}"};
    if(!visual_fixture_select_reference(s))return 0;
    schedule_refresh(s);pump(s);
    if(!host_daily_visible(s,"ai-attachment-label-0","附件 · isolated-reference.png")||
       !visual_fixture_responses(s,reply,1,0)||!visual_fixture_send(s,"描述这张参考图。")||
       !model_wait(s,"\"outcome\":\"completed\"")||!host_daily_idle(s))return 0;
    yyjson_doc *d=host_daily_json(s->ai->model_config->fixture_body);
    yyjson_val *root=yyjson_doc_get_root(d),*items=yyjson_obj_get(root,"input");
    yyjson_val *parts=yyjson_obj_get(yyjson_arr_get(items,yyjson_arr_size(items)-1),"content");
    yyjson_val *image=yyjson_arr_get(parts,1);
    char url[160];snprintf(url,sizeof(url),"data:image/png;base64,%s",visual_reference_png);
    int ok=yyjson_arr_size(parts)==2&&yyjson_arr_size(yyjson_obj_get(root,"tools"))==0&&
        yyjson_equals_str(yyjson_obj_get(image,"type"),"input_image")&&yyjson_equals_str(yyjson_obj_get(image,"image_url"),url)&&
        !s->ai_attachment_count;
    yyjson_doc_free(d);return ok;
}

#include "assistant_attachment_input.inc"

static int host_unified_context(host_window_t *s,const wchar_t *package)
{
    ui_app_instance_info_t app={0};
    const char *responses[]={"{\"reply\":\"先勾勒耳廓，再添加内侧。\"}","{\"observations\":[{\"id\":\"document\",\"parameters\":{}}]}"};
    CHECK(visual_fixture_open(s,package,&app)&&visual_fixture_responses(s,responses,1,0));
    if(failures)goto finish;
    /* The application write switch stays off in both paths. */
    CHECK(visual_fixture_send(s,"兔子的耳朵怎么画？"));
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s)&&
        host_general_wait(s,"先勾勒耳廓，再添加内侧。")&&model_wait(s,"\"tool_calls\":0"));
    CHECK(s->ai->model_config->requests==1&&!s->ai_draft_image&&host_operation_memory(app.host,10,"r1"));
    if(failures)goto finish;
    CHECK(visual_fixture_responses(s,responses+1,1,0));
    CHECK(visual_fixture_send(s,"读出这个文档的值。"));
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s)&&model_wait(s,"\"tool_calls\":1"));
    CHECK(host_general_wait(s,"已读取当前对象")&&s->ai->model_config->requests==2&&
        !s->ai_draft_image&&host_operation_memory(app.host,10,"r1"));
    if(!failures)CHECK(visual_fixture_reference(s)&&s->ai->model_config->requests==3&&host_operation_memory(app.host,10,"r1"));
finish:
    CHECK(close_host(s));printf("Unified context checks=%u failures=%u\n",checks,failures);return failures?1:0;
}

enum { VISUAL_EDIT, VISUAL_STOP, VISUAL_STALE, VISUAL_METER };

static int host_unified_visual(host_window_t *s,const wchar_t *package,int mode)
{
    ui_app_instance_info_t app={0};char first[640],revision[640],update[760],run[65],hash[65];
    const char *keep="{\"visual\":\"图像和本次要求一致。\",\"keep\":true}";
    const char *instruction="把折耳缩短。";
    snprintf(first,sizeof(first),visual_plan,42,42);snprintf(revision,sizeof(revision),visual_plan,32,32);
    snprintf(update,sizeof(update),"{\"visual\":\"已调短画面左侧轮廓。\",\"plan\":%s}",revision);
    const char *responses[]={first,keep,update,keep};
    CHECK(visual_fixture_open(s,package,&app)&&visual_fixture_responses(s,responses,4,0));
    if(failures)goto finish;
    ui_app_context_t context={0};context.workspace=s->workspace;context.instance_id=app.instance_id;context.host=app.host;
    int active=-1;CHECK(!ui_app_preview_activity(&context,&active)&&!active);
    int vision=0;
    CHECK(!ui_ai_assistant_vision_supported(s->ai,&vision)&&vision);
    CHECK(host_operation_toggle_edit(s,app.host)&&host_operation_memory(app.host,10,"r1"));
    CHECK(visual_fixture_send(s,"画只左耳折下的白兔。"));
    ui_ai_assistant_draft_t draft={0};draft.size=sizeof(draft);draft.version=1;
    CHECK(visual_fixture_draft(s,1,UI_AI_DRAFT_CHECKED,&draft));if(failures)goto finish;
    CHECK(!ui_app_preview_activity(&context,&active)&&active);
    strcpy_s(run,sizeof(run),s->ai_run);strcpy_s(hash,sizeof(hash),draft.sha256);
    CHECK(s->ai->model_config->requests==2&&visual_fixture_image(s,&draft,""));
    CHECK(host_operation_memory(app.host,10,"r1"));
    CHECK(ui_ai_assistant_revise_draft(s->ai,run,1,instruction)==UI_STATUS_PERMISSION_DENIED);
    if(mode==VISUAL_STALE){
        char *initial=NULL;
        CHECK(!ui_ai_assistant_inspect_request(s->ai,run,&initial)&&initial&&strstr(initial,"\"read_only\": true")&&
            strstr(initial,"画只左耳折下的白兔。"));
        ui_ai_release(initial);
        uint64_t instance=ui_workspace_active(s->workspace);
        CHECK(!ui_workspace_post_app_data(s->workspace,instance,AE_APP_BUMP_REVISION,NULL,0));
        pump(s);CHECK(host_operation_memory(app.host,10,"r2"));
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-draft-adopt")!=UI_STATUS_OK&&
            host_operation_memory(app.host,10,"r2")&&s->ai->model_config->requests==2);
        CHECK(!ui_ai_assistant_discard_draft(s->ai,run,1));CHECK(!ui_app_preview_activity(&context,&active)&&!active);goto finish;
    }
    if(mode==VISUAL_STOP){
        CHECK(!ui_ai_model_fixture(s->ai,3,"1")&&visual_fixture_send(s,instruction));
        DWORD start=GetTickCount();do{pump(s);}while(s->ai->model_config->requests<3&&GetTickCount()-start<5000);
        CHECK(s->ai->model_config->requests==3);
        CHECK(!ui_ai_cancel(s->ai,run));CHECK(!ui_app_preview_activity(&context,&active)&&!active);CHECK(!ui_ai_model_fixture(s->ai,3,"0"));
        CHECK(model_wait(s,"\"terminal\":true")&&host_daily_idle(s)&&host_general_wait(s,"\"fee_unknown\":true"));
        CHECK(!ui_ai_assistant_get_draft(s->ai,run,&draft,NULL,0)&&!strcmp(draft.sha256,hash));
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-draft-adopt")!=UI_STATUS_OK&&host_operation_memory(app.host,10,"r1"));
        CHECK(!ui_ai_assistant_discard_draft(s->ai,run,1)&&ui_ai_assistant_get_draft(s->ai,run,&draft,NULL,0)==UI_STATUS_NOT_FOUND);
        CHECK(s->ai->model_config->requests==3);goto finish;
    }
    int rejected=mode==VISUAL_METER;
    if(rejected)s->ai->model_config->fixture_meter_fault=4;
    CHECK(visual_fixture_send(s,instruction));
    CHECK(visual_fixture_draft(s,rejected?1:2,rejected?UI_AI_DRAFT_UNCHECKED:UI_AI_DRAFT_CHECKED,&draft));
    if(failures)goto finish;
    if(rejected){
        CHECK(host_general_wait(s,"business_meter_io")&&!strcmp(hash,draft.sha256)&&
            s->ai->model_config->requests==2&&host_operation_memory(app.host,10,"r1"));
    }else{
        CHECK(s->ai->model_config->requests==4&&!strcmp(run,s->ai_run)&&strcmp(hash,draft.sha256));
        CHECK(visual_fixture_image(s,&draft,instruction)&&host_operation_memory(app.host,10,"r1"));
        CHECK(ui_ai_assistant_discard_draft(s->ai,run,1)==UI_STATUS_NOT_FOUND);
    }
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-draft-adopt")==UI_STATUS_OK);
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s)&&host_general_wait(s,"\"verified\":1"));
    CHECK(!ui_app_preview_activity(&context,&active)&&!active);
    CHECK(s->ai->model_config->requests==(rejected?2u:4u)&&host_operation_memory(app.host,rejected?42:32,"r2"));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-draft-adopt")!=UI_STATUS_OK);
    ui_element_presentation_t undo={0};undo.size=sizeof(undo);
    CHECK(!ui_web_view_get_presentation(s->view,"ai-undo-view-edit-1",&undo));
    CHECK(undo.visible&&undo.text_utf8&&!strcmp(undo.text_utf8,"撤销这次修改"));
    if(failures)goto finish;
    click(s,"ai-undo-view-edit-1");
    DWORD start=GetTickCount();do{pump(s);}while(!s->ai_undo_binding&&GetTickCount()-start<5000);
    CHECK(s->ai_undo_binding!=0&&ui_ai_graph_fixture_light(s->ai,s->view,"ai-node-undo")==UI_STATUS_OK);
    CHECK(host_general_wait(s,"\"undo_finished\":true")&&host_operation_memory(app.host,10,"r3"));
finish:
    CHECK(close_host(s));printf("Unified visual checks=%u failures=%u\n",checks,failures);return failures?1:0;
}

static int visual_format_same_scope(host_window_t *s,size_t byte)
{
    char *initial=NULL;
    if(ui_ai_assistant_inspect_request(s->ai,s->ai_run,&initial))return 0;
    yyjson_doc *before=host_daily_json(initial),*after=host_daily_json(s->ai->model_config->fixture_body);
    ui_ai_release(initial);
    yyjson_val *first=yyjson_obj_get(yyjson_doc_get_root(before),"request"),*retry=yyjson_doc_get_root(after);
    yyjson_val *input=yyjson_obj_get(first,"input"),*next=yyjson_obj_get(retry,"input");
    size_t count=yyjson_arr_size(input),i,n;yyjson_val *key,*value;
    int ok=count&&yyjson_arr_size(next)==count+1&&yyjson_obj_size(first)==yyjson_obj_size(retry);
    yyjson_obj_foreach(first,i,n,key,value)
        if(!yyjson_equals_str(key,"input")&&!yyjson_equals(value,yyjson_obj_get(retry,yyjson_get_str(key))))ok=0;
    yyjson_arr_foreach(input,i,n,value)if(!yyjson_equals(value,yyjson_arr_get(next,i)))ok=0;
    yyjson_val *parts=yyjson_obj_get(yyjson_arr_get(input,count?count-1:0),"content");
    yyjson_val *image=yyjson_arr_get(parts,1),*notice=yyjson_arr_get(next,count);
    char url[160],offset[42];snprintf(url,sizeof(url),"data:image/png;base64,%s",visual_reference_png);
    snprintf(offset,sizeof(offset),"UTF-8 byte %zu (1-based).",byte);
    const char *hint=yyjson_get_str(yyjson_obj_get(notice,"content"));
    ok=ok&&yyjson_equals_str(yyjson_obj_get(image,"type"),"input_image")&&
        yyjson_equals_str(yyjson_obj_get(image,"image_url"),url)&&
        yyjson_equals_str(yyjson_obj_get(notice,"role"),"user")&&hint&&strstr(hint,offset)&&
        yyjson_obj_size(notice)==2;
    yyjson_doc_free(before);yyjson_doc_free(after);return ok;
}

static int host_unified_format(host_window_t *s,const wchar_t *package,const wchar_t *mode)
{
    static const char wrong_type[]="{\"observations\":[{\"id\":\"document\",\"parameters\":{}}],"
        "\"actions\":[{\"id\":\"set\",\"capability\":\"memory.set\",\"readback\":\"document\","
        "\"parameters\":{\"value\":{\"value\":\"not an integer\"}}}],"
        "\"goal\":{\"observation\":\"document\",\"field\":\"value\",\"equals\":{\"value\":42}}}";
    ui_app_instance_info_t app={0};char broken[640],marker[72],other_run[65];
    int repeated=!wcscmp(mode,L"repeat"),schema=!wcscmp(mode,L"schema"),stale=!wcscmp(mode,L"stale");
    int blocked=!wcscmp(mode,L"preflight"),usage=!wcscmp(mode,L"usage"),quota=!wcscmp(mode,L"quota");
    CHECK(repeated||schema||stale||blocked||usage||quota);
    CHECK(visual_fixture_open(s,package,&app));if(failures)goto finish;
    snprintf(broken,sizeof(broken),visual_plan,42,42);
    char *end=strstr(broken,"}}}],\"goal\"");CHECK(end!=NULL);if(!end)goto finish;
    memmove(end,end+1,strlen(end));
    yyjson_read_err parse={0};yyjson_doc *parsed=yyjson_read_opts(broken,strlen(broken),0,NULL,&parse);
    CHECK(!parsed&&parse.code!=YYJSON_READ_SUCCESS);yyjson_doc_free(parsed);
    const char *responses[]={broken,schema?wrong_type:broken};
    if(quota)s->ai->assistant_policy->requests=1;
    if(!blocked)CHECK(host_operation_toggle_edit(s,app.host));
    if(repeated)CHECK(visual_fixture_select_reference(s));
    CHECK(host_operation_memory(app.host,10,"r1")&&visual_fixture_responses(s,responses,2,usage));
    if(stale)CHECK(!ui_ai_model_fixture(s->ai,3,"1"));
    CHECK(visual_fixture_send(s,"在当前文档生成草图。"));
    if(stale){
        DWORD start=GetTickCount();
        do{pump(s);}while(s->ai->model_config->requests<1&&GetTickCount()-start<5000);
        CHECK(s->ai->model_config->requests==1);
        CHECK(!ui_workspace_post_app_data(s->workspace,ui_workspace_active(s->workspace),AE_APP_BUMP_REVISION,NULL,0));
        pump(s);CHECK(host_operation_memory(app.host,10,"r2"));
        CHECK(!ui_ai_model_fixture(s->ai,3,"0"));
    }
    if(failures)goto finish;
    const char *error=schema?"operation_parameter_invalid":blocked?"operation_preflight_blocked":
        stale?"batch_target_changed":usage?"validation_cost_unconfirmed":"operation_invalid_response";
    snprintf(marker,sizeof(marker),"\"error\":\"%s\"",error);
    CHECK(model_wait(s,"\"outcome\":\"failed\"")&&host_daily_idle(s)&&model_wait(s,marker));
    CHECK(model_wait(s,"\"tool_calls\":0")&&host_general_wait(s,"\"committed\":0"));
    CHECK(s->ai->model_config->requests==(repeated||schema?2u:1u));
    CHECK(host_operation_memory(app.host,10,stale?"r2":"r1"));
    ui_ai_assistant_draft_t draft={0};draft.size=sizeof(draft);draft.version=1;
    CHECK(ui_ai_assistant_get_draft(s->ai,s->ai_run,&draft,NULL,0)==UI_STATUS_NOT_FOUND);
    if(usage)CHECK(host_general_wait(s,"\"fee_unknown\":true"));
    if(repeated||schema){
        snprintf(marker,sizeof(marker),"\"format_error_byte\":%zu",parse.pos+1);
        CHECK(host_general_wait(s,marker));
    }
    if(repeated)CHECK(visual_format_same_scope(s,parse.pos+1));
    if(repeated||quota){
        pump(s);
        CHECK(host_daily_hidden(s,"ai-operation-repair")&&host_daily_visible(s,"ai-operation-redraft","重新生成方案"));
        CHECK(ui_ai_assistant_repair_propose(s->ai,s->ai_run,other_run)==UI_STATUS_PERMISSION_DENIED&&!other_run[0]);
    }
finish:
    CHECK(close_host(s));printf("Unified format checks=%u failures=%u\n",checks,failures);return failures?1:0;
}

static int host_unified_shell(host_window_t *s)
{
    s->ai_unified=1;
    const char *response[]={"先画耳廓，再画内侧。"};
    CHECK(visual_fixture_responses(s,response,1,0));
    schedule_refresh(s);pump(s);
    CHECK(host_daily_visible(s,"ai-chat-menu","")&&host_daily_hidden(s,"ai-history-toggle")&&
        host_daily_hidden(s,"ai-model-toggle")&&host_daily_hidden(s,"ai-maintenance-toggle"));
    if(failures)goto finish;
    CHECK(host_daily_hidden(s,"ai-native-scope")&&host_daily_hidden(s,"ai-composer-model")&&
        host_daily_hidden(s,"ai-task-facts-toggle"));
    click(s,"ai-chat-menu");
    CHECK(host_daily_visible(s,"ai-history-toggle","记录")&&host_daily_visible(s,"ai-model-toggle","设置")&&
        host_daily_visible(s,"ai-maintenance-toggle","技术诊断"));
    click(s,"ai-model-toggle");CHECK(host_daily_visible(s,"ai-settings-title","模型设置")&&host_daily_hidden(s,"ai-input"));
    click(s,"ai-chat-back");CHECK(host_daily_visible(s,"ai-input",""));
    click(s,"ai-chat-menu");click(s,"ai-maintenance-toggle");
    CHECK(host_daily_visible(s,"ai-chat-back","返回聊天")&&host_daily_hidden(s,"ai-input"));
    click(s,"ai-chat-back");CHECK(host_daily_visible(s,"ai-input",""));
    click(s,"ai-chat-menu");click(s,"ai-history-toggle");
    CHECK(host_daily_visible(s,"ai-chat-back","返回聊天")&&host_daily_hidden(s,"ai-input"));
    click(s,"ai-chat-back");
    if(failures)goto finish;

    text(s,"ai-input","兔子的耳朵怎么画？");pump(s);
    uint64_t current=s->view->input_instance;
    s->view->input_instance=UINT64_MAX;
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-propose")==UI_STATUS_VALIDATION_FAILED);
    s->view->input_instance=current;pump(s);
    CHECK(s->ai->model_config->requests==0&&host_daily_visible(s,"ai-input","兔子的耳朵怎么画？")&&
        host_daily_visible(s,"ai-save-notice","本次消息仍在输入框"));
    text(s,"ai-input","兔耳朵怎么画？");pump(s);
    ui_rect_t send_button={0},stop_button={0};
    CHECK(!ui_web_view_get_element_rect(s->view,"ai-model-propose",&send_button)&&send_button.width>0);
    CHECK(!ui_ai_model_fixture(s->ai,3,"1")&&visual_fixture_send(s,"兔子的耳朵怎么画？"));
    DWORD start=GetTickCount();
    do{pump(s);}while((s->ai->model_config->requests!=1||!host_daily_visible(s,"ai-cancel","停止"))&&GetTickCount()-start<5000);
    CHECK(s->ai->model_config->requests==1&&host_daily_hidden(s,"ai-model-propose")&&
        host_daily_visible(s,"ai-cancel","停止"));
    CHECK(!ui_web_view_get_element_rect(s->view,"ai-cancel",&stop_button)&&
        stop_button.x==send_button.x&&stop_button.y==send_button.y&&
        stop_button.width==send_button.width&&stop_button.height==send_button.height);
    if(!failures)click(s,"ai-cancel");
    CHECK(!ui_ai_model_fixture(s->ai,3,"0"));
    CHECK(model_wait(s,"\"outcome\":\"cancelled\"")&&host_daily_idle(s)&&
        model_wait(s,"\"remote_delivery\":\"remote_processing_unknown\""));
    start=GetTickCount();do{pump(s);}while(!host_daily_visible(s,"ai-current-message-status","远端结果未能确认")&&GetTickCount()-start<5000);
    CHECK(host_daily_visible(s,"ai-model-propose","发送")&&host_daily_hidden(s,"ai-cancel")&&
        host_daily_visible(s,"ai-current-message-status","远端结果未能确认"));
finish:
    CHECK(close_host(s));printf("Unified shell checks=%u failures=%u\n",checks,failures);return failures?1:0;
}

static int host_unified_table(host_window_t *s,const wchar_t *package,int copy)
{
    static const char set[]="{\"action\":\"test.edit\","
        "\"args\":{\"id\":\"9007199254741000\",\"column\":\"name\",\"text\":\"已复核\"},\"expect\":{\"text\":\"已复核\"}}";
    static const char bound[]="{\"reads\":{\"source\":{\"id\":\"9007199254741001\",\"column\":\"name\"}},\"action\":\"test.edit\","
        "\"args\":{\"id\":\"9007199254741000\",\"column\":\"name\"},"
        "\"from\":{\"text\":[\"source\",\"text\"]},\"expect\":{\"text\":{\"$ref\":[\"source\",\"text\"]}}}";
    s->ai_unified=1;ui_app_instance_info_t app={0};app.size=sizeof(app);
    open_path(s,package);pump(s);
    CHECK(get_instance(s,ui_workspace_active(s->workspace),&app)&&app.host&&host_operation_table_ready(s,app.host));
    schedule_refresh(s);pump(s);
    CHECK(host_daily_visible(s,"ai-native-scope","表格单元格"));
    if(failures)goto finish;
    if(copy)CHECK(host_operation_seed(s,app.host,"state.document","test.edit",
        "{\"id\":\"9007199254741001\",\"column\":\"name\",\"text\":\"源格·实际值\"}",0));
    const char *responses[]={copy?bound:set,"{\"action\":\"edit\"}"};
    CHECK(visual_fixture_responses(s,responses,2,0)&&
        visual_fixture_send(s,copy?"把第二行名称复制到第一行，再核对。":"把第一行名称改成已复核。"));
    if(failures)goto finish;
    CHECK(host_general_wait(s,"\"plan_waiting\":true")&&s->ai->model_config->requests==1&&
        host_operation_read(app.host,0,"editable",0,copy?2:1));
    if(failures)goto finish;
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    click(s,"ai-view-scope");CHECK(host_general_binding(s,1));
    if(failures)goto finish;
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s));
    CHECK(host_general_wait(s,"\"verified\":1")&&s->ai->model_config->requests==2&&
        host_operation_read(app.host,0,copy?"源格·实际值":"已复核",0,copy?3:2));
finish:
    CHECK(close_host(s));printf("Unified table checks=%u failures=%u\n",checks,failures);return failures?1:0;
}
