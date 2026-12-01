/* Baseline repro: a conversational reply cannot satisfy a real edit goal. */
static int host_operation_red(host_window_t *s,const wchar_t *package)
{
    open_path(s,package);pump(s);
    uint64_t instance=ui_workspace_active(s->workspace);
    if(!instance){CHECK(instance);CHECK(close_host(s));return 2;}
    unsigned before=failures;
    cell_expect(s,instance,"42","doc-1");
    if(failures!=before){CHECK(close_host(s));return 2;}
    const char *claim="指定单元格已经改为已复核。";
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *responses=yyjson_mut_arr(d);
    yyjson_mut_doc_set_root(d,responses);char *wire=general_wire(claim,0);
    CHECK(wire&&yyjson_mut_arr_add_strcpy(d,responses,wire));free(wire);
    char *script=yyjson_mut_write(d,0,NULL);yyjson_mut_doc_free(d);
    CHECK(script&&ui_ai_model_fixture(s->ai,1,script)==UI_STATUS_OK);free(script);
    CHECK(ui_ai_model_fixture(s->ai,5,"operation-isolated-model")==UI_STATUS_OK);
    CHECK(host_daily_propose(s,"把指定单元格改为已复核，再读回核对。",1));
    CHECK(host_general_binding(s,0));
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    CHECK(model_wait(s,"\"outcome\":\"completed\""));
    CHECK(host_general_wait(s,claim));
    CHECK(s->ai->model_config->requests==1&&model_wait(s,"\"tool_calls\":0"));
    yyjson_doc *response=host_daily_json(s->ai->model_config->fixture_body);
    yyjson_val *tools=yyjson_obj_get(yyjson_doc_get_root(response),"tools");
    CHECK(yyjson_is_arr(tools)&&!yyjson_arr_size(tools));yyjson_doc_free(response);
    if(failures!=before){CHECK(close_host(s));return 2;}
    fprintf(stderr,"Red direct: conversational reply saved, zero tools. Now require the actual edit.\n");
    cell_expect(s,instance,"已复核","doc-2");
    CHECK(close_host(s));
    fprintf(stderr,"Operation red checks=%u failures=%u\n",checks,failures);
    return failures?1:0;
}

typedef struct operation_case {
    const char *plan,*expected;int eda,illegal;
    unsigned initial;LONG rounds;
} operation_case_t;

static int host_operation_reply(void *data,unsigned round,const char *body,char *out,size_t capacity)
{
    operation_case_t *c=data;const char *reply=c->plan;char *generated=NULL;
    yyjson_doc *request=host_daily_json(body),*context=NULL,*approval=NULL;
    yyjson_val *root=yyjson_doc_get_root(request),*tools=yyjson_obj_get(root,"tools"),*input=yyjson_obj_get(root,"input");
    int ok=yyjson_is_arr(tools)&&!yyjson_arr_size(tools);
    if(round==1){
        approval=host_daily_json(yyjson_get_str(yyjson_obj_get(yyjson_arr_get(input,0),"content")));
        ok=ok&&yyjson_is_str(yyjson_obj_get(yyjson_doc_get_root(approval),"operation_declaration"))&&
            (c->eda||!c->initial||strstr(body,c->expected)==NULL);
        fprintf(stderr,"Operation planner request=%u tools=0 verified_app_values_absent=%d\n",round,ok);
    }else{
        context=host_daily_json(yyjson_get_str(yyjson_obj_get(yyjson_arr_get(input,0),"content")));
        yyjson_val *evidence=yyjson_doc_get_root(context),*observations=yyjson_obj_get(evidence,"observations");
        yyjson_val *option=yyjson_arr_get(yyjson_obj_get(evidence,"permitted_actions"),0),*params=yyjson_obj_get(option,"parameters");
        const char *revision=yyjson_get_str(yyjson_obj_get(evidence,"revision"));
        const char *id=yyjson_get_str(yyjson_obj_get(option,"id"));
        const char *value=yyjson_get_str(yyjson_obj_get(params,"text"));
        unsigned count=(unsigned)yyjson_get_uint(yyjson_obj_get(yyjson_obj_get(observations,"document"),"objects"));
        ok=ok&&revision&&id&&yyjson_is_obj(params)&&yyjson_arr_size(input)==1;
        if(c->eda)ok=ok&&count==c->initial+round-2&&yyjson_obj_size(yyjson_obj_get(observations,"document"))==1&&
            !yyjson_obj_size(params)&&strstr(body,"operation_declaration")==NULL;
        else ok=ok&&value&&!strcmp(value,c->expected)&&
            (!yyjson_obj_get(observations,"source")||yyjson_equals_str(yyjson_obj_get(yyjson_obj_get(observations,"source"),"text"),c->expected));
        fprintf(stderr,"Operation next request=%u revision=%s observed_%s=%s count=%u valid=%d\n",round,
            revision?revision:"",c->eda?"count":"value",value?value:"",count,ok);
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *o=d?yyjson_mut_obj(d):NULL;
        if(ok&&o){
            yyjson_mut_doc_set_root(d,o);
            ok=yyjson_mut_obj_add_strcpy(d,o,"revision",revision)&&yyjson_mut_obj_add_strcpy(d,o,"action",id)&&
                yyjson_mut_obj_add_val(d,o,"parameters",yyjson_val_mut_copy(d,params));
            if(ok&&c->illegal){
                yyjson_mut_val *p=yyjson_mut_obj_get(o,"parameters");
                ok=yyjson_mut_obj_put(p,yyjson_mut_str(d,"id"),yyjson_mut_str(d,"9007199254741002"));
            }
            if(ok)generated=yyjson_mut_write(d,0,NULL);
        }
        yyjson_mut_doc_free(d);reply=generated;
    }
    char *wire=ok&&reply?general_wire(reply,0):NULL;
    ok=wire&&strlen(wire)<capacity&&!strcpy_s(out,capacity,wire);
    free(wire);free(generated);yyjson_doc_free(approval);yyjson_doc_free(context);yyjson_doc_free(request);
    if(ok)InterlockedIncrement(&c->rounds);
    return ok;
}

typedef struct operation_seed {const char *params;uint64_t call;} operation_seed_t;

static ui_status_t host_operation_collect(const ui_cap_ui_context_t *ui,char *out,size_t capacity,size_t *length,void *data)
{
    (void)ui;const char *params=((operation_seed_t *)data)->params;*length=strlen(params);
    if(*length>=capacity)return UI_STATUS_LIMIT_EXCEEDED;
    memcpy(out,params,*length+1);return UI_STATUS_OK;
}

static void host_operation_notice(const ui_cap_ui_notice_t *notice,void *data)
{
    if(notice->call_id)((operation_seed_t *)data)->call=notice->call_id;
}

static int host_operation_seed(host_window_t *s,ui_host_t *host,const char *resource,const char *capability,const char *args,unsigned sequence)
{
    char menu[64];snprintf(menu,sizeof(menu),"operation-test-seed-%u",sequence);
    ui_menu_item_desc_t item={0};item.size=sizeof(item);item.id=menu;item.title=menu;item.menu_path="Test";item.command_id=capability;
    if(ui_host_register_menu_item(host,&item))return 0;
    ui_cap_ui_binding_desc_t d={0};d.size=sizeof(d);d.version=1;d.capability_id=capability;d.menu_item_id=menu;
    operation_seed_t seed={args,0};
    d.purpose=UI_CAP_UI_INVOKE;d.collect=host_operation_collect;d.observe=host_operation_notice;d.user_data=&seed;
    d.resource.size=sizeof(d.resource);d.resource.version=2;
    uint64_t binding=0;
    if(ui_capability_resource_ref_v2(host,resource,&d.resource)||ui_capability_ui_bind(host,&d,&binding))return 0;
    ui_status_t status=ui_ai_edit_fixture_manual(host,menu,&d);
    ui_cap_result_v2_t result={0};result.size=sizeof(result);result.version=2;
    ui_status_t read=UI_STATUS_NOT_FOUND;DWORD start=GetTickCount();
    while(!status&&seed.call){
        read=ui_capability_get_result_v2(host,seed.call,&result);
        if((!read&&result.state==UI_CAP_FINISHED)||GetTickCount()-start>=2000)break;
        pump(s);
    }
    int saved=!read&&result.state==UI_CAP_FINISHED&&result.outcome==UI_CAP2_OK;
    fprintf(stderr,"Operation seed %s admit=%d call=%llu result=%d state=%d outcome=%d code=%s\n",
        capability,status,(unsigned long long)seed.call,read,result.state,result.outcome,result.code);
    int consumed=seed.call&&!ui_capability_forget_v2(host,seed.call);
    return !ui_capability_ui_begin_unbind(host,binding)&&!ui_capability_ui_finish_unbind(host,binding)&&!status&&consumed&&saved;
}

