int ui_ai_preview_active(ui_ai_service_t *s,uint64_t instance)
{
    int active=0;
    EnterCriticalSection(&s->lock);
    for(int i=0;s->phase==UI_AI_READY&&!s->store_failed&&i<AI_RUNS&&!active;++i){
        ai_run_t *r=&s->runs[i];
        if(r->terminal||r->cancel||r->target_count!=1||r->targets[0].instance_id!=instance||!r->model)continue;
        as_run_t *a=r->model->assistant;
        if(!a||!a->composer_send||a->stopped||a->control!=AS_CONTROL_AI)continue;
        as_operation_t *op=a->operation;
        active=op&&op->preview&&(op->phase==AO_OBSERVE||op->phase==AO_VISUAL||
            op->phase==AO_REVIEW||op->phase==AO_NEXT||op->phase==AO_APPLY||op->phase==AO_VERIFY);
    }
    LeaveCriticalSection(&s->lock);
    return active;
}

static ui_status_t ao_render_draft(ui_ai_service_t *s,ai_run_t *r,yyjson_val *plan,yyjson_val *facts)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    yyjson_val *actions=yyjson_obj_get(plan,"actions"),*action=yyjson_arr_get(actions,0);
    if(yyjson_arr_size(actions)!=1||op->draft_generation==UINT64_MAX)return UI_STATUS_VALIDATION_FAILED;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *bound=d?ao_parameters(d,yyjson_obj_get(action,"parameters"),facts):NULL;
    char *parameters=bound?yyjson_mut_val_write(bound,0,NULL):NULL;
    char *next=yyjson_val_write(plan,0,NULL);
    ui_status_t status=UI_STATUS_VALIDATION_FAILED;
    void *png=NULL;size_t bytes=0;char hash[65];ui_app_instance_info_t app;
    if(parameters&&next&&strlen(next)<=AO_PLAN_BYTES&&as_current(s,r)&&ao_preflight(s,r)&&!ag_app(s,&a->targets[0],&app)){
        ui_ai_operation_preview_request_t request={0};request.size=sizeof(request);request.version=1;
        request.target=&r->targets[0];request.run_id=r->id;request.capability_id=ag_str(action,"capability");
        request.parameters_json=parameters;request.generation=op->draft_generation+1;
        status=ui_cap_operation_preview(app.host,op->id,&request,&png,&bytes);
        if(!status)status=ui_cap_hash_bytes(png,bytes,hash);
    }
    EnterCriticalSection(&s->lock);
    if(!status){
        if(r->cancel||a->stopped||s->close_requested||s->store_failed||s->phase!=UI_AI_READY)
            status=UI_STATUS_CANCELLED;
        else if(bytes>UI_AI_MAX_BYTES-s->bytes+op->png_bytes)status=UI_STATUS_LIMIT_EXCEEDED;
        else{
            s->bytes=s->bytes-op->png_bytes+bytes;r->bytes=r->bytes-op->png_bytes+bytes;
            free(op->png);op->png=png;op->png_bytes=bytes;png=NULL;
            ++op->draft_generation;op->visual_check=UI_AI_DRAFT_UNCHECKED;op->question[0]=0;
            strcpy_s(op->draft_hash,sizeof(op->draft_hash),hash);
            strcpy_s(op->plan,sizeof(op->plan),next);
        }
    }
    LeaveCriticalSection(&s->lock);
    free(png);free(parameters);free(next);yyjson_mut_doc_free(d);return status;
}

