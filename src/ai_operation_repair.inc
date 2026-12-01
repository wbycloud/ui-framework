/* One local edit shape. The ordinary parser never uses this path. */
static size_t ao_repair_trim(const char *text,size_t end)
{
    while(end&&strchr(" \r\n\t",text[end-1]))--end;
    return end;
}

static size_t ao_repair_key(const char *text,size_t opening,const char *key)
{
    size_t end=ao_repair_trim(text,opening),length=strlen(key);
    if(!end||text[end-1]!=':')return SIZE_MAX;
    end=ao_repair_trim(text,end-1);
    return end>=length&&!memcmp(text+end-length,key,length)?end-length:SIZE_MAX;
}

static void ao_repair_insert(const char *source,size_t length,size_t offset,char *candidate)
{
    memcpy(candidate,source,offset);
    candidate[offset]='}';
    memcpy(candidate+offset+1,source+offset,length-offset+1);
}

static char *ao_repair_candidate(const char *source,size_t *insertion)
{
    size_t length=strlen(source),stack[16],positions[16],depth=0,count=0;
    if(!length||length>=AO_PLAN_BYTES)return NULL;
    yyjson_doc *original=yyjson_read(source,length,0);
    if(original){yyjson_doc_free(original);return NULL;}
    int quoted=0;
    for(size_t i=0;i<length;++i){
        char c=source[i];
        if(quoted){
            if(c=='\\')++i;
            else if(c=='"')quoted=0;
        }else if(c=='"')quoted=1;
        else if(c=='{'||c=='['){
            if(depth==sizeof(stack)/sizeof(*stack))return NULL;
            stack[depth++]=i;
        }else if(c=='}'||c==']'){
            if(!depth||source[stack[depth-1]]!=(c=='}'?'{':'['))break;
            if(c==']'&&depth==6&&source[stack[1]]=='['&&source[stack[4]]=='{'&&
               ao_repair_key(source,stack[1],"\"actions\"")!=SIZE_MAX&&
               ao_repair_key(source,stack[3],"\"parameters\"")!=SIZE_MAX&&
               ao_repair_key(source,stack[5],"\"value\"")==stack[4]+1+
                   strspn(source+stack[4]+1," \r\n\t")){
                if(count==sizeof(positions)/sizeof(*positions))return NULL;
                positions[count++]=i+1;
            }
            --depth;
        }
    }
    size_t offset=0;
    char candidate[AO_PLAN_BYTES+1];
    for(size_t i=0;i<count;++i){
        ao_repair_insert(source,length,positions[i],candidate);
        yyjson_doc *parsed=yyjson_read(candidate,length+1,0);
        if(!parsed)continue;
        yyjson_doc_free(parsed);
        if(offset)return NULL;
        offset=positions[i];
    }
    if(!offset)return NULL;
    ao_repair_insert(source,length,offset,candidate);
    char *canonical=NULL;size_t bytes=0;
    if(ui_cap_json_canonicalize(candidate,length+1,&canonical,&bytes)||bytes>AO_PLAN_BYTES){
        free(canonical);return NULL;
    }
    *insertion=offset;
    return canonical;
}

static int ao_repair_conforms(yyjson_val *schema_value,const char *value)
{
    char *schema=yyjson_val_write(schema_value,0,NULL);
    int ok=schema&&value&&!ui_cap_json_validate(schema,value,strlen(value));
    free(schema);return ok;
}

