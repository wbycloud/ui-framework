static int ai_submission_token(const char *id)
{
    return id&&id[0]&&strlen(id)<65&&strspn(id,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==strlen(id);
}

static void ai_assistant_submission_event(host_window_t *s,const ui_ai_event_t *event)
{
    assistant_submission_t *r=&s->ai_submission;
    if(r->phase!=AI_SUBMIT_SAVING&&r->phase!=AI_SUBMIT_CHECK)return;
    if(r->querying&&event->query_id&&!strcmp(event->query_id,r->id)){
        r->querying=0;
        if(!strcmp(event->type,"query")&&event->committed){
            yyjson_doc *d=yyjson_read(event->payload,strlen(event->payload),0);
            yyjson_val *o=yyjson_doc_get_root(d);
            const char *client=yyjson_get_str(yyjson_obj_get(o,"client_request_id"));
            const char *run=yyjson_get_str(yyjson_obj_get(o,"run_id"));
            if(client&&run&&!strcmp(client,r->id)&&!strcmp(run,r->run))r->phase=AI_SUBMIT_SAVED;
            yyjson_doc_free(d);
        }
        if(r->phase==AI_SUBMIT_CHECK)r->message="仍无法核对这条消息是否已保存，已保留草稿。";
        return;
    }
    if(!event->client_request_id||strcmp(event->client_request_id,r->id))return;
    if(!strcmp(event->type,"received")&&event->run_id&&event->run_id[0]){
        strcpy_s(r->run,sizeof(r->run),event->run_id);
        return;
    }
    if(!r->run[0]||!event->run_id||strcmp(event->run_id,r->run))return;
    if((!strcmp(event->type,"accepted")||!strcmp(event->type,"existing"))&&event->committed)
        r->phase=AI_SUBMIT_SAVED;
    else if(!strcmp(event->type,"rejected")){
        r->phase=AI_SUBMIT_REJECTED;
        r->message="这一条消息未被接纳。可修改消息后再试，草稿已保留。";
    }else if(!strcmp(event->type,"storage_error")){
        r->phase=AI_SUBMIT_CHECK;
        r->message="保存未能确认。草稿已保留，请先核对这条消息。";
    }
}

static void ai_assistant_submission_check(host_window_t *s,const host_action_t *a)
{
    assistant_submission_t *r=&s->ai_submission;
    if(!a->token||strcmp(a->token,r->id)||r->querying||
       (r->phase!=AI_SUBMIT_SAVING&&r->phase!=AI_SUBMIT_CHECK))return;
    if(!r->run[0]||ui_ai_query_run(s->ai,r->id,r->run)){
        r->message="暂时无法核对保存结果，草稿已保留。";
        return;
    }
    r->querying=1;
}

static void ai_assistant_submit(host_window_t *s,host_action_t *a)
{
    assistant_submission_t *r=&s->ai_submission;
    if(!ai_submission_token(a->token)||!a->answer||!a->params)return;
    char *version=ai_panel_edit_string(a->params,"draftVersion");
    char *attempt=ai_panel_edit_string(a->params,"attempt");
    if(!ai_submission_token(version)||!ai_submission_token(attempt)){free(version);free(attempt);return;}
    int same=!strcmp(a->token,r->id);
    if(r->phase==AI_SUBMIT_SAVING||r->phase==AI_SUBMIT_CHECK||
       (same&&(r->phase==AI_SUBMIT_SAVED||strcmp(version,r->version)||!strcmp(attempt,r->attempt)))){
        free(version);free(attempt);return;
    }
    if(!same){
        memset(r,0,sizeof(*r));
        strcpy_s(r->id,sizeof(r->id),a->token);
        strcpy_s(r->version,sizeof(r->version),version);
        char *mode=ai_panel_edit_string(a->params,"mode");
        r->operation=mode&&!strcmp(mode,"operation");free(mode);
    }
    strcpy_s(r->attempt,sizeof(r->attempt),attempt);free(version);free(attempt);
    r->phase=AI_SUBMIT_SAVING;r->message=NULL;
    if(!a->answer[strspn(a->answer," \r\n\t")]||strlen(a->answer)>UI_AI_MAX_INPUT){
        r->phase=AI_SUBMIT_REJECTED;r->message="请输入消息，或缩短超过上限的内容。";return;
    }
    if(r->operation){
        char *history=ai_panel_edit_string(a->params,"history");
        int incompatible=s->ai_attachment_count||(history&&strcmp(history,"[]"));free(history);
        if(incompatible){r->phase=AI_SUBMIT_REJECTED;r->message="代操作只使用本次消息和所指应用。请先取消历史引用及附件。";return;}
        if(!same||!r->count)ai_operation_resolve(s,a->answer,r);
    }else if(!same||!r->count)ai_context_resolve(s,a->answer,r);
    if(r->count>1&&!r->choice){
        uint64_t choice=same?read_id(a->panel):0;
        if(!choice||choice>r->count){r->phase=AI_SUBMIT_CHOOSE;return;}
        r->choice=(unsigned)choice;
    }else if(r->count==1)r->choice=1;
    if(r->message){r->phase=AI_SUBMIT_REJECTED;return;}
    ui_status_t status=ai_assistant_propose(s,a,r->choice?&r->choices[r->choice-1]:NULL,0);
    if(status){
        r->phase=r->run[0]?AI_SUBMIT_CHECK:AI_SUBMIT_REJECTED;
        if(!r->message)r->message=r->run[0]?"保存未能确认。草稿已保留，请先核对这条消息。":
            status==UI_STATUS_VALIDATION_FAILED&&r->choice?"所指对象已变化。请修改消息并重新选定对象。":
            status==UI_STATUS_LIMIT_EXCEEDED?"服务暂忙或消息内容超过限制，草稿已保留。":
            status==UI_STATUS_CANCELLED?"保存服务尚未就绪，草稿已保留。":"消息未保存，草稿已保留。";
        if(r->operation&&!r->run[0])r->count=r->choice=0;
    }
}

static int ai_caption_visible(const ui_element_presentation_t *p,const char *text)
{
    return p->visible&&p->text_utf8&&!strcmp(p->text_utf8,text)&&!p->text_overflow&&
        p->rect.width>0&&p->rect.height>0&&p->clip.width==p->rect.width&&p->clip.height==p->rect.height;
}

static ui_status_t ai_assistant_native_submit(void *data)
{
    host_window_t *s=data;
    assistant_submission_t *r=&s->ai_submission;
    if(!s->ai_unified||s->exiting||!assistant_visible(s)||!s->ai_display_valid||
       s->ai_projection_rendered!=s->ai_projection_generation||!ai_projection_marker(s)||
       r->phase==AI_SUBMIT_SAVING||r->phase==AI_SUBMIT_CHECK)return UI_STATUS_PERMISSION_DENIED;
    ui_element_presentation_t p={0};p.size=sizeof(p);
    if(ui_web_view_get_presentation(s->view,"ai-draft-version",&p)||
       !ai_submission_token(p.text_utf8))return UI_STATUS_VALIDATION_FAILED;
    char version[65];strcpy_s(version,sizeof(version),p.text_utf8);
    if(r->native&&r->phase==AI_SUBMIT_SAVED&&!strcmp(version,r->version))return UI_STATUS_ALREADY_EXISTS;
    if(ui_web_view_get_presentation(s->view,"ai-input",&p)||!p.visible||!p.text_utf8||
       !p.text_utf8[strspn(p.text_utf8," \r\n\t")]||strlen(p.text_utf8)>UI_AI_MAX_INPUT)return UI_STATUS_VALIDATION_FAILED;
    char *input=_strdup(p.text_utf8);if(!input)return UI_STATUS_OUT_OF_MEMORY;
    GUID guid;char nonce[33];
    for(int i=s->ai_chat_id[0]?1:0;i<2;++i){
        if(FAILED(CoCreateGuid(&guid))){free(input);return UI_STATUS_PLATFORM_ERROR;}
        snprintf(nonce,sizeof(nonce),"%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x",
            (unsigned long)guid.Data1,guid.Data2,guid.Data3,guid.Data4[0],guid.Data4[1],guid.Data4[2],guid.Data4[3],
            guid.Data4[4],guid.Data4[5],guid.Data4[6],guid.Data4[7]);
        if(!i)strcpy_s(s->ai_chat_id,33,nonce);
    }
    memset(r,0,sizeof(*r));r->native=1;r->phase=AI_SUBMIT_SAVING;
    snprintf(r->id,sizeof(r->id),"%s-%.30s",s->ai_chat_id,nonce);
    strcpy_s(r->version,sizeof(r->version),version);
    ui_status_t status=UI_STATUS_VALIDATION_FAILED;
    assistant_context_choice_t context={0};char caption[640];
    int revise=ai_assistant_can_revise(s);
    int with_context=0;
    if(revise)strcpy_s(caption,sizeof(caption),assistant_revision_caption);
    else with_context=ai_composer_scope(s,&context,caption);
    char history[128]="[]",params[160];
    if(!revise&&!with_context)ai_chat_quote(s,history,caption);
    r->message="发送范围已变化。请核对当前对象，本次消息仍在输入框。";
    char proof[65];
    if(context.ambiguous||!ai_context_proof(&context,proof)||ui_web_view_get_presentation(s->view,"ai-object-proof",&p)||strcmp(p.text_utf8,proof))goto done;
    if(ui_web_view_get_presentation(s->view,"ai-turn-proof",&p)||strcmp(p.text_utf8,history))goto done;
    if(s->view->input_instance!=ui_workspace_active(s->workspace)||
       ui_web_view_get_presentation(s->view,"ai-native-scope",&p)||
       (caption[0]?(!p.text_utf8||strcmp(p.text_utf8,caption)):p.visible))goto done;
    if(caption[0]&&!ai_caption_visible(&p,caption)){
        r->message="请展开窗口，核对完整的发送范围后再试。本次消息仍在输入框。";goto done;
    }
    if(ui_web_view_get_presentation(s->view,"ai-work-proof",&p)||!p.text_utf8||
       strcmp(p.text_utf8,context.include_adopted?context.adopted_source:"none"))goto done;
    if(revise&&!ai_assistant_draft_displayed(s))goto done;
    for(unsigned i=0;!revise&&i<s->ai_attachment_count;++i){
        assistant_attachment_t *f=&s->ai_attachments[i];char id[40],attachment_caption[400];
        snprintf(id,sizeof(id),"ai-attachment-label-%u",i);
        snprintf(attachment_caption,sizeof(attachment_caption),"附件 · %s",f->name);
        if(ui_web_view_get_presentation(s->view,id,&p)||!ai_caption_visible(&p,attachment_caption)){
            r->message="附件显示已变化。请核对附件，本次消息仍在输入框。";goto done;
        }
    }
    r->message=NULL;
    snprintf(params,sizeof(params),"{\"history\":\"%s\"}",history);
    host_action_t action={0};action.token=r->id;action.answer=input;action.params=params;
    if(revise){
        status=ui_ai_assistant_revise_draft(s->ai,s->ai_run,s->ai_draft_generation,input);
        if(!status){r->phase=AI_SUBMIT_SAVED;strcpy_s(r->run,65,s->ai_run);}
    }else{
        status=ai_assistant_propose(s,&action,with_context?&context:NULL,0);
        if(!status){
            strcpy_s(s->ai_chat_last,65,s->ai_run);s->ai_chat_excluded[0]=0;
            ai_assistant_attachments_clear(s);
            if(!strcmp(s->ai_excluded_adopted,context.adopted_source))s->ai_excluded_adopted[0]=0;
        }
    }
done:
    if(status){
        r->phase=r->run[0]?AI_SUBMIT_CHECK:AI_SUBMIT_REJECTED;
        if(!r->message)r->message=r->run[0]?"保存未能确认，请先核对这条消息。":
            status==UI_STATUS_LIMIT_EXCEEDED?"消息超过当前任务限制，原文已保留。":"消息未保存，原文已保留。";
    }
    schedule_refresh(s);
    free(input);return status;
}