static int host_operation_read(ui_host_t *host,int eda,const char *expected,unsigned count,unsigned number)
{
    ui_cap_target_t target={0};target.size=sizeof(target);target.version=1;
    const char *resource=eda?"eda.document":"state.document",*cap=eda?"eda.document.read":"state.cell.read";
    const char *params=eda?"{}":"{\"id\":\"9007199254741000\",\"column\":\"name\"}";
    uint64_t call=0;if(ui_capability_bind(host,resource,&target)||ui_capability_prepare(host,cap,&target,params,&call))return 0;
    ui_cap_result_t result={0};result.size=sizeof(result);result.version=1;
    ui_status_t dispatched=ui_capability_dispatch(host,call),received=ui_capability_get_result(host,call,&result);
    int ok=!dispatched&&!received&&result.outcome==UI_CAP_OK;
    yyjson_doc *d=ok?host_daily_json(result.output_json):NULL;yyjson_val *o=yyjson_doc_get_root(d);
    char revision[32];snprintf(revision,sizeof(revision),"doc-%u",number);
    const char *text=yyjson_get_str(yyjson_obj_get(o,"text"));yyjson_val *objects=yyjson_obj_get(o,"objects");
    ok=ok&&d&&yyjson_equals_str(yyjson_obj_get(o,"revision"),target.expected_revision)&&!strcmp(target.expected_revision,revision)&&
        (eda?(yyjson_is_arr(objects)&&yyjson_arr_size(objects)==count):(text&&!strcmp(text,expected)));
    fprintf(stderr,"Operation actual read %s revision=%s %s=%s count=%zu dispatch=%d result=%d outcome=%d\n",resource,target.expected_revision,
        eda?"objects":"text",text?text:"",yyjson_arr_size(objects),dispatched,received,result.outcome);
    yyjson_doc_free(d);return !ui_capability_forget(host,call)&&ok;
}

static int host_operation_table_ready(host_window_t *s,ui_host_t *host)
{
    DWORD start=GetTickCount();
    do{
        ui_cap_target_t target={0};target.size=sizeof(target);target.version=1;
        uint64_t call=0;
        if(!ui_capability_bind(host,"state.preferences",&target)&&
           !ui_capability_prepare(host,"state.preferences.read",&target,"{}",&call)){
            ui_cap_result_t result={0};result.size=sizeof(result);result.version=1;
            ui_status_t dispatched=ui_capability_dispatch(host,call),received=ui_capability_get_result(host,call,&result);
            yyjson_doc *d=!dispatched&&!received&&result.outcome==UI_CAP_OK?host_daily_json(result.output_json):NULL;
            int ready=yyjson_is_false(yyjson_obj_get(yyjson_doc_get_root(d),"io_pending"));
            yyjson_doc_free(d);
            if(ui_capability_forget(host,call))return 0;
            if(ready)return 1;
        }
        pump(s);
    }while(GetTickCount()-start<2000);
    return 0;
}

static int host_operation_restore(const wchar_t *identity,const wchar_t *repair_identity)
{
    char run[65];host_window_t restored={0};host_action_t select={0};
    if(wcslen(identity)!=64||!WideCharToMultiByte(CP_UTF8,0,identity,-1,run,sizeof(run),NULL,NULL))return 2;
    if(ui_framework_initialize()||!create_host(&restored,GetModuleHandleW(NULL))||!restored.ai)return 2;
    ui_ai_service_state_t state={0};state.size=sizeof(state);state.version=1;
    DWORD start=GetTickCount();
    do{pump(&restored);if(ui_ai_service_get_state(restored.ai,&state))break;}
    while(state.phase!=UI_AI_READY&&state.phase!=UI_AI_UNAVAILABLE&&GetTickCount()-start<5000);
    if(state.phase!=UI_AI_READY){
        fprintf(stderr,"Operation restart failed before READY phase=%d error=%s\n",state.phase,state.error);
        CHECK(state.phase==UI_AI_READY);restored.ai_exit_error_ack=1;CHECK(close_host(&restored));return 1;
    }
    select.action="ai-select";select.id=run;process_action(&restored,&select);
    start=GetTickCount();
    do{pump(&restored);}while(!restored.ai_stored_run&&restored.ai_query_pending&&GetTickCount()-start<5000);
    CHECK(restored.ai_stored_run&&strstr(restored.ai_stored_run,"已核对目标")&&strstr(restored.ai_stored_run,"operation_task"));
    CHECK(restored.ai->model_config&&restored.ai->model_config->requests==0&&host_daily_idle(&restored));
    char *preview=NULL;CHECK(ui_ai_assistant_get_disclosure(restored.ai,run,&preview)!=UI_STATUS_OK&&!preview);ui_ai_release(preview);
    if(repair_identity){
        char source[65]={0},fresh[65];CHECK(WideCharToMultiByte(CP_UTF8,0,repair_identity,-1,source,65,NULL,NULL)>0);
        yyjson_doc *saved=host_daily_json(restored.ai_stored_run);
        yyjson_val *graph=yyjson_obj_get(yyjson_doc_get_root(saved),"graph_record");
        CHECK(yyjson_equals_str(yyjson_obj_get(yyjson_obj_get(graph,"operation_task"),"repair_source"),source));
        CHECK(ui_ai_assistant_repair_propose(restored.ai,source,fresh)!=UI_STATUS_OK&&!fresh[0]);
        yyjson_doc_free(saved);
    }
    fprintf(stderr,"Operation restart pid=%lu record=%d query_error=%s\n",(unsigned long)GetCurrentProcessId(),restored.ai_stored_run!=NULL,
        restored.ai_query_error?restored.ai_query_error:"");
    CHECK(close_host(&restored));return failures?1:0;
}

static int host_operation_restart(const char *run,const char *source)
{
    wchar_t path[4096],identity[65],repair[65]={0},command[4300];STARTUPINFOW start={0};PROCESS_INFORMATION process={0};
    DWORD length=GetModuleFileNameW(NULL,path,(DWORD)(sizeof(path)/sizeof(*path)));start.cb=sizeof(start);
    if(!length||length>=sizeof(path)/sizeof(*path)||!MultiByteToWideChar(CP_UTF8,0,run,-1,identity,65)||
       (source&&!MultiByteToWideChar(CP_UTF8,0,source,-1,repair,65))||
       swprintf_s(command,sizeof(command)/sizeof(*command),L"\"%s\" operation-restore %s %s",path,identity,repair)<0)return 0;
    start.dwFlags=STARTF_USESTDHANDLES;start.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    start.hStdOutput=GetStdHandle(STD_OUTPUT_HANDLE);start.hStdError=GetStdHandle(STD_ERROR_HANDLE);
    if(!CreateProcessW(path,command,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&start,&process))return 0;
    DWORD code=0;int ok=WaitForSingleObject(process.hProcess,17000)==WAIT_OBJECT_0&&GetExitCodeProcess(process.hProcess,&code)&&!code;
    CloseHandle(process.hThread);CloseHandle(process.hProcess);return ok;
}

static ai_run_t *host_operation_pending(host_window_t *s,const char *run,unsigned requests)
{
    DWORD start=GetTickCount();
    do{
        pump(s);EnterCriticalSection(&s->ai->lock);
        int active=s->ai->active;ai_run_t *r=active>=0?&s->ai->runs[active]:NULL;
        int pending=r&&!strcmp(r->id,run)&&r->model&&r->model->net.started&&!r->model->net.finished&&
            s->ai->model_config->requests==requests;
        LeaveCriticalSection(&s->ai->lock);
        if(pending)return r;
    }while(GetTickCount()-start<5000);
    return NULL;
}