static int ao_repair_valid(ui_ai_service_t *s,ai_run_t *r,const char *candidate)
{
    as_run_t *a=r->model->assistant;
    yyjson_doc *document=yyjson_read(candidate,strlen(candidate),0);
    yyjson_doc *scope=yyjson_read(a->scope,strlen(a->scope),0);
    yyjson_val *plan=yyjson_doc_get_root(document),*spec=yyjson_doc_get_root(scope);
    yyjson_val *writes=yyjson_obj_get(plan,"actions"),*read=yyjson_obj_get(spec,"observe");
    yyjson_val *goal=yyjson_obj_get(plan,"goal"),*expected=yyjson_obj_get(yyjson_obj_get(goal,"equals"),"value");
    int ok=expected&&yyjson_arr_size(writes)==1&&ao_validate_plan(plan,spec)&&ao_current(s,r);
    yyjson_val *row;size_t i,n;
    yyjson_arr_foreach(yyjson_obj_get(plan,"observations"),i,n,row){
        if(!ok)break;
        char *params=yyjson_val_write(yyjson_obj_get(row,"parameters"),0,NULL);
        ok=ao_repair_conforms(yyjson_obj_get(read,"input_schema"),params);
        free(params);
    }
    if(ok){
        yyjson_val *write=yyjson_arr_get(writes,0);
        yyjson_val *cap=ao_find(yyjson_obj_get(spec,"actions"),"capability",ag_str(write,"capability"));
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *bound=d?ao_parameters(d,yyjson_obj_get(write,"parameters"),NULL):NULL;
        char *params=bound?yyjson_mut_val_write(bound,0,NULL):NULL;
        ok=ao_repair_conforms(yyjson_obj_get(cap,"input_schema"),params);
        free(params);yyjson_mut_doc_free(d);
    }
    if(ok){
        const char *field=ag_str(goal,"field");
        if(yyjson_equals_str(yyjson_obj_get(yyjson_obj_get(read,"fields"),field),"count"))
            ok=yyjson_is_uint(expected);
        else{
            ui_app_instance_info_t app;char *description=NULL;
            ok=!ag_app(s,&a->targets[0],&app)&&
                !ui_capability_describe(app.host,ag_str(read,"capability"),&description);
            yyjson_doc *d=ok?yyjson_read(description,strlen(description),0):NULL;
            yyjson_val *properties=yyjson_obj_get(yyjson_obj_get(yyjson_doc_get_root(d),"output_schema"),"properties");
            char *value=yyjson_val_write(expected,0,NULL);
            ok=d&&ao_repair_conforms(yyjson_obj_get(properties,field),value);
            free(value);yyjson_doc_free(d);ui_capability_release(description);
        }
        if(yyjson_obj_get(goal,"progress")&&!yyjson_is_uint(expected))ok=0;
    }
    yyjson_doc_free(document);yyjson_doc_free(scope);
    return ok;
}

static yyjson_mut_val *ao_repair_details(yyjson_mut_doc *d,as_run_t *a)
{
    as_operation_t *op=a->operation;
    yyjson_doc *plan=yyjson_read(op->plan,strlen(op->plan),0);
    yyjson_mut_val *row=plan?yyjson_mut_obj(d):NULL;
    int ok=row&&yyjson_mut_obj_add_strcpy(d,row,"source_run",op->repair_source)&&
        yyjson_mut_obj_add_strcpy(d,row,"original_sha256",op->repair_digest)&&
        yyjson_mut_obj_add_uint(d,row,"expires_at_monotonic_ms",a->until)&&
        yyjson_mut_obj_add_uint(d,row,"inserted_at_utf8_byte",op->repair_offset)&&
        yyjson_mut_obj_add_str(d,row,"inserted","}")&&
        yyjson_mut_obj_add_strcpy(d,row,"before",op->repair_before)&&
        yyjson_mut_obj_add_strcpy(d,row,"after",op->repair_after)&&
        yyjson_mut_obj_add_val(d,row,"plan",yyjson_val_mut_copy(d,yyjson_doc_get_root(plan)));
    yyjson_doc_free(plan);return ok?row:NULL;
}

static ui_status_t ao_repair_disclosure(ai_run_t *r,char **out)
{
    as_run_t *a=r->model->assistant;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL,*details=root?ao_repair_details(d,a):NULL;
    if(details&&yyjson_mut_obj_add_uint(d,root,"version",1)&&
       yyjson_mut_obj_add_strcpy(d,root,"run_id",r->id)&&
       yyjson_mut_obj_add_strcpy(d,root,"binding_hash",r->model->binding)&&
       yyjson_mut_obj_add_strcpy(d,root,"fixed_targets",r->targets_json)&&
       yyjson_mut_obj_add_strcpy(d,root,"user_goal",r->input)&&
       yyjson_mut_obj_add_uint(d,root,"actions_limit",a->operation->limit)&&
       yyjson_mut_obj_add_uint(d,root,"requests_limit",a->policy.requests)&&
       yyjson_mut_obj_add_val(d,root,"operation_repair",details)){
        yyjson_mut_doc_set_root(d,root);
        *out=yyjson_mut_write(d,YYJSON_WRITE_PRETTY,NULL);
    }
    yyjson_mut_doc_free(d);return *out?UI_STATUS_OK:UI_STATUS_OUT_OF_MEMORY;
}

static int ao_repair_source(ui_ai_service_t *s,ai_run_t *r)
{
    am_run_t *m=r?r->model:NULL;
    as_run_t *a=m?m->assistant:NULL;as_operation_t *op=a?a->operation:NULL;
    if(!op||m->recovered||op->repair_source[0]||!r->terminal||!r->committed||!a->stopped||
       (a->composer_send&&op->preview)||
       strcmp(r->outcome,"failed")||strcmp(r->error,"operation_invalid_response")||r->graph||
       op->phase!=AO_GOAL||op->attempted||op->committed||a->used!=1||m->ordinal!=1||
       !m->confirmation_saved||!m->net.finished||!m->net.response_complete||
       a->fee_unknown||a->estimated||a->control!=AS_CONTROL_AI||!a->until||ai_now(s)>=a->until||
       s->phase!=UI_AI_READY||s->close_requested||s->store_failed||!s->model_config||
       s->model_config->revision!=m->revision||!as_policy_ready(&a->policy))return 0;
    const as_ticket_t *ticket=&a->tickets[0];
    return ticket->entered&&ticket->ended&&ticket->priced&&!ticket->unknown;
}