static ui_status_t ao_enqueue_visual(ui_ai_service_t *s,ai_run_t *r,const char *instruction)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    if(!op->png||op->visual_error[0]||a->used>=a->policy.requests||!as_policy_ready(&a->policy)||
       a->fee_unknown||ai_now(s)>=a->until)return UI_STATUS_LIMIT_EXCEEDED;
    char *image=as_png_url(op->png,op->png_bytes);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *context=d?yyjson_mut_obj(d):NULL;
    int ok=image&&context&&
        yyjson_mut_obj_add_strcpy(d,context,"original_goal",r->input)&&
        yyjson_mut_obj_add_strcpy(d,context,"latest_adjustment",instruction)&&
        yyjson_mut_obj_add_strcpy(d,context,"draft_plan",op->plan)&&
        yyjson_mut_obj_add_strcpy(d,context,"fixed_operation",a->scope)&&
        yyjson_mut_obj_add_strcpy(d,context,"observed",op->facts)&&ao_add_adopted_context(d,context,op);
    char *text=ok?yyjson_mut_val_write(context,0,NULL):NULL;
    yyjson_mut_val *items=text?yyjson_mut_arr(d):NULL;
    ok=items&&as_native_input(d,items,a,text,image);
    char *frame=ok?yyjson_mut_val_write(items,0,NULL):NULL;
    ui_status_t status=UI_STATUS_LIMIT_EXCEEDED;
    if(frame&&strlen(frame)<AI_CONTEXT-4096u){
        EnterCriticalSection(&s->lock);
        status=UI_STATUS_CANCELLED;
        if(!r->cancel&&!a->stopped&&!s->close_requested&&!s->store_failed&&s->phase==UI_AI_READY&&
           a->control==AS_CONTROL_AI&&r->graph&&!r->graph->confirmed){
            strcpy_s(a->frame_input,sizeof(a->frame_input),frame);a->frame=AO_VISUAL_FRAME;a->node=0;
            if(instruction!=op->visual_instruction)
                strcpy_s(op->visual_instruction,sizeof(op->visual_instruction),instruction);
            a->response[0]=0;op->phase=AO_VISUAL;op->visual_check=UI_AI_DRAFT_CHECKING;op->question[0]=0;
            r->graph->needs_scope=0;ag_dirty(r->graph);
            a->stage=AS_FRAME_QUEUED;(void)ai_start_locked(s);status=UI_STATUS_OK;
        }
        LeaveCriticalSection(&s->lock);
    }
    free(frame);free(text);free(image);yyjson_mut_doc_free(d);return status;
}

static void ao_show_unchecked(ui_ai_service_t *s,ai_run_t *r)
{
    as_operation_t *op=r->model->assistant->operation;
    op->visual_check=UI_AI_DRAFT_UNCHECKED;
    strcpy_s(op->visual_note,sizeof(op->visual_note),op->visual_error[0]?
        "图像检查请求未发送。仍可查看并采用当前草图。":"草图已生成，图像检查未完成。");
    ao_review(s,r);
}

static void ao_visual_reply(ui_ai_service_t *s,ai_run_t *r,yyjson_val *spec,yyjson_val *previous)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    char *canonical=NULL;size_t length=0;
    if(strlen(a->response)>AO_PLAN_BYTES||
       ui_cap_json_canonicalize(a->response,strlen(a->response),&canonical,&length)||length>AO_PLAN_BYTES){
        free(canonical);ao_show_unchecked(s,r);return;
    }
    yyjson_doc *d=yyjson_read(canonical,length,0);yyjson_val *reply=yyjson_doc_get_root(d);
    const char *note=ag_str(reply,"visual");yyjson_val *plan=yyjson_obj_get(reply,"plan");
    yyjson_doc *expanded=NULL;
    if(yyjson_obj_get(plan,"action")){
        const char *target=ag_str(yyjson_arr_get(yyjson_obj_get(previous,"actions"),0),"readback");
        char *full=ao_compact_plan(plan,spec,target);
        if(full&&strlen(full)<=AO_PLAN_BYTES)expanded=yyjson_read(full,strlen(full),0);
        plan=yyjson_doc_get_root(expanded);free(full);
    }
    int described=yyjson_obj_size(reply)==2&&ai_text(note,1024,0)&&strlen(note)==yyjson_get_len(yyjson_obj_get(reply,"visual"));
    if(described&&yyjson_is_true(yyjson_obj_get(reply,"keep"))){
        strcpy_s(op->visual_note,sizeof(op->visual_note),note);op->visual_check=UI_AI_DRAFT_CHECKED;
        ao_review(s,r);
    }else if(described&&ao_validate_plan(plan,spec)&&
             yyjson_equals(yyjson_obj_get(plan,"observations"),yyjson_obj_get(previous,"observations"))){
        yyjson_doc *evidence=yyjson_read(op->facts,strlen(op->facts),0);
        yyjson_val *facts=yyjson_doc_get_root(evidence);
        if(!facts||!ao_require_parameters(s,r,spec,plan,facts)||
           ao_render_draft(s,r,plan,facts)||ao_enqueue_visual(s,r,op->visual_instruction)){
            if(!a->stopped&&!r->cancel)ao_show_unchecked(s,r);
        }
        yyjson_doc_free(evidence);
    }else if(ao_single_question(op,reply)){
        op->visual_check=UI_AI_DRAFT_UNCHECKED;ao_review(s,r);
    }else ao_show_unchecked(s,r);
    yyjson_doc_free(expanded);yyjson_doc_free(d);free(canonical);
}