static int host_operation_check_draining(host_window_t *s,ai_run_t *r)
{
    DWORD start=GetTickCount();
    do{
        pump(s);EnterCriticalSection(&s->ai->lock);
        am_net_t *net=&r->model->net;ai_graph_t *graph=r->graph;
        int early=r->terminal||(graph&&graph->finishing);
        int observed=early||net->error;
        int held=!early&&net->started&&!net->finished&&r->refs&&r->model->body&&r->model->stream;
        LeaveCriticalSection(&s->ai->lock);
        if(observed){fprintf(stderr,"Operation pending stop early_final=%d inflight_retained=%d\n",early,held);return held;}
    }while(GetTickCount()-start<5000);
    return 0;
}

static int host_operation_memory(ui_host_t *host,int value,const char *revision)
{
    ui_cap_target_t target={0};target.size=sizeof(target);target.version=1;
    uint64_t call=0;if(ui_capability_bind(host,"memory.document",&target)||
        ui_capability_prepare(host,"memory.read",&target,"{}",&call))return 0;
    ui_cap_result_t result={0};result.size=sizeof(result);result.version=1;
    int ok=!ui_capability_dispatch(host,call)&&!ui_capability_get_result(host,call,&result)&&result.outcome==UI_CAP_OK;
    yyjson_doc *d=ok?host_daily_json(result.output_json):NULL;yyjson_val *root=yyjson_doc_get_root(d);
    yyjson_val *actual=yyjson_obj_get(root,"value");
    ok=ok&&yyjson_is_int(actual)&&yyjson_get_int(actual)==value&&
        yyjson_equals_str(yyjson_obj_get(root,"revision"),revision)&&!strcmp(target.expected_revision,revision);
    yyjson_doc_free(d);return !ui_capability_forget(host,call)&&ok;
}

static int host_operation_toggle_edit(host_window_t *s,ui_host_t *host)
{
    uint64_t id=ui_host_invoke(host,"memory.toggle_ai_edit","{}","application-menu");
    pump(s);return id!=0;
}

static int host_operation_parameter_run(host_window_t *s,const wchar_t *package,const wchar_t *mode)
{
    int bound=!wcscmp(mode,L"operation-parameters-bound");
    int missing=!wcscmp(mode,L"operation-parameters-missing");
    const char *input="把当前文档的值改为 42。";
    const char *path=bound?"/actions/0/parameters/witness_level":
        missing?"/actions/0/parameters/value":"/actions/0/parameters/witness/9/x3";
    char plan[2048];
    const char *parameters=bound?"\"value\":{\"value\":42},\"witness_level\":{\"from\":\"document\",\"field\":\"value\"}":
        missing?"\"witness_level\":{\"from\":\"document\",\"field\":\"value\"}":
        "\"value\":{\"value\":42},\"witness_level\":{\"from\":\"document\",\"field\":\"value\"},"
        "\"witness\":{\"value\":[{\"kind\":\"ellipse\"},{\"kind\":\"ellipse\"},{\"kind\":\"ellipse\"},"
        "{\"kind\":\"ellipse\"},{\"kind\":\"ellipse\"},{\"kind\":\"ellipse\"},{\"kind\":\"ellipse\"},"
        "{\"kind\":\"ellipse\"},{\"kind\":\"ellipse\"},{\"kind\":\"triangle\",\"x3\":7,\"y3\":8}]}";
    snprintf(plan,sizeof(plan),"{\"observations\":[{\"id\":\"document\",\"parameters\":{}}],"
        "\"actions\":[{\"id\":\"set\",\"capability\":\"memory.set\",\"readback\":\"document\",\"parameters\":{%s}}],"
        "\"goal\":{\"observation\":\"document\",\"field\":\"value\",\"equals\":{\"value\":42}}}",parameters);

    CHECK(SetEnvironmentVariableW(L"UI_TEST_OPERATION_PREFLIGHT",L"1"));
    open_path(s,package);pump(s);
    SetEnvironmentVariableW(L"UI_TEST_OPERATION_PREFLIGHT",NULL);
    uint64_t instance=ui_workspace_active(s->workspace);ui_app_instance_info_t app={0};
    CHECK(get_instance(s,instance,&app));if(!app.host)goto finish;
    CHECK(host_operation_toggle_edit(s,app.host)&&host_operation_memory(app.host,10,"r1"));
    char *wire=general_wire(plan,0);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *items=yyjson_mut_arr(d);
    yyjson_mut_doc_set_root(d,items);CHECK(wire&&yyjson_mut_arr_add_strcpy(d,items,wire));free(wire);
    char *script=yyjson_mut_write(d,0,NULL);yyjson_mut_doc_free(d);
    CHECK(script&&ui_ai_model_fixture(s->ai,1,script)==UI_STATUS_OK);free(script);
    CHECK(ui_ai_model_fixture(s->ai,5,"operation-parameters-isolated-model")==UI_STATUS_OK);
    if(failures)goto finish;
    click(s,"ai-operate");
    if(!host_daily_propose(s,input,1))goto finish;
    CHECK(host_general_binding(s,0));
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    click(s,"ai-range-close");
    if(failures)goto finish;

    DWORD start=GetTickCount();
    int terminal=0,review=0;
    do{
        pump(s);
        char *run=NULL,*assistant=NULL;
        if(!ui_ai_get_run(s->ai,s->ai_run,&run))terminal=strstr(run,"\"terminal\":true")!=NULL;
        if(!ui_ai_assistant_get(s->ai,s->ai_run,&assistant))review=strstr(assistant,"\"plan_waiting\":true")!=NULL;
        ui_ai_release(run);ui_ai_release(assistant);
    }while(!terminal&&!review&&GetTickCount()-start<5000);
    if(review){
        click(s,"ai-view-scope");
        char *preview=NULL;ui_status_t status=ui_ai_assistant_get_disclosure(s->ai,s->ai_run,&preview);
        fprintf(stderr,"Operation parameters stuck: terminal=%d review=%d disclosure=%d has_preview=%d requests=%u\n",
            terminal,review,status,preview!=NULL,s->ai->model_config->requests);
        ui_ai_release(preview);
    }
    CHECK(terminal&&!review);if(!terminal||review)goto finish;
    CHECK(model_wait(s,"\"error\":\"operation_parameter_invalid\"")&&host_daily_idle(s));
    CHECK(model_wait(s,bound?"\"tool_calls\":1":"\"tool_calls\":0"));
    CHECK(host_general_wait(s,path)&&host_general_wait(s,"\"attempted\":0"));
    start=GetTickCount();
    do{pump(s);}while(!host_daily_visible(s,"ai-operation-redraft","重新生成方案")&&GetTickCount()-start<5000);
    CHECK(host_daily_visible(s,"ai-status-line",path)&&host_daily_visible(s,"ai-operation-redraft","重新生成方案"));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    click(s,"ai-operation-redraft");
    CHECK(host_daily_visible(s,"ai-input",input)&&model_wait(s,"\"terminal\":true"));
    CHECK(s->ai->model_config->requests==1&&host_operation_memory(app.host,10,"r1"));
    fprintf(stderr,"Operation parameter rejected path=%s reads=%d requests=%u writes=0\n",
        path,bound,s->ai->model_config->requests);
finish:
    CHECK(close_host(s));printf("Operation parameter checks=%u failures=%u\n",checks,failures);return failures?1:0;
}