static void ao_repair_preview(as_operation_t *op,const char *source,size_t offset)
{
    size_t start=offset>48?offset-48:0,end=strlen(source);
    if(end-offset>48)end=offset+48;
    while(((unsigned char)source[start]&0xc0)==0x80)++start;
    while(((unsigned char)source[end]&0xc0)==0x80)--end;
    memcpy(op->repair_before,source+start,end-start);
    op->repair_before[end-start]=0;
    memcpy(op->repair_after,source+start,offset-start);
    op->repair_after[offset-start]='}';
    memcpy(op->repair_after+offset-start+1,source+offset,end-offset);
    op->repair_after[end-start+1]=0;
}

ui_status_t ui_ai_assistant_repair_propose(ui_ai_service_t *s,const char *id,char out[65])
{
    if(out)out[0]=0;
    if(!ai_ui(s)||!out||!ai_id(id))return UI_STATUS_INVALID_ARGUMENT;
    ++s->methods;
    EnterCriticalSection(&s->lock);
    int slot=ai_find(s,id);ai_run_t *source=slot<0?NULL:&s->runs[slot];
    int eligible=ao_repair_source(s,source);
    if(eligible)++source->refs;
    LeaveCriticalSection(&s->lock);
    if(!eligible){--s->methods;return UI_STATUS_PERMISSION_DENIED;}

    as_run_t *original=source->model->assistant,*a=NULL;
    ui_status_t status=UI_STATUS_VALIDATION_FAILED;
    ui_cap_target_t target=source->targets[0];
    uint64_t revision=source->model->revision;
    char identity[96],client[65],*input=NULL,*projection=NULL;
    size_t offset=0;
    char *candidate=ao_repair_candidate(original->response,&offset);
    if(candidate&&ao_repair_valid(s,source,candidate)&&ao_preflight(s,source)){
        status=UI_STATUS_OUT_OF_MEMORY;
        a=calloc(1,sizeof(*a));
        yyjson_doc *plan=yyjson_read(source->plan,strlen(source->plan),0);
        const char *fields=yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(plan),"projection"));
        if(fields)projection=ai_copy(fields);
        yyjson_doc_free(plan);
        input=ai_copy(source->input);
        if(a){
            a->scope=ai_copy(original->scope);a->attachments=ai_copy("[]");
            a->operation=calloc(1,sizeof(*a->operation));
        }
        if(a&&a->scope&&a->attachments&&a->operation&&input&&projection){
            as_operation_t *op=a->operation;
            strcpy_s(op->id,sizeof(op->id),original->operation->id);
            strcpy_s(op->registration_hash,sizeof(op->registration_hash),original->operation->registration_hash);
            strcpy_s(op->revision,sizeof(op->revision),original->operation->revision);
            strcpy_s(op->repair_source,sizeof(op->repair_source),source->id);
            strcpy_s(op->plan,sizeof(op->plan),candidate);
            op->check_readiness=original->operation->check_readiness;op->limit=1;op->repair_offset=offset;
            ao_repair_preview(op,original->response,offset);
            a->targets[0]=original->targets[0];a->target_count=1;a->until=original->until;
            a->policy=original->policy;a->policy.requests=0;a->policy.budget=0;
            snprintf(identity,sizeof(identity),"operation-repair:%s",source->id);
            status=ui_cap_hash_bytes(identity,strlen(identity),client);
            if(!status)status=ui_cap_hash_bytes(original->response,strlen(original->response),op->repair_digest);
        }
    }
    free(candidate);
    EnterCriticalSection(&s->lock);
    if(!status&&!ao_repair_source(s,source))status=UI_STATUS_PERMISSION_DENIED;
    --source->refs;
    LeaveCriticalSection(&s->lock);
    if(!status){
        ui_ai_real_task_t task={0};task.size=sizeof(task);task.version=1;
        task.client_request_id=client;task.input_utf8=input;task.profile_id="deepseek";
        task.profile_revision=revision;task.targets=&target;task.target_count=1;
        task.history_selection_json="[]";task.disclosure_projection_json=projection;
        status=as_submit_prepared(s,NULL,&task,a,out);a=NULL;
    }
    as_free(s,a);free(input);free(projection);--s->methods;return status;
}