ui_status_t ui_ai_assistant_get_draft(ui_ai_service_t *s,const char *id,
    ui_ai_assistant_draft_t *info,void *png,size_t capacity)
{
    if(!ai_ui(s)||!ai_id(id)||!info||info->size<sizeof(*info)||info->version!=1)return UI_STATUS_INVALID_ARGUMENT;
    EnterCriticalSection(&s->lock);
    int at=ai_find(s,id);ai_run_t *r=at<0?NULL:&s->runs[at];
    as_operation_t *op=r&&r->model&&r->model->assistant?r->model->assistant->operation:NULL;
    ui_status_t status=UI_STATUS_NOT_FOUND;
    if(op&&op->png){
        info->png_bytes=op->png_bytes;info->generation=op->draft_generation;
        info->visual_check=r->terminal&&op->visual_check==UI_AI_DRAFT_CHECKING?UI_AI_DRAFT_UNCHECKED:op->visual_check;
        strcpy_s(info->sha256,sizeof(info->sha256),op->draft_hash);
        status=png&&capacity<op->png_bytes?UI_STATUS_LIMIT_EXCEEDED:UI_STATUS_OK;
        if(!status&&png)memcpy(png,op->png,op->png_bytes);
    }
    LeaveCriticalSection(&s->lock);return status;
}

ui_status_t ui_ai_assistant_revise_draft(ui_ai_service_t *s,const char *id,uint64_t generation,
    const char *instruction)
{
    if(!ai_ui(s)||!ai_id(id)||!generation||!ai_text(instruction,UI_AI_MAX_INPUT,0))return UI_STATUS_INVALID_ARGUMENT;
    if(!s->assistant_send_gesture)return UI_STATUS_PERMISSION_DENIED;
    s->assistant_send_gesture=0;
    ++s->methods;EnterCriticalSection(&s->lock);
    int at=ai_find(s,id);ai_run_t *r=at<0?NULL:&s->runs[at];
    as_run_t *a=r&&r->model?r->model->assistant:NULL;as_operation_t *op=a?a->operation:NULL;
    int valid=op&&op->png&&op->draft_generation==generation&&op->phase==AO_REVIEW&&
        !r->terminal&&!r->cancel&&!a->stopped&&s->active==at&&r->graph&&!r->graph->confirmed&&
        r->graph->persisted==r->graph->version;
    if(valid)++r->refs;
    LeaveCriticalSection(&s->lock);
    ui_status_t status=UI_STATUS_PERMISSION_DENIED;
    if(valid){
        if(as_current(s,r)&&ao_preflight(s,r))status=ao_enqueue_visual(s,r,instruction);
        EnterCriticalSection(&s->lock);--r->refs;LeaveCriticalSection(&s->lock);
    }
    --s->methods;return status;
}

ui_status_t ui_ai_assistant_discard_draft(ui_ai_service_t *s,const char *id,uint64_t generation)
{
    if(!ai_ui(s)||!ai_id(id)||!generation)return UI_STATUS_INVALID_ARGUMENT;
    ++s->methods;EnterCriticalSection(&s->lock);
    int at=ai_find(s,id);ai_run_t *r=at<0?NULL:&s->runs[at];
    as_run_t *a=r&&r->model?r->model->assistant:NULL;as_operation_t *op=a?a->operation:NULL;
    ui_status_t status=UI_STATUS_NOT_FOUND;
    if(op&&op->png&&op->draft_generation==generation){
        if(op->granted||(r->graph&&r->graph->confirmed))status=UI_STATUS_PENDING;
        else{
            if(!r->terminal){r->cancel=1;r->cancel_at=ai_now(s);(void)ai_start_locked(s);}
            s->bytes-=op->png_bytes;r->bytes-=op->png_bytes;
            free(op->png);op->png=NULL;op->png_bytes=0;op->draft_hash[0]=0;
            status=UI_STATUS_OK;
        }
    }
    LeaveCriticalSection(&s->lock);--s->methods;return status;
}