static int host_operation_repair_run(host_window_t *s,const wchar_t *package,const wchar_t *mode)
{
    int stale=!wcscmp(mode,L"operation-repair-stale");
    int stale_action=!wcscmp(mode,L"operation-repair-stale-action"),completed_ok=0;
    int invalid=!wcscmp(mode,L"operation-repair-bad-schema");
    const char *input="把当前文档的值改为 42。";
    char broken[1024],source[65]={0},candidate[65]={0};
    snprintf(broken,sizeof(broken),"{\"observations\":[{\"id\":\"document\",\"parameters\":{}}],"
        "\"actions\":[{\"id\":\"set\",\"capability\":\"memory.set\",\"readback\":\"document\","
        "\"parameters\":{\"witness\":{\"value\":[{\"kind\":\"%s\"}],\"value\":{\"value\":42}}}],"
        "\"goal\":{\"observation\":\"document\",\"field\":\"value\",\"equals\":{\"value\":42}}}",
        invalid?"invalid":"ellipse");
    CHECK(SetEnvironmentVariableW(L"UI_TEST_OPERATION_PREFLIGHT",L"1"));
    open_path(s,package);pump(s);
    SetEnvironmentVariableW(L"UI_TEST_OPERATION_PREFLIGHT",NULL);
    uint64_t instance=ui_workspace_active(s->workspace);ui_app_instance_info_t app={0};
    CHECK(get_instance(s,instance,&app));if(!app.host)goto finish;
    CHECK(host_operation_toggle_edit(s,app.host)&&host_operation_memory(app.host,10,"r1"));
    char *wire=general_wire(broken,0);
    const char *needle="\"status\":\"completed\",";
    const char *at=wire?strstr(wire,needle):NULL;
    CHECK(at);if(!at){free(wire);goto finish;}
    char completed[8192];
    snprintf(completed,sizeof(completed),"%.*s%s\"incomplete_details\":null,\"text\":{\"format\":{\"type\":\"json_object\"}},%s",
        (int)(at-wire),wire,needle,at+strlen(needle));free(wire);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *items=yyjson_mut_arr(d);
    yyjson_mut_doc_set_root(d,items);CHECK(yyjson_mut_arr_add_strcpy(d,items,completed));
    char *script=yyjson_mut_write(d,0,NULL);yyjson_mut_doc_free(d);
    CHECK(script&&ui_ai_model_fixture(s->ai,1,script)==UI_STATUS_OK);free(script);
    CHECK(ui_ai_model_fixture(s->ai,5,"operation-repair-isolated-model")==UI_STATUS_OK);
    if(failures)goto finish;
    click(s,"ai-operate");
    if(!host_daily_propose(s,input,1))goto finish;
    CHECK(host_general_binding(s,0));CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    click(s,"ai-range-close");
    CHECK(model_wait(s,"\"outcome\":\"failed\"")&&host_daily_idle(s));
    CHECK(host_general_wait(s,"operation_invalid_response")&&s->ai->model_config->requests==1);
    strcpy_s(source,65,s->ai_run);
    CHECK(host_operation_memory(app.host,10,"r1"));
    DWORD start=GetTickCount();
    do{pump(s);}while(!host_daily_visible(s,"ai-operation-repair","本地修复")&&GetTickCount()-start<5000);
    CHECK(host_daily_visible(s,"ai-operation-repair","本地修复"));if(failures)goto finish;
    click(s,"ai-operation-repair");
    if(invalid){
        CHECK(!strcmp(source,s->ai_run)&&host_daily_visible(s,"ai-repair-notice","无法修复")&&
            s->ai->model_config->requests==1&&host_operation_memory(app.host,10,"r1"));
        goto finish;
    }
    int prepared=model_wait(s,"\"phase\":3")&&strcmp(source,s->ai_run);
    CHECK(prepared);if(!prepared)goto finish;
    strcpy_s(candidate,65,s->ai_run);
    click(s,"ai-view-scope");CHECK(host_general_binding(s,0));if(failures)goto finish;
    yyjson_doc *preview=host_daily_json(s->ai_preview);yyjson_val *root=yyjson_doc_get_root(preview);
    yyjson_val *repair=yyjson_obj_get(root,"operation_repair");
    CHECK(yyjson_equals_str(yyjson_obj_get(repair,"source_run"),source)&&
        yyjson_equals_str(yyjson_obj_get(repair,"inserted"),"}")&&yyjson_is_obj(yyjson_obj_get(repair,"plan"))&&
        yyjson_is_str(yyjson_obj_get(repair,"before"))&&yyjson_is_str(yyjson_obj_get(repair,"after"))&&!yyjson_obj_get(root,"request"));
    yyjson_doc_free(preview);
    char duplicate[65];
    CHECK(ui_ai_assistant_repair_propose(s->ai,source,duplicate)==UI_STATUS_OK&&!strcmp(duplicate,candidate));
    CHECK(s->ai->model_config->requests==1&&host_operation_memory(app.host,10,"r1"));
    if(stale){
        CHECK(ui_workspace_post_app_data(s->workspace,instance,AE_APP_BUMP_REVISION,NULL,0)==UI_STATUS_OK);pump(s);
        CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        CHECK(s->ai->model_config->requests==1&&host_operation_memory(app.host,10,"r2"));
        CHECK(ui_ai_cancel(s->ai,candidate)==UI_STATUS_OK&&model_wait(s,"\"terminal\":true"));
        goto finish;
    }
    click(s,"ai-range-close");
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    click(s,"ai-view-scope");CHECK(host_general_binding(s,0));
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    click(s,"ai-range-close");
    CHECK(host_general_wait(s,"\"plan_waiting\":true"));
    CHECK(s->ai->model_config->requests==1&&host_operation_memory(app.host,10,"r1"));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    click(s,"ai-view-scope");CHECK(host_general_binding(s,1));
    CHECK(s->ai_preview&&strstr(s->ai_preview,"\"requests_limit\": 0")&&strstr(s->ai_preview,"\"approved_plan\""));
    if(stale_action){
        CHECK(ui_workspace_post_app_data(s->workspace,instance,AE_APP_BUMP_REVISION,NULL,0)==UI_STATUS_OK);pump(s);
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        CHECK(s->ai->model_config->requests==1&&host_operation_memory(app.host,10,"r2"));
        CHECK(ui_ai_cancel(s->ai,candidate)==UI_STATUS_OK&&model_wait(s,"\"terminal\":true"));
        goto finish;
    }
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s));
    CHECK(host_general_wait(s,"\"verified\":1")&&s->ai->model_config->requests==1&&host_operation_memory(app.host,42,"r2"));
    fprintf(stderr,"Local operation repair source=%s run=%s requests=%u verified_value=42/r2\n",
        source,candidate,s->ai->model_config->requests);
    completed_ok=1;
finish:
    CHECK(close_host(s));
    if(!failures&&completed_ok)CHECK(host_operation_restart(candidate,source));
    printf("Local repair checks=%u failures=%u\n",checks,failures);return failures?1:0;
}

static int host_operation_preflight_run(host_window_t *s,const wchar_t *package,const wchar_t *mode)
{
    static const char *responses[]={
        "{\"observations\":[{\"id\":\"document\",\"parameters\":{}}],"
        "\"actions\":[{\"id\":\"set\",\"capability\":\"memory.set\",\"readback\":\"document\",\"parameters\":{\"value\":{\"value\":42}}}],"
        "\"goal\":{\"observation\":\"document\",\"field\":\"value\",\"equals\":{\"value\":42}}}",
        "{\"revision\":\"r1\",\"action\":\"set\",\"parameters\":{\"value\":42}}"
    };
    const char *input="把当前文档的值改为 42。";
    const char *hint="请在此文档开启允许AI编辑。";
    int disabled=!wcscmp(mode,L"operation-preflight");
    int meter=!wcscmp(mode,L"operation-preflight-meter"),p4=!wcscmp(mode,L"operation-preflight-p4");
    int review=!wcscmp(mode,L"operation-preflight-review");
    int stale=!wcscmp(mode,L"operation-preflight-stale"),lifecycle=!wcscmp(mode,L"operation-preflight-close");
    ui_app_instance_info_t app={0},other={0};
    HANDLE meter_enter=NULL,meter_release=NULL;
    CHECK(SetEnvironmentVariableW(L"UI_TEST_OPERATION_PREFLIGHT",L"1"));
    open_path(s,package);pump(s);
    uint64_t instance=ui_workspace_active(s->workspace);
    if(meter){
        open_path(s,package);pump(s);
        uint64_t second=ui_workspace_active(s->workspace);
        CHECK(second!=instance&&get_instance(s,second,&other));
        CHECK(ui_workspace_activate(s->workspace,instance)==UI_STATUS_OK);pump(s);
    }
    SetEnvironmentVariableW(L"UI_TEST_OPERATION_PREFLIGHT",NULL);
    CHECK(get_instance(s,instance,&app));
    if(!app.host){fprintf(stderr,"Readiness fixture open: %s\n",ui_workspace_last_error(s->workspace));goto finish;}
    CHECK(host_operation_memory(app.host,10,"r1"));
    ui_cap_target_t target={0};target.size=sizeof(target);target.version=1;
    char note[UI_AI_OPERATION_HINT_BYTES+1];
    CHECK(ui_capability_bind(app.host,"memory.document",&target)==UI_STATUS_OK);
    CHECK(ui_ai_operation_preflight(app.host,"memory.edit",&target,note,sizeof(note))==UI_STATUS_PERMISSION_DENIED&&!strcmp(hint,note));
    if(lifecycle){
        int close_mode=AE_MODE_PREFLIGHT_CLOSE;
        CHECK(ui_workspace_post_app_data(s->workspace,instance,AE_APP_CONTROL,&close_mode,sizeof(close_mode))==UI_STATUS_OK);pump(s);
        CHECK(ui_ai_operation_preflight(app.host,"memory.edit",&target,note,sizeof(note))==UI_STATUS_CANCELLED&&!note[0]);
        DWORD start=GetTickCount();
        do{pump(s);}while(ui_workspace_count(s->workspace)&&GetTickCount()-start<5000);
        CHECK(!ui_workspace_count(s->workspace)&&!GetModuleHandleW(L"ui_ai_edit_fixture.dll"));
        CHECK(s->ai->model_config->requests==0);goto finish;
    }
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *items=yyjson_mut_arr(d);yyjson_mut_doc_set_root(d,items);
    for(unsigned i=0;i<2;++i){char *wire=general_wire(responses[i],0);CHECK(wire&&yyjson_mut_arr_add_strcpy(d,items,wire));free(wire);}
    char *script=yyjson_mut_write(d,0,NULL);yyjson_mut_doc_free(d);
    CHECK(script&&ui_ai_model_fixture(s->ai,1,script)==UI_STATUS_OK);free(script);
    CHECK(ui_ai_model_fixture(s->ai,5,"readiness-isolated-model")==UI_STATUS_OK);
    if(failures)goto finish;
    click(s,"ai-operate");
    if(disabled){
        host_daily_propose(s,input,0);
        DWORD start=GetTickCount();
        while(!host_daily_visible(s,"ai-save-notice",hint)&&GetTickCount()-start<5000)pump(s);
        CHECK(!s->ai_run[0]&&s->ai_submission.phase==AI_SUBMIT_REJECTED&&s->ai->model_config->requests==0);
        CHECK(host_daily_visible(s,"ai-save-notice",hint)&&host_daily_visible(s,"ai-input",input));
        CHECK(host_operation_memory(app.host,10,"r1"));
        fprintf(stderr,"Disabled: run=%d requests=%u guidance=%d value=10/r1\n",
            s->ai_run[0]!=0,s->ai->model_config->requests,host_daily_visible(s,"ai-save-notice",hint));
    }
    if(failures)goto finish;
    CHECK(host_operation_toggle_edit(s,app.host));
    CHECK(ui_ai_operation_preflight(app.host,"memory.edit",&target,note,sizeof(note))==UI_STATUS_OK&&!note[0]);
    CHECK(!s->ai_run[0]&&s->ai->model_config->requests==0);
    if(!host_daily_propose(s,input,1))goto finish;
    CHECK(host_general_binding(s,0));
    CHECK(s->ai_preview&&strstr(s->ai_preview,hint)==NULL);
    CHECK(s->ai->model_config->requests==0&&host_operation_memory(app.host,10,"r1"));
    if(stale){
        CHECK(ui_workspace_post_app_data(s->workspace,instance,AE_APP_BUMP_REVISION,NULL,0)==UI_STATUS_OK);pump(s);
        CHECK(ui_ai_operation_preflight(app.host,"memory.edit",&target,note,sizeof(note))==UI_STATUS_VALIDATION_FAILED&&!note[0]);
        CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        CHECK(s->ai->model_config->requests==0&&host_operation_memory(app.host,10,"r2"));
        CHECK(ui_ai_cancel(s->ai,s->ai_run)==UI_STATUS_OK&&model_wait(s,"\"terminal\":true"));goto finish;
    }
    if(meter){
        CHECK(ui_ai_operation_preflight(other.host,"memory.edit",&target,note,sizeof(note))==UI_STATUS_NOT_FOUND&&!note[0]);
        CHECK(host_operation_toggle_edit(s,other.host));
        CHECK(ui_workspace_activate(s->workspace,other.instance_id)==UI_STATUS_OK);pump(s);
        CHECK(host_general_binding(s,0));
        meter_enter=CreateEventW(NULL,TRUE,FALSE,NULL);meter_release=CreateEventW(NULL,TRUE,FALSE,NULL);
        CHECK(meter_enter&&meter_release);if(!meter_enter||!meter_release)goto finish;
        s->ai->model_config->fixture_meter_enter=meter_enter;s->ai->model_config->fixture_meter_release=meter_release;
    }
    if(p4){
        int deny=AE_MODE_OPERATION_DENY;
        CHECK(ui_workspace_post_app_data(s->workspace,instance,AE_APP_CONTROL,&deny,sizeof(deny))==UI_STATUS_OK);pump(s);
        CHECK(ui_ai_operation_preflight(app.host,"memory.edit",&target,note,sizeof(note))==UI_STATUS_OK);
    }
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    click(s,"ai-range-close");
    if(meter){
        DWORD start=GetTickCount();
        while(WaitForSingleObject(meter_enter,0)!=WAIT_OBJECT_0&&GetTickCount()-start<5000)pump(s);
        CHECK(WaitForSingleObject(meter_enter,0)==WAIT_OBJECT_0&&s->ai->model_config->requests==0);
        CHECK(host_operation_toggle_edit(s,app.host));SetEvent(meter_release);
        CHECK(model_wait(s,"\"outcome\":\"failed\"")&&host_daily_idle(s));
        CHECK(host_general_wait(s,"operation_preflight_blocked")&&host_general_wait(s,"\"requests_reserved\":0"));
        CHECK(host_general_wait(s,hint)&&s->ai->model_config->requests==0);
        CHECK(host_daily_visible(s,"ai-message-current-body",hint)||host_daily_visible(s,"ai-message-2-body",hint));
        CHECK(host_operation_memory(app.host,10,"r1")&&host_operation_memory(other.host,10,"r1"));
        CHECK(host_operation_toggle_edit(s,app.host)&&s->ai->model_config->requests==0);
        CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        fprintf(stderr,"Meter: fixed=%llu active=%llu requests=%u\n",(unsigned long long)instance,
            (unsigned long long)ui_workspace_active(s->workspace),s->ai->model_config->requests);
        goto finish;
    }
    CHECK(host_general_wait(s,"\"plan_waiting\":true"));
    CHECK(s->ai->model_config->requests==1&&host_operation_memory(app.host,10,"r1"));
    click(s,"ai-view-scope");CHECK(host_general_binding(s,1));
    if(review){
        CHECK(host_operation_toggle_edit(s,app.host));
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        CHECK(model_wait(s,"\"outcome\":\"failed\"")&&host_daily_idle(s));
        CHECK(host_general_wait(s,"operation_preflight_blocked")&&host_general_wait(s,hint));
        CHECK(host_general_wait(s,"\"requests_reserved\":1")&&host_general_wait(s,"\"attempted\":0"));
        CHECK(s->ai->model_config->requests==1&&host_operation_memory(app.host,10,"r1"));
        CHECK(host_operation_toggle_edit(s,app.host)&&s->ai->model_config->requests==1);
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        goto finish;
    }
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    if(p4){
        CHECK(model_wait(s,"\"outcome\":\"failed\"")&&host_daily_idle(s));
        CHECK(host_general_wait(s,"operation_step_unconfirmed")&&host_general_wait(s,"这一步未提交"));
        CHECK(host_general_wait(s,"\"attempted\":1")&&host_general_wait(s,"\"committed\":0")&&
            host_general_wait(s,"\"verified\":0")&&s->ai->model_config->requests==2&&host_operation_memory(app.host,10,"r1"));
        goto finish;
    }
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s));
    CHECK(host_general_wait(s,"\"verified\":1")&&s->ai->model_config->requests==2);
    CHECK(host_operation_memory(app.host,42,"r2"));
finish:
    if(meter_release)SetEvent(meter_release);
    CHECK(close_host(s));
    if(meter_enter)CloseHandle(meter_enter);
    if(meter_release)CloseHandle(meter_release);
    printf("Operation preflight checks=%u failures=%u\n",checks,failures);return failures?1:0;
}

static int host_operation_prompt_example(host_window_t *s,int next)
{
    yyjson_doc *preview=host_daily_json(s->ai_preview);
    yyjson_val *request=yyjson_obj_get(yyjson_doc_get_root(preview),"request");
    const char *instructions=yyjson_get_str(yyjson_obj_get(request,"instructions"));
    const char *heading=next?"Example next action:\n":"Example plan:\n";
    const char *start=instructions?strstr(instructions,heading):NULL;
    if(start)start+=strlen(heading);
    const char *end=start?strchr(start,'\n'):NULL;
    yyjson_doc *example=end?yyjson_read(start,(size_t)(end-start),0):NULL;
    yyjson_val *o=yyjson_doc_get_root(example);
    int ok=next?yyjson_obj_size(o)==3&&yyjson_is_str(yyjson_obj_get(o,"revision"))&&
        yyjson_is_str(yyjson_obj_get(o,"action"))&&yyjson_is_obj(yyjson_obj_get(o,"parameters")):
        yyjson_obj_size(o)==3&&yyjson_arr_size(yyjson_obj_get(o,"observations"))&&
        yyjson_arr_size(yyjson_obj_get(o,"actions"))&&yyjson_equals_str(yyjson_obj_get(
            yyjson_obj_get(yyjson_obj_get(o,"goal"),"equals"),"value"),"Sketch");
    yyjson_doc_free(example);yyjson_doc_free(preview);return ok;
}

static char *host_operation_preview_request(host_window_t *s,int json_object)
{
    yyjson_doc *preview=host_daily_json(s->ai_preview);
    yyjson_val *request=yyjson_obj_get(yyjson_doc_get_root(preview),"request");
    yyjson_val *text=yyjson_obj_get(request,"text"),*format=yyjson_obj_get(text,"format");
    yyjson_val *tools=yyjson_obj_get(request,"tools");
    CHECK(yyjson_is_arr(tools)&&!yyjson_arr_size(tools));
    CHECK(json_object?yyjson_obj_size(text)==1&&yyjson_obj_size(format)==1&&
        yyjson_equals_str(yyjson_obj_get(format,"type"),"json_object"):!text);
    char *wire=request?yyjson_val_write(request,0,NULL):NULL;
    yyjson_doc_free(preview);return wire;
}

static void host_operation_recovery_saved(const wchar_t *db,const char *failed,const char *error,int recovered)
{
    char path[4096];sqlite3 *sql=NULL;sqlite3_stmt *q=NULL;
    int readable=WideCharToMultiByte(CP_UTF8,0,db,-1,path,sizeof(path),NULL,NULL)>0&&
        sqlite3_open_v2(path,&sql,SQLITE_OPEN_READONLY,NULL)==SQLITE_OK;
    CHECK(readable);
    if(readable){
        int prepared=sqlite3_prepare_v2(sql,
            "SELECT (SELECT count(*) FROM runs),(SELECT count(*) FROM events WHERE terminal=1),"
            "(SELECT count(*) FROM runs WHERE id=?1 AND terminal=1 AND outcome='failed'),"
            "(SELECT count(*) FROM events WHERE run_id=?1 AND kind='assistant_transport_entry'),"
            "(SELECT count(*) FROM tools WHERE run_id=?1),"
            "(SELECT count(*) FROM events WHERE run_id=?1 AND terminal=1 AND json_extract(payload,'$.error')=?2),"
            "(SELECT count(*) FROM events WHERE kind='assistant_transport_entry'),"
            "(SELECT count(*) FROM runs WHERE terminal=1 AND outcome='completed' AND json_extract(plan,'$.assistant_version')='general-v1'),"
            "(SELECT count(*) FROM ai_edits WHERE terminal=1 AND json_extract(payload,'$.transaction_committed')=1"
            " AND json_extract(payload,'$.revision_after')='doc-3')",
            -1,&q,NULL)==SQLITE_OK;
        CHECK(prepared);
        if(prepared){
            sqlite3_bind_text(q,1,failed,-1,SQLITE_TRANSIENT);sqlite3_bind_text(q,2,error,-1,SQLITE_TRANSIENT);
            CHECK(sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==1+2*recovered&&
                sqlite3_column_int(q,1)==1+2*recovered&&sqlite3_column_int(q,2)==1&&
                sqlite3_column_int(q,3)==1&&sqlite3_column_int(q,4)==0&&
                sqlite3_column_int(q,5)==1&&sqlite3_column_int(q,6)==1+2*recovered&&
                sqlite3_column_int(q,7)==recovered&&sqlite3_column_int(q,8)==recovered);
        }
    }
    sqlite3_finalize(q);sqlite3_close(sql);
}

static int host_operation_plan_recovery(host_window_t *s,const wchar_t *package,const wchar_t *db,const wchar_t *mode)
{
#define SKETCH_PLAN "{\"observations\":[{\"id\":\"target\",\"parameters\":{\"id\":\"9007199254741000\",\"column\":\"name\"}}]," \
        "\"actions\":[{\"id\":\"set\",\"capability\":\"test.edit\",\"readback\":\"target\",\"parameters\":" \
        "{\"id\":{\"value\":\"9007199254741000\"},\"column\":{\"value\":\"name\"},\"text\":{\"value\":\"Sketch\"}}"
#define SKETCH_GOAL "],\"goal\":{\"observation\":\"target\",\"field\":\"text\",\"equals\":"
    /* The array is complete. Only the surrounding action object lacks its
       closing brace, as in the reported multi-shape response. */
#define PLAN_SHAPE "{\"kind\":\"rectangle\",\"x\":8,\"y\":12,\"width\":16,\"height\":10}"
#define PLAN_FOUR_SHAPES PLAN_SHAPE "," PLAN_SHAPE "," PLAN_SHAPE "," PLAN_SHAPE
#define NESTED_PLAN "{\"observations\":[{\"id\":\"target\",\"parameters\":{\"id\":\"9007199254741000\",\"column\":\"name\"}}]," \
        "\"actions\":[{\"id\":\"set\",\"capability\":\"test.edit\",\"readback\":\"target\",\"parameters\":" \
        "{\"id\":{\"value\":\"9007199254741000\"},\"column\":{\"value\":\"name\"},\"text\":{\"value\":[" \
        PLAN_FOUR_SHAPES "," PLAN_FOUR_SHAPES "," PLAN_FOUR_SHAPES "," PLAN_FOUR_SHAPES "]}}"
    static const char malformed[]=NESTED_PLAN SKETCH_GOAL "{\"value\":\"Sketch\"}}}";
    static const char extra_bracket[]=NESTED_PLAN "]}" SKETCH_GOAL "{\"value\":\"Sketch\"}}}";
    static const char nested_json[]=NESTED_PLAN "}" SKETCH_GOAL "{\"value\":\"Sketch\"}}}";
#undef NESTED_PLAN
#undef PLAN_FOUR_SHAPES
#undef PLAN_SHAPE
    static const char bare[]=SKETCH_PLAN "}" SKETCH_GOAL "\"Sketch\"}}";
    static const char valid[]=SKETCH_PLAN "}" SKETCH_GOAL "{\"value\":\"Sketch\"}}}";
#undef SKETCH_GOAL
#undef SKETCH_PLAN
    const char *input="把第 1 行名称列改为 Sketch，再读回核对。";
    int schema=!wcscmp(mode,L"operation-plan-schema");
    int bracket=!wcscmp(mode,L"operation-plan-bracket");
    const char *error=schema?"operation_proposal_rejected":"operation_invalid_response";
    operation_case_t c={0};c.plan=schema?bare:bracket?extra_bracket:malformed;c.expected="Sketch";
    char failed[65]={0},*wire=NULL;int recovered=0;
    if(bracket){
        yyjson_doc *legal=host_daily_json(nested_json),*invalid=host_daily_json(extra_bracket);
        CHECK(legal&&!invalid&&strlen(extra_bracket)==strlen(nested_json)+1);
        yyjson_doc_free(legal);yyjson_doc_free(invalid);
    }
    ui_app_instance_info_t a={0},b={0};
    open_path(s,package);pump(s);uint64_t first=ui_workspace_active(s->workspace);
    CHECK(first&&get_instance(s,first,&a));
    if(!a.host)goto finish;
    CHECK(host_operation_table_ready(s,a.host));
    CHECK(ui_ai_model_fixture(s->ai,1,"[\"isolated-plan-response\"]")==UI_STATUS_OK);
    CHECK(ui_ai_model_fixture(s->ai,5,"operation-isolated-model")==UI_STATUS_OK);
    s->ai->model_config->fixture_reply=host_operation_reply;s->ai->model_config->fixture_reply_data=&c;
    if(failures)goto finish;
    click(s,"ai-operate");
    if(!host_daily_propose(s,input,1))goto finish;
    CHECK(host_general_binding(s,0));CHECK(host_operation_prompt_example(s,0));
    if(bracket)wire=host_operation_preview_request(s,1);
    CHECK(s->ai->model_config->requests==0);
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    CHECK(model_wait(s,"\"outcome\":\"failed\""));CHECK(host_general_wait(s,error));
    CHECK(model_wait(s,"\"tool_calls\":0")&&host_daily_idle(s));
    if(bracket)CHECK(wire&&!strcmp(wire,s->ai->model_config->fixture_body));
    strcpy_s(failed,sizeof(failed),s->ai_run);
    CHECK(s->ai->model_config->requests==1&&host_operation_read(a.host,0,"editable",0,1));
    fprintf(stderr,"Operation plan response first run=%s reason=%s requests=%u; target unchanged\n",
        failed,error,s->ai->model_config->requests);
    const char *notice=schema?"方案未通过校验":"方案格式有误";
    DWORD presentation_started=GetTickCount();
    while((!host_daily_visible(s,"ai-status-line",notice)||
           !host_daily_visible(s,"ai-operation-redraft","重新生成方案"))&&
          GetTickCount()-presentation_started<5000)pump(s);
    CHECK(host_daily_visible(s,"ai-status-line",notice));
    CHECK(host_daily_visible(s,"ai-status-line","本次任务未修改应用内容"));
    int can_redraft=host_daily_visible(s,"ai-operation-redraft","重新生成方案");
    CHECK(can_redraft);
    if(!can_redraft||(!schema&&!bracket)||failures)goto finish;

    text(s,"ai-input","保留这份草稿。");click(s,"ai-operation-redraft");
    CHECK(host_daily_visible(s,"ai-input","保留这份草稿。"));
    CHECK(!strcmp(s->ai_run,failed)&&s->ai->model_config->requests==1);
    text(s,"ai-input","");
    open_path(s,package);pump(s);uint64_t second=ui_workspace_active(s->workspace);
    CHECK(second&&second!=first&&get_instance(s,second,&b));
    if(!b.host)goto finish;
    CHECK(host_operation_table_ready(s,b.host));
    CHECK(host_operation_seed(s,b.host,"state.document","test.edit",
        "{\"id\":\"9007199254741000\",\"column\":\"name\",\"text\":\"新目标原值\"}",1));
    CHECK(host_operation_read(b.host,0,"新目标原值",0,2));
    click(s,"ai-operation-redraft");
    CHECK(host_daily_visible(s,"ai-input",input)&&host_daily_visible(s,"ai-operate","代操作已选"));
    CHECK(!strcmp(s->ai_run,failed)&&s->ai->model_config->requests==1);
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    s->ai->assistant_policy->requests=3;s->ai->assistant_policy->budget=50000000;
    c.plan=valid;
    click(s,"ai-input");
    ui_input_event_t repeat={0};repeat.size=sizeof(repeat);repeat.kind=UI_INPUT_KEY_DOWN;
    repeat.key_code=VK_RETURN;repeat.modifiers=UI_INPUT_MODIFIER_CONTROL;
    CHECK(!ui_web_view_dispatch_input(s->view,&repeat)&&!ui_web_view_dispatch_input(s->view,&repeat));
    CHECK(model_wait(s,"\"phase\":3")&&host_general_binding(s,0));
    CHECK(strcmp(s->ai_run,failed)&&s->ai_submission.phase==AI_SUBMIT_SAVED&&
        s->ai_submission.count==1&&s->ai_submission.choices[0].target.resource.instance_id==second&&
        !strcmp(s->ai_submission.choices[0].target.expected_revision,"doc-2"));
    CHECK(ui_workspace_activate(s->workspace,first)==UI_STATUS_OK);pump(s);
    click(s,"ai-range-close");
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    CHECK(s->ai->model_config->requests==1);
    click(s,"ai-view-scope");CHECK(host_general_binding(s,0));
    if(bracket){free(wire);wire=host_operation_preview_request(s,1);}
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    click(s,"ai-range-close");
    CHECK(host_general_wait(s,"\"plan_waiting\":true"));
    if(bracket)CHECK(wire&&!strcmp(wire,s->ai->model_config->fixture_body));
    CHECK(s->ai->model_config->requests==2&&host_operation_read(b.host,0,"新目标原值",0,2));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    click(s,"ai-view-scope");CHECK(host_general_binding(s,1));CHECK(host_operation_prompt_example(s,1));
    if(bracket){free(wire);wire=host_operation_preview_request(s,0);}
    CHECK(s->ai_preview&&strstr(s->ai_preview,"\"requests_limit\": 3")&&strstr(s->ai_preview,"\"budget_nano_usd\": 50000000")&&
        strstr(s->ai_preview,"\"requests_remaining\": 2")&&strstr(s->ai_preview,"\"budget_remaining_nano_usd\": 49998200"));
    ui_ai_service_state_t state={0};state.size=sizeof(state);state.version=1;
    CHECK(ui_ai_service_get_state(s->ai,&state)==UI_STATUS_OK&&state.bytes<=UI_AI_MAX_BYTES);
    fprintf(stderr,"Operation before second approval service_bytes=%zu\n",state.bytes);
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s));
    CHECK(host_general_wait(s,"\"verified\":1")&&s->ai->model_config->requests==3);
    if(bracket)CHECK(wire&&!strcmp(wire,s->ai->model_config->fixture_body));
    CHECK(ui_ai_service_get_state(s->ai,&state)==UI_STATUS_OK&&state.bytes<=UI_AI_MAX_BYTES);
    CHECK(host_operation_read(a.host,0,"editable",0,1)&&host_operation_read(b.host,0,"Sketch",0,3));
    recovered=1;
finish:
    free(wire);
    CHECK(close_host(s));
    if(failed[0])host_operation_recovery_saved(db,failed,error,recovered);
    fprintf(stderr,"Operation plan response checks=%u failures=%u\n",checks,failures);
    return failures?1:0;
}

static int host_operation_run(host_window_t *s,const wchar_t *package,const wchar_t *mode)
{
    static const char fixed[]="{\"observations\":[{\"id\":\"target\",\"parameters\":{\"id\":\"9007199254741000\",\"column\":\"name\"}}],"
        "\"actions\":[{\"id\":\"set\",\"capability\":\"test.edit\",\"readback\":\"target\",\"parameters\":{\"id\":{\"value\":\"9007199254741000\"},\"column\":{\"value\":\"name\"},\"text\":{\"value\":\"已复核\"}}}],"
        "\"goal\":{\"observation\":\"target\",\"field\":\"text\",\"equals\":{\"value\":\"已复核\"}}}";
    static const char copy[]="{\"observations\":[{\"id\":\"source\",\"parameters\":{\"id\":\"9007199254741001\",\"column\":\"name\"}},{\"id\":\"target\",\"parameters\":{\"id\":\"9007199254741000\",\"column\":\"name\"}}],"
        "\"actions\":[{\"id\":\"set\",\"capability\":\"test.edit\",\"readback\":\"target\",\"parameters\":{\"id\":{\"value\":\"9007199254741000\"},\"column\":{\"value\":\"name\"},\"text\":{\"from\":\"source\",\"field\":\"text\"}}}],"
        "\"goal\":{\"observation\":\"target\",\"field\":\"text\",\"equals\":{\"from\":\"source\",\"field\":\"text\"}}}";
    static const char eda[]="{\"observations\":[{\"id\":\"document\",\"parameters\":{}}],"
        "\"actions\":[{\"id\":\"add\",\"capability\":\"eda.add_block\",\"readback\":\"document\",\"parameters\":{}}],"
        "\"goal\":{\"observation\":\"document\",\"field\":\"objects\",\"equals\":{\"value\":3},\"progress\":\"increase\"}}";
    operation_case_t c={0};int copied=!wcsncmp(mode,L"operation-copy",14);
    int stale=!wcscmp(mode,L"operation-stale"),takeover=!wcscmp(mode,L"operation-takeover"),storage=!wcscmp(mode,L"operation-storage");
    int deadline=!wcscmp(mode,L"operation-deadline-inflight"),network_takeover=!wcscmp(mode,L"operation-takeover-inflight");
    c.illegal=!wcscmp(mode,L"operation-denied");c.eda=!wcsncmp(mode,L"operation-eda-",14);
    c.initial=c.eda?(unsigned)_wtoi(mode+14):copied;
    const char *source=copied?(!wcscmp(mode,L"operation-copy-a")?"源格·样本甲":"源格·样本乙"):NULL;
    c.expected=c.eda?NULL:copied?source:"已复核";
    c.plan=c.eda?eda:copied?copy:fixed;
    const char *message=c.eda?"查看当前图块数，补到三个。":copied?"把第 2 行名称列的值复制到第 1 行名称列，再核对。":"把第 1 行名称列改为已复核，再读回核对。";
    unsigned programs=0,edits=0,final_revision=c.initial+1;
    char run[65]={0};ui_app_instance_info_t app={0};app.size=sizeof(app);
    open_path(s,package);pump(s);
    uint64_t instance=ui_workspace_active(s->workspace);
    if(!instance||ui_workspace_get_instance(s->workspace,instance,&app)){CHECK(instance&&app.host);goto finish;}
    if(!c.eda){CHECK(host_operation_table_ready(s,app.host));if(failures)goto finish;}
    if(source){
        char args[256];snprintf(args,sizeof(args),"{\"id\":\"9007199254741001\",\"column\":\"name\",\"text\":\"%s\"}",source);
        CHECK(host_operation_seed(s,app.host,"state.document","test.edit",args,0));
    }
    if(c.eda)for(unsigned i=0;i<c.initial;++i)CHECK(host_operation_seed(s,app.host,"eda.document","eda.add_block","{}",i));
    CHECK(host_operation_read(app.host,c.eda,"editable",c.initial,final_revision));
    CHECK(ui_ai_model_fixture(s->ai,1,"[\"isolated-dynamic-response\"]")==UI_STATUS_OK);
    CHECK(ui_ai_model_fixture(s->ai,5,"operation-isolated-model")==UI_STATUS_OK);
    s->ai->model_config->fixture_reply=host_operation_reply;s->ai->model_config->fixture_reply_data=&c;
    CHECK(host_daily_visible(s,"ai-operate","代操作"));click(s,"ai-operate");
    if(failures||!host_daily_propose(s,message,1))goto finish;
    strcpy_s(run,sizeof(run),s->ai_run);
    if(!host_general_binding(s,0)){CHECK(0);goto finish;}
    CHECK(ui_ai_model_fixture(s->ai,2,run)!=UI_STATUS_OK);
    CHECK(s->ai->model_config->requests==0);
    if(deadline)CHECK(ui_ai_model_fixture(s->ai,3,"1")==UI_STATUS_OK);
    CHECK(ui_ai_model_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
    if(deadline){
        ai_run_t *pending=host_operation_pending(s,run,1);CHECK(pending!=NULL);
        if(pending){ui_ai_edit_fixture(s->ai,3,600001);CHECK(host_operation_check_draining(s,pending));}
        CHECK(ui_ai_model_fixture(s->ai,3,"0")==UI_STATUS_OK);
        CHECK(model_wait(s,"\"outcome\":\"failed\""));CHECK(host_general_wait(s,"operation_deadline"));
        CHECK(s->ai->model_config->requests==1&&host_operation_read(app.host,0,"editable",0,1));
        programs=1;goto finish;
    }
    click(s,"ai-range-close");
    if(!host_general_wait(s,"\"plan_waiting\":true")){CHECK(0);goto finish;}
    CHECK(s->ai->model_config->requests==1);
    CHECK(host_operation_read(app.host,c.eda,"editable",c.initial,final_revision));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    click(s,"ai-view-scope");
    if(!host_general_binding(s,1)){CHECK(0);goto finish;}
    ui_element_presentation_t approval={0};approval.size=sizeof(approval);
    ui_status_t display=ui_web_view_get_presentation(s->view,"ai-model-confirm",&approval);
    fprintf(stderr,"Operation approval label status=%d visible=%d enabled=%d text=%s\n",display,approval.visible,approval.enabled,approval.text_utf8?approval.text_utf8:"");
    CHECK(!display&&approval.enabled&&approval.text_utf8&&!strcmp(approval.text_utf8,"授权本次代操作"));
    CHECK(s->ai_preview&&strstr(s->ai_preview,"operation_review"));
    if(stale){
        CHECK(host_operation_seed(s,app.host,"state.document","test.edit","{\"id\":\"9007199254741000\",\"column\":\"name\",\"text\":\"人工改动\"}",1));
        ++final_revision;pump(s);
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    }else if(takeover){
        CHECK(ui_ai_assistant_control(s->ai,run,UI_AI_ASSISTANT_TAKEOVER)==UI_STATUS_PENDING);
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        CHECK(ui_ai_assistant_control(s->ai,run,UI_AI_ASSISTANT_RETURN)!=UI_STATUS_OK);
    }else{
        if(storage)ui_ai_graph_fixture(s->ai,2,3);
        if(network_takeover)CHECK(ui_ai_model_fixture(s->ai,3,"1")==UI_STATUS_OK);
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")==UI_STATUS_OK);
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        if(network_takeover){
            ai_run_t *pending=host_operation_pending(s,run,2);CHECK(pending!=NULL);
            if(pending){
                CHECK(ui_ai_assistant_control(s->ai,run,UI_AI_ASSISTANT_TAKEOVER)==UI_STATUS_PENDING);
                ui_ai_edit_fixture(s->ai,3,31000);CHECK(host_operation_check_draining(s,pending));
            }
            CHECK(ui_ai_model_fixture(s->ai,3,"0")==UI_STATUS_OK);
            CHECK(model_wait(s,"\"outcome\":\"cancelled\""));CHECK(host_general_wait(s,"\"control\":2"));
            CHECK(model_wait(s,"\"remote_delivery\":\"remote_processing_unknown\""));
            CHECK(host_general_wait(s,"\"fee_unknown\":true"));
            CHECK(s->ai->model_config->requests==2&&host_operation_read(app.host,0,"editable",0,1));
            programs=2;goto finish;
        }
        edits=c.illegal||storage?0:c.eda?3-c.initial:1;
    }
    final_revision+=edits;programs=1+edits+c.illegal;
    if(storage){
        ui_ai_service_state_t state={0};state.size=sizeof(state);state.version=1;
        DWORD start=GetTickCount();
        do{pump(s);if(ui_ai_service_get_state(s->ai,&state))break;}while(state.phase!=UI_AI_UNAVAILABLE&&GetTickCount()-start<5000);
        CHECK(state.phase==UI_AI_UNAVAILABLE&&s->ai->model_config->requests==1);
        CHECK(host_operation_read(app.host,0,"editable",0,1));
        goto finish;
    }
    CHECK(model_wait(s,takeover?"\"outcome\":\"cancelled\"":stale||c.illegal?"\"outcome\":\"failed\"":"\"outcome\":\"completed\""));
    if(stale)CHECK(host_general_wait(s,"operation_target_changed"));
    CHECK(host_daily_idle(s));
    CHECK(s->ai->model_config->requests==programs&&InterlockedCompareExchange(&c.rounds,0,0)==(LONG)programs);
    CHECK(host_operation_read(app.host,c.eda,stale?"人工改动":edits?c.expected:"editable",c.initial+edits,final_revision));
    char verified[44];snprintf(verified,sizeof(verified),"\"verified\":%u",edits);
    CHECK(host_general_wait(s,verified));
 finish:
    if(failures&&s->ai_run[0])fprintf(stderr,"Operation stopped after failure run=%s\n",s->ai_run);
    CHECK(close_host(s));
    if(!failures&&!wcscmp(mode,L"operation-fixed"))CHECK(host_operation_restart(run,NULL));
    fprintf(stderr,"Operation run=%s requests=%u verified=%u checks=%u failures=%u\n",run,programs,edits,checks,failures);
    return failures?1:0;
}
