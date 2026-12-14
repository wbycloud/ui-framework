/* Ordinary page actions propose data and request control transitions. Trusted
 * plan confirmation remains the framework Light binding with full readback. */
#include "ai_assistant_release.inc"
#include "ai_assistant_context.inc"

static int ai_assistant_enabled(host_window_t *s)
{
    int enabled=1;
#ifdef UI_HOST_TEST
    wchar_t value[8];DWORD n=GetEnvironmentVariableW(L"UI_AI_GENERAL_ASSISTANT",value,8);
    enabled=n==1&&value[0]==L'1';
#endif
    SetLastError(ERROR_SUCCESS);
    wchar_t policy[4096];DWORD n2=GetEnvironmentVariableW(L"UI_AI_BR2_POLICY",policy,4096);
    if(n2||GetLastError()!=ERROR_ENVVAR_NOT_FOUND)enabled=0;
    s->ai_general=enabled;
#ifndef UI_HOST_TEST
    s->ai_unified=enabled;
#endif
    return enabled;
}

static ui_status_t ai_assistant_enable(host_window_t *s)
{
    ui_ai_assistant_policy_t p={0};p.size=sizeof(p);p.version=1;
    p.request_limit=8;p.deadline_ms=600000;p.budget_nano_usd=100000000;
    p.price_version="";p.price_evidence_sha256="";
    p.meter_profile="deepseek-v41-responses-1017-v1";p.meter_evidence_sha256=BR2_METER_EVIDENCE;
    wchar_t path[4096];SetLastError(ERROR_SUCCESS);
    DWORD n=GetEnvironmentVariableW(L"UI_AI_ASSISTANT_POLICY",path,4096),error=GetLastError();
    char evidence[65];yyjson_doc *release=ai_assistant_release(evidence),*d=NULL;
    ui_status_t status=UI_STATUS_INVALID_ARGUMENT;
    if(n||error!=ERROR_ENVVAR_NOT_FOUND){
        if(!n||n>=4096)goto done;
        FILE *f=_wfopen(path,L"rb");if(!f){status=UI_STATUS_PLATFORM_ERROR;goto done;}
        char raw[8193];size_t bytes=fread(raw,1,8192,f);int complete=feof(f)&&!ferror(f);fclose(f);
        if(!complete){status=UI_STATUS_LIMIT_EXCEEDED;goto done;}
        d=yyjson_read(raw,bytes,0);yyjson_val *o=d?yyjson_doc_get_root(d):NULL;
        const char *database=o?yyjson_get_str(yyjson_obj_get(o,"database")):NULL;
        if(!database||!s->ai_database_path||strcmp(database,s->ai_database_path)){status=UI_STATUS_PERMISSION_DENIED;goto done;}
        if(!yyjson_is_uint(yyjson_obj_get(o,"request_limit"))||yyjson_get_uint(yyjson_obj_get(o,"request_limit"))>16||
           !yyjson_is_uint(yyjson_obj_get(o,"deadline_ms"))||yyjson_get_uint(yyjson_obj_get(o,"deadline_ms"))>1800000)goto done;
        p.request_limit=(uint32_t)yyjson_get_uint(yyjson_obj_get(o,"request_limit"));
        p.deadline_ms=(uint32_t)yyjson_get_uint(yyjson_obj_get(o,"deadline_ms"));
        p.budget_nano_usd=yyjson_get_uint(yyjson_obj_get(o,"budget_nano_usd"));
        p.input_rate_nano_usd=yyjson_get_uint(yyjson_obj_get(o,"input_rate_nano_usd"));
        p.output_rate_nano_usd=yyjson_get_uint(yyjson_obj_get(o,"output_rate_nano_usd"));
        p.price_version=yyjson_get_str(yyjson_obj_get(o,"price_version"));
        p.price_evidence_sha256=yyjson_get_str(yyjson_obj_get(o,"price_evidence_sha256"));
    }else if(release)ai_assistant_release_price(release,evidence,&p);
    status=ui_ai_assistant_enable(s->ai,&p);
    if(!status&&p.input_rate_nano_usd&&p.output_rate_nano_usd&&
       strspn(p.price_evidence_sha256,"0123456789abcdefABCDEF")==64){
        strcpy_s(s->ai_price_version,sizeof(s->ai_price_version),p.price_version);
        s->ai_price_ready=s->ai_price_version[0]&&ai_assistant_price_current(s->ai_price_version);
    }
    if(!status){s->ai_release=release;release=NULL;}
done:
    yyjson_doc_free(d);yyjson_doc_free(release);return status;
}

static const char assistant_revision_caption[]="继续修改当前草图 · 会发送本版预览和已选参考图";

static int ai_assistant_can_revise(host_window_t *s)
{
    ui_ai_assistant_draft_t draft={0};draft.size=sizeof(draft);draft.version=1;
    if(ui_ai_assistant_get_draft(s->ai,s->ai_run,&draft,NULL,0))return 0;
    char *run=NULL;int live=!ui_ai_get_run(s->ai,s->ai_run,&run)&&run&&strstr(run,"\"terminal\":false");
    ui_ai_release(run);return live;
}

static void ai_assistant_draft_clear(host_window_t *s)
{
    if(s->ai_draft_image)(void)ui_image_release(s->chrome_host,s->ai_draft_image);
    s->ai_draft_image=0;s->ai_draft_generation=0;s->ai_draft_run[0]=s->ai_draft_hash[0]=0;
}

static void ai_assistant_draft_json(host_window_t *s,json_buffer_t *json)
{
    if(!s->ai_unified)return;
    ui_ai_assistant_draft_t draft={0};draft.size=sizeof(draft);draft.version=1;
    if(ui_ai_assistant_get_draft(s->ai,s->ai_run,&draft,NULL,0)){
        ai_assistant_draft_clear(s);return;
    }
    if(!s->ai_draft_image||strcmp(s->ai_draft_run,s->ai_run)||strcmp(s->ai_draft_hash,draft.sha256)||
       s->ai_draft_generation!=draft.generation){
        ai_assistant_draft_clear(s);
        void *png=malloc(draft.png_bytes);if(!png)return;
        ui_status_t status=ui_ai_assistant_get_draft(s->ai,s->ai_run,&draft,png,draft.png_bytes);
        if(!status)status=ui_image_load_png(s->chrome_host,png,draft.png_bytes,&s->ai_draft_image);
        free(png);if(status)return;
        s->ai_draft_generation=draft.generation;
        strcpy_s(s->ai_draft_run,65,s->ai_run);strcpy_s(s->ai_draft_hash,65,draft.sha256);
    }
    ui_image_info_t info={0};info.size=sizeof(info);
    if(ui_image_get_info(s->chrome_host,s->ai_draft_image,&info)){ai_assistant_draft_clear(s);return;}
    json_format(json,",\"draftImage\":{\"id\":\"%llu\",\"generation\":\"%llu\",\"width\":%u,\"height\":%u,\"check\":%d}",
        (unsigned long long)s->ai_draft_image,(unsigned long long)draft.generation,info.width,info.height,draft.visual_check);
}

static int ai_assistant_draft_displayed(host_window_t *s)
{
    if(!s->ai_draft_image||strcmp(s->ai_draft_run,s->ai_run))return 0;
    ui_ai_assistant_draft_t draft={0};draft.size=sizeof(draft);draft.version=1;
    if(ui_ai_assistant_get_draft(s->ai,s->ai_run,&draft,NULL,0)||draft.generation!=s->ai_draft_generation||
       strcmp(draft.sha256,s->ai_draft_hash))return 0;
    ui_element_presentation_t presented={0};presented.size=sizeof(presented);
    char source[32];snprintf(source,sizeof(source),"%llu",(unsigned long long)s->ai_draft_image);
    return !ui_web_view_get_presentation(s->view,"ai-draft-image",&presented)&&
        presented.visible&&presented.rect.width>0&&presented.rect.height>0&&
        presented.clip.width==presented.rect.width&&presented.clip.height==presented.rect.height&&
        !strcmp(source,presented.text_utf8);
}

static void ai_assistant_json(host_window_t *s,json_buffer_t *json)
{
    if(strcmp(s->ai_undo_run,s->ai_run)){strcpy_s(s->ai_undo_run,65,s->ai_run);s->ai_undo_node[0]=0;}
    char *state=NULL,*active=NULL;ui_ai_service_state_t service={0};service.size=sizeof(service);service.version=1;
    if(s->ai_run[0])(void)ui_ai_assistant_get(s->ai,s->ai_run,&state);
    if(!state&&s->ai_stored_run&&!strcmp(s->ai_stored_id,s->ai_run)){
        yyjson_doc *stored=yyjson_read(s->ai_stored_run,strlen(s->ai_stored_run),0);
        yyjson_val *record=stored?yyjson_doc_get_root(stored):NULL;
        const char *raw=record?yyjson_get_str(yyjson_obj_get(record,"stub_plan")):NULL;
        yyjson_doc *plan=raw?yyjson_read(raw,strlen(raw),0):NULL;
        const char *version=plan?yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(plan),"assistant_version")):NULL;
        yyjson_mut_doc *d=version&&!strcmp(version,"general-v1")?yyjson_mut_doc_new(NULL):NULL;
        yyjson_mut_val *o=d?yyjson_mut_obj(d):NULL;
        if(o){
            yyjson_mut_doc_set_root(d,o);yyjson_mut_obj_add_strcpy(d,o,"root_run",s->ai_run);
            yyjson_mut_obj_add_bool(d,o,"record_only",true);yyjson_mut_obj_add_bool(d,o,"authorization_restored",false);
            yyjson_mut_obj_add_strcpy(d,o,"result",yyjson_get_str(yyjson_obj_get(record,"reply")));
            const char *files=yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(plan),"attachments"));
            yyjson_mut_obj_add_strcpy(d,o,"attachments",files?files:"[]");
            yyjson_val *graph=yyjson_obj_get(record,"graph_record"),*nodes=yyjson_obj_get(graph,"nodes");
            yyjson_val *operation=yyjson_obj_get(graph,"operation_task");
            if(operation){
                yyjson_mut_val *snapshot=yyjson_val_mut_copy(d,operation);
                yyjson_mut_obj_put(snapshot,yyjson_mut_str(d,"granted"),yyjson_mut_bool(d,false));
                yyjson_mut_obj_add_val(d,o,"operation_task",snapshot);
            }else if(nodes)yyjson_mut_obj_add_val(d,o,"nodes",yyjson_val_mut_copy(d,nodes));
            state=yyjson_mut_write(d,0,NULL);
        }
        yyjson_mut_doc_free(d);yyjson_doc_free(plan);yyjson_doc_free(stored);
    }
    if(!ui_ai_service_get_state(s->ai,&service)){
        const char *control_run=service.active_run_id[0]?service.active_run_id:s->ai_handoff_run;
        if(control_run[0])(void)ui_ai_assistant_get(s->ai,control_run,&active);
    }
    if(active&&strstr(active,"\"control\":2")&&!strstr(active,"\"operation_task\""))s->assistant_manual=1;
    json_format(json,",\"general\":%s,\"manual\":%s,\"unified\":%s",s->ai_general?"true":"false",
        s->assistant_manual?"true":"false",s->ai_unified?"true":"false");
    if(s->ai_unified){
        assistant_context_choice_t context={0};char caption[640],proof[65]="";json_buffer_t options={0};
        json_format(json,",\"textOnly\":%s",s->ai_text_only?"true":"false");
        if(ai_assistant_can_revise(s))strcpy_s(caption,sizeof(caption),assistant_revision_caption);
        else (void)ai_composer_choices(s,&context,caption,&options);
        (void)ai_context_proof(&context,proof);
        json_append(json,",\"objectProof\":");json_string(json,proof);
        json_format(json,",\"ambiguous\":%s,\"objectChoices\":[",context.ambiguous?"true":"false");
        if(options.text&&!options.failed)json_append(json,options.text);free(options.text);json_append(json,"]");
        char history[128]="[]";int turns=ai_chat_quote(s,history,caption);
        json_append(json,",\"chatHistoryProof\":");json_string(json,history);
        json_append(json,",\"previousTurn\":");json_string(json,turns?s->ai_chat_last:"");
        json_format(json,",\"quoteTurns\":%d",turns);
        json_append(json,",\"copiedReply\":");json_id(json,s->ai_copied_reply);
        json_append(json,",\"copyFailed\":");json_id(json,s->ai_copy_failed);
        json_append(json,",\"chatMessages\":");json_append(json,s->ai_chat_messages?s->ai_chat_messages:"{\"items\":[]}");
        json_append(json,",\"composerScope\":");json_string(json,caption);
        json_append(json,",\"composerWorkCandidate\":");json_string(json,context.adopted_source);
        json_append(json,",\"composerWork\":");json_string(json,context.include_adopted?context.adopted_source:"");
    }
    json_append(json,",\"assistantTask\":");json_append(json,state?state:"null");
    ai_assistant_draft_json(s,json);
    json_append(json,",\"activeAssistant\":");json_append(json,active?active:"null");
    json_append(json,",\"undoNode\":");json_string(json,s->ai_undo_node);
    json_format(json,",\"repairUnavailable\":%s",s->ai_repair_failed[0]&&
        !strcmp(s->ai_repair_failed,s->ai_run)?"true":"false");
    json_append(json,",\"applicationCatalog\":");json_append(json,s->ai_general_catalog?s->ai_general_catalog:"null");
    assistant_submission_t *receipt=&s->ai_submission;
    if(!s->ai_price_ready){
        const char *version=ai_release_string(yyjson_obj_get(yyjson_doc_get_root(s->ai_release),"price"),"version",65);
        const char *message=s->ai_price_version[0]||(version&&!ai_assistant_price_current(version))?
            "计价已过期，请更新发行目录的计价文件。":s->ai_release?
            "计价文件与当前版本不匹配，请使用配套文件。":"计价文件缺失或无法读取，请检查发行目录。";
        json_append(json,",\"priceHint\":");json_string(json,message);
    }
    json_format(json,",\"priceReady\":%s,\"submission\":{\"phase\":%d,\"checking\":%s,\"id\":",s->ai_price_ready?"true":"false",
        receipt->phase,receipt->querying?"true":"false");
    json_string(json,receipt->id);json_append(json,",\"version\":");json_string(json,receipt->version);
    json_append(json,",\"attempt\":");json_string(json,receipt->attempt);
    json_append(json,",\"run\":");json_string(json,receipt->run);
    json_append(json,",\"message\":");json_string(json,receipt->message);
    json_format(json,",\"operation\":%s,\"native\":%s",receipt->operation?"true":"false",receipt->native?"true":"false");
    json_append(json,",\"subject\":");json_string(json,receipt->choice?receipt->choices[receipt->choice-1].title:"");
    json_append(json,",\"choices\":[");
    if(receipt->phase==AI_SUBMIT_CHOOSE)for(unsigned i=0;i<receipt->count;++i){
        if(i)json_append(json,",");
        json_string(json,receipt->choices[i].title);
    }
    json_append(json,"]}");
    json_format(json,",\"attachmentRevision\":%u,\"attachmentNotice\":",s->ai_attachment_revision);
    json_string(json,s->ai_attachment_notice?s->ai_attachment_notice:"");
    json_append(json,",\"draftAttachments\":[");
    for(unsigned i=0;i<s->ai_attachment_count;++i){
        assistant_attachment_t *file=&s->ai_attachments[i];if(i)json_append(json,",");
        json_append(json,"{\"name\":");json_string(json,file->name);
        json_append(json,",\"media\":");json_string(json,file->media);
        json_append(json,",\"hash\":");json_string(json,file->hash);
        json_format(json,",\"bytes\":%u,\"image\":\"%llu\",\"localOnly\":%s}",(unsigned)file->length,
            (unsigned long long)file->image,file->image&&!s->ai_unified?"true":"false");
    }
    json_append(json,"]");ui_ai_release(state);ui_ai_release(active);
}

static void ai_assistant_attachments_clear(host_window_t *s)
{
    for(unsigned i=0;i<s->ai_attachment_count;++i){
        if(s->ai_attachments[i].image)(void)ui_image_release(s->chrome_host,s->ai_attachments[i].image);
        free(s->ai_attachments[i].bytes);
    }
    s->ai_attachment_notice=NULL;memset(s->ai_attachments,0,sizeof(s->ai_attachments));s->ai_attachment_count=0;
}

#include "ai_composer_attachment.inc"

static ui_status_t ai_assistant_snapshot_files(host_window_t *s)
{
    if(!s->ai_attachment_count)return UI_STATUS_OK;
    char directory[4096];
    int n=snprintf(directory,sizeof(directory),"%s.attachments",s->ai_database_path);
    if(n<0||(size_t)n>=sizeof(directory))return UI_STATUS_LIMIT_EXCEEDED;
    wchar_t path[4096],absolute[4096],owned[4096];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,directory,-1,path,4096))return UI_STATUS_INVALID_ARGUMENT;
    DWORD length=GetFullPathNameW(path,4096,absolute,NULL);
    if(!length||length>=4096)return UI_STATUS_LIMIT_EXCEEDED;
    /* Content-addressed blob names can put an otherwise usable DB path past MAX_PATH. */
    if(!wcsncmp(absolute,L"\\\\?\\",4))n=swprintf_s(owned,4096,L"%ls",absolute);
    else if(!wcsncmp(absolute,L"\\\\",2))n=swprintf_s(owned,4096,L"\\\\?\\UNC\\%ls",absolute+2);
    else n=swprintf_s(owned,4096,L"\\\\?\\%ls",absolute);
    if(n<0||n+70>=4096)return UI_STATUS_LIMIT_EXCEEDED;
    if(!CreateDirectoryW(owned,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return UI_STATUS_PLATFORM_ERROR;
    for(unsigned i=0;i<s->ai_attachment_count;++i){
        assistant_attachment_t *file=&s->ai_attachments[i];
        if(swprintf_s(path,4096,L"%ls\\%hs.blob",owned,file->hash)<0)return UI_STATUS_LIMIT_EXCEEDED;
        HANDLE h=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);DWORD error=GetLastError();
        if(h==INVALID_HANDLE_VALUE){
            if(error!=ERROR_FILE_EXISTS&&error!=ERROR_ALREADY_EXISTS)return UI_STATUS_PLATFORM_ERROR;
            h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
            unsigned char *saved=malloc(file->length+1);DWORD count=0;
            int same=h!=INVALID_HANDLE_VALUE&&saved&&ReadFile(h,saved,(DWORD)file->length+1,&count,NULL)&&
                count==file->length&&!memcmp(saved,file->bytes,count);
            if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);free(saved);
            if(!same)return UI_STATUS_VALIDATION_FAILED;
            continue;
        }
        DWORD written=0;int ok=WriteFile(h,file->bytes,(DWORD)file->length,&written,NULL)&&written==file->length&&FlushFileBuffers(h);
        CloseHandle(h);if(!ok)return UI_STATUS_PLATFORM_ERROR;
    }
    return UI_STATUS_OK;
}

static ui_status_t ai_assistant_propose(host_window_t *s,host_action_t *action,const assistant_context_choice_t *choice,int technical)
{
    yyjson_doc *d=action->params?yyjson_read(action->params,strlen(action->params),0):NULL;
    yyjson_val *o=d?yyjson_doc_get_root(d):NULL,*selected=yyjson_obj_get(o,"targets"),*row;
    size_t count=technical?yyjson_arr_size(selected):0;ui_status_t status=UI_STATUS_VALIDATION_FAILED;
    ui_cap_target_t reads[16];ui_cap_target_v2_t fixed[16];
    char *history=NULL,*projection=NULL,*permissions=NULL;
    yyjson_doc *registered_read=NULL;assistant_context_choice_t read_choice;
    yyjson_mut_doc *pd=yyjson_mut_doc_new(NULL);yyjson_mut_val *allowed=pd?yyjson_mut_arr(pd):NULL;
    if(!yyjson_is_obj(o)||(technical&&!yyjson_is_arr(selected))||count>16||!allowed)goto done;
    yyjson_mut_doc_set_root(pd,allowed);
    for(size_t i=0;i<count;++i){
        row=yyjson_arr_get(selected,i);const char *id=yyjson_get_str(yyjson_obj_get(row,"instance")),*resource=yyjson_get_str(yyjson_obj_get(row,"resource"));
        yyjson_val *caps=yyjson_obj_get(row,"capabilities"),*profiles=yyjson_obj_get(row,"profiles");
        ui_app_instance_info_t app;if(!id||!resource||!get_instance(s,read_id(id),&app)||app.closing||!yyjson_is_arr(caps)||!yyjson_is_arr(profiles))goto done;
        memset(&reads[i],0,sizeof(reads[i]));reads[i].size=sizeof(reads[i]);reads[i].version=1;
        status=ui_capability_bind(app.host,resource,&reads[i]);if(status)goto done;
        memset(&fixed[i],0,sizeof(fixed[i]));fixed[i].size=sizeof(fixed[i]);fixed[i].version=2;
        status=ui_ai_edit_bind_target(s->ai,app.instance_id,resource,&fixed[i]);if(status)goto done;
        int write=0;size_t j,n;yyjson_val *cap;
        yyjson_arr_foreach(caps,j,n,cap){
            const char *name=yyjson_get_str(cap);char *raw=NULL;
            if(!name)goto done;
            ui_status_t described=ui_capability_describe_v2(app.host,name,&raw);
            yyjson_doc *desc=raw?yyjson_read(raw,strlen(raw),0):NULL;
            const char *effect=desc?yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(desc),"effect")):NULL;
            if(!described&&effect&&!strcmp(effect,"write"))write=1;
            yyjson_doc_free(desc);ui_capability_release(raw);
        }
        strcpy_s(fixed[i].scope_json,sizeof(fixed[i].scope_json),write?"{\"access\":\"write\"}":"{\"access\":\"read\"}");
        yyjson_mut_val *permission=yyjson_mut_obj(pd);
        yyjson_mut_obj_add_val(pd,permission,"capabilities",yyjson_val_mut_copy(pd,caps));
        yyjson_mut_obj_add_val(pd,permission,"profiles",yyjson_val_mut_copy(pd,profiles));
        yyjson_val *parameters=yyjson_obj_get(row,"parameters");
        if(parameters)yyjson_mut_obj_add_val(pd,permission,"parameters",yyjson_val_mut_copy(pd,parameters));
        yyjson_val *fields=yyjson_obj_get(row,"fields");
        if(fields)yyjson_mut_obj_add_val(pd,permission,"fields",yyjson_val_mut_copy(pd,fields));
        yyjson_mut_arr_add_val(allowed,permission);
    }
    if(choice){
        if(choice->registered_read){
            registered_read=ai_registered_read_scope(s,choice);if(!registered_read)goto done;
            read_choice=*choice;read_choice.operation[0]=0;read_choice.preset=yyjson_doc_get_root(registered_read);choice=&read_choice;
        }
        status=ai_context_scope(s,choice,pd,allowed,reads,fixed,&projection);
        if(status)goto done;
        if(choice->operation[0]&&!s->ai_submission.native){
            ui_app_instance_info_t app;
            assistant_submission_t *receipt=&s->ai_submission;
            if(!get_instance(s,reads[0].instance_id,&app)||app.closing){status=UI_STATUS_VALIDATION_FAILED;goto done;}
            status=ui_ai_operation_preflight(app.host,choice->operation,reads,
                receipt->readiness_hint,sizeof(receipt->readiness_hint));
            if(status){
                if(receipt->readiness_hint[0])receipt->message=receipt->readiness_hint;
                else if(status!=UI_STATUS_VALIDATION_FAILED)
                    receipt->message="当前应用尚未就绪。请检查此标签的编辑状态。草稿已保留。";
                goto done;
            }
        }
        count=1;
    }else if(technical)projection=ai_panel_edit_string(action->params,"projection");
    else projection=_strdup("{\"capabilities\":[],\"fields\":[]}");
    history=ai_panel_edit_string(action->params,"history");
    permissions=yyjson_mut_write(pd,0,NULL);
    ui_ai_assistant_attachment_t files[4];memset(files,0,sizeof(files));
    for(unsigned i=0;i<s->ai_attachment_count;++i){
        files[i].size=sizeof(files[i]);files[i].version=1;files[i].name_utf8=s->ai_attachments[i].name;
        files[i].media_type=s->ai_attachments[i].media;files[i].bytes=s->ai_attachments[i].bytes;files[i].byte_count=s->ai_attachments[i].length;
    }
    ui_ai_assistant_request_t q={0};q.size=sizeof(q);q.version=1;
    q.task.size=sizeof(q.task);q.task.version=1;q.task.client_request_id=action->token;q.task.input_utf8=action->answer;
    if(!projection||!permissions){status=UI_STATUS_OUT_OF_MEMORY;goto done;}
    char *configuration=NULL;status=ui_ai_model_get_state(s->ai,&configuration);if(status)goto done;
    yyjson_doc *config=yyjson_read(configuration,strlen(configuration),0);
    q.task.profile_id="deepseek";q.task.profile_revision=config?yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(config),"revision")):0;
    yyjson_doc_free(config);ui_ai_release(configuration);
    q.task.targets=reads;q.task.target_count=count;q.task.history_selection_json=history;q.task.disclosure_projection_json=projection;
    q.parent_run_id=action->command;
    q.targets=fixed;q.target_count=count;q.permissions_json=permissions;q.attachments=files;q.attachment_count=s->ai_attachment_count;
    status=ai_assistant_snapshot_files(s);if(status)goto done;
    char run[65];status=ui_ai_assistant_propose(s->ai,&q,run);
    if(!technical&&run[0])strcpy_s(s->ai_submission.run,65,run);
    if(!status){strcpy_s(s->ai_run,65,run);free(s->ai_stored_run);s->ai_stored_run=NULL;if(count&&s->assistant_manual){strcpy_s(s->ai_handoff_run,65,run);(void)ui_ai_assistant_control(s->ai,run,UI_AI_ASSISTANT_TAKEOVER);}}
done:
    free(history);free(projection);free(permissions);yyjson_mut_doc_free(pd);yyjson_doc_free(registered_read);yyjson_doc_free(d);return status;
}

#include "ai_assistant_submission.inc"

/* The page can name a displayed reply, never supply arbitrary clipboard data. */
static void ai_chat_copy(host_window_t *s,uint64_t sequence)
{
    if(!sequence||!s->ai_unified||!assistant_visible(s)||!s->ai_chat_messages)return;
    char id[48];snprintf(id,sizeof(id),"ai-copy-%llu",(unsigned long long)sequence);
    ui_element_presentation_t p={0};p.size=sizeof(p);
    if(ui_web_view_get_presentation(s->view,id,&p)||!p.visible||!p.enabled)return;
    yyjson_doc *d=yyjson_read(s->ai_chat_messages,strlen(s->ai_chat_messages),0);
    yyjson_val *rows=yyjson_obj_get(yyjson_doc_get_root(d),"items"),*item;
    size_t i,n;
    yyjson_arr_foreach(rows,i,n,item){
        if(yyjson_get_uint(yyjson_obj_get(item,"sequence"))!=sequence||
           !yyjson_equals_str(yyjson_obj_get(item,"role"),"assistant"))continue;
        const char *text=yyjson_get_str(yyjson_obj_get(item,"content"));
        int ok=text&&*text&&!ai_copy_text(s,text);
        s->ai_copied_reply=ok?sequence:0;s->ai_copy_failed=ok?0:sequence;
        ++s->ai_projection_generation;schedule_refresh(s);break;
    }
    yyjson_doc_free(d);
}

static int ai_assistant_action(host_window_t *s,host_action_t *a)
{
    if(!s->ai_general)return 0;
    ui_status_t status;
    if(!strcmp(a->action,"ai-chat-copy")){if(a->id)ai_chat_copy(s,read_id(a->id));return 1;}
    if(!strcmp(a->action,"ai-chat-pick")){
        if(s->ai_unified&&a->id&&strlen(a->id)==64&&strspn(a->id,"0123456789abcdef")==64){
            strcpy_s(s->ai_picked_scope,65,a->id);ai_projection_invalidate(s);++s->ai_projection_generation;schedule_refresh(s);
        }
        return 1;
    }
    if(!strcmp(a->action,"ai-chat-new")||!strcmp(a->action,"ai-chat-toggle-turn")||!strcmp(a->action,"ai-chat-toggle-object")){
        if(!s->ai_unified||!assistant_visible(s))return 1;
        if(!strcmp(a->action,"ai-chat-new")){
            ui_ai_service_state_t st={0};st.size=sizeof(st);st.version=1;
            if(ui_ai_service_get_state(s->ai,&st)||st.active_run_id[0]||
               s->ai_submission.phase==AI_SUBMIT_SAVING||s->ai_submission.phase==AI_SUBMIT_CHECK)return 1;
            s->ai_chat_id[0]=s->ai_chat_last[0]=s->ai_run[0]=s->ai_chat_excluded[0]=0;
            s->ai_picked_scope[0]=0;s->ai_text_only=1;
            free(s->ai_chat_messages);s->ai_chat_messages=NULL;
            memset(&s->ai_submission,0,sizeof(s->ai_submission));ai_assistant_attachments_clear(s);
        }else if(!strcmp(a->action,"ai-chat-toggle-object")){
            if(ai_assistant_can_revise(s))return 1;
            s->ai_text_only=!s->ai_text_only;s->ai_picked_scope[0]=0;
        }else if(a->id&&s->ai_chat_last[0]&&!strcmp(a->id,s->ai_chat_last))
            strcpy_s(s->ai_chat_excluded,65,s->ai_chat_excluded[0]?"":a->id);
        ai_projection_invalidate(s);++s->ai_projection_generation;schedule_refresh(s);return 1;
    }else if(!strcmp(a->action,"ai-model-catalog")){
        char *catalog=NULL;status=s->ai_development?ui_ai_assistant_catalog(s->ai,read_id(a->id),&catalog):UI_STATUS_PERMISSION_DENIED;
        if(!status){replace_text(&s->ai_general_catalog,catalog);}ui_ai_release(catalog);
    }else if(!strcmp(a->action,"ai-assistant-propose")){
        if(!s->ai_unified){ai_assistant_submit(s,a);schedule_refresh(s);}
        return 1;
    }
    else if(!strcmp(a->action,"ai-assistant-submission-check")){ai_assistant_submission_check(s,a);schedule_refresh(s);return 1;}
    else if(!strcmp(a->action,"ai-toggle-adopted-work")){
        assistant_context_choice_t context={0};char caption[640];
        if(s->ai_unified&&assistant_visible(s)&&!ai_assistant_can_revise(s)&&a->id&&
           ai_composer_scope(s,&context,caption)&&context.adopted_source[0]&&!strcmp(a->id,context.adopted_source)){
            strcpy_s(s->ai_excluded_adopted,65,context.include_adopted?context.adopted_source:"");
            ai_projection_invalidate(s);++s->ai_projection_generation;schedule_refresh(s);
        }
        return 1;
    }
    else if(!strcmp(a->action,"ai-discard-draft")){
        uint64_t generation=read_id(a->token);
        if(a->id&&!strcmp(a->id,s->ai_run)&&!strcmp(s->ai_draft_run,s->ai_run)&&
           generation==s->ai_draft_generation&&!ui_ai_assistant_discard_draft(s->ai,s->ai_run,generation)){
            ai_assistant_draft_clear(s);ai_projection_invalidate(s);++s->ai_projection_generation;
        }
        schedule_refresh(s);return 1;
    }
    else if(!strcmp(a->action,"ai-operation-repair")){
        if(a->id&&s->ai_run[0]&&!strcmp(a->id,s->ai_run)){
            char run[65];s->ai_repair_failed[0]=0;
            status=s->assistant_manual?UI_STATUS_PERMISSION_DENIED:
                ui_ai_assistant_repair_propose(s->ai,a->id,run);
            if(status)strcpy_s(s->ai_repair_failed,65,s->ai_run);
            else{
                strcpy_s(s->ai_run,65,run);
                free(s->ai_stored_run);s->ai_stored_run=NULL;s->ai_stored_id[0]=0;
                s->ai_query_pending=0;replace_text(&s->ai_query_error,"");
                ai_projection_invalidate(s);++s->ai_projection_generation;
            }
            schedule_refresh(s);
        }
        return 1;
    }
    else if(!strcmp(a->action,"ai-assistant-technical-propose"))status=s->ai_development?ai_assistant_propose(s,a,NULL,1):UI_STATUS_PERMISSION_DENIED;
    else if(!strcmp(a->action,"ai-attachment-add"))status=ai_assistant_attach(s);
    else if(!strcmp(a->action,"ai-attachment-clear")){ai_assistant_attachments_clear(s);status=UI_STATUS_OK;}
    else if(!strcmp(a->action,"ai-undo-view")){
        if(a->id&&!strcmp(a->id,s->ai_run)&&a->panel&&strlen(a->panel)<=64){
            strcpy_s(s->ai_undo_run,65,s->ai_run);strcpy_s(s->ai_undo_node,65,a->panel);
            ai_projection_invalidate(s);++s->ai_projection_generation;status=UI_STATUS_OK;
        }else status=UI_STATUS_INVALID_ARGUMENT;
    }
    else if(!strcmp(a->action,"ai-takeover")||!strcmp(a->action,"ai-return")){
        ui_ai_service_state_t state={0};state.size=sizeof(state);state.version=1;
        status=ui_ai_service_get_state(s->ai,&state);
        int manual=!strcmp(a->action,"ai-takeover");
        if(!status&&state.active_run_id[0]){
            status=ui_ai_assistant_control(s->ai,state.active_run_id,manual?UI_AI_ASSISTANT_TAKEOVER:UI_AI_ASSISTANT_RETURN);
            if(manual&&(status==UI_STATUS_OK||status==UI_STATUS_PENDING))strcpy_s(s->ai_handoff_run,65,state.active_run_id);
            if(!status&&!manual){s->assistant_manual=0;s->ai_handoff_run[0]=0;}
        }else if(!status){s->assistant_manual=manual;s->ai_handoff_run[0]=0;}
    }else if(!strcmp(a->action,"ai-assistant-answer"))
        status=ui_ai_graph_answer(s->ai,a->id,a->panel,a->command,a->token,a->answer);
    else return 0;
    if(status&&status!=UI_STATUS_PENDING&&status!=UI_STATUS_CANCELLED){
        char message[160];snprintf(message,sizeof(message),"助手操作未接纳（%d），草稿及原任务保持。",status);replace_text(&s->ai_error,message);
    }else replace_text(&s->ai_error,"");
    schedule_refresh(s);return 1;
}

static int ai_assistant_undo_snapshot(host_window_t *s,char hash[65],char **preview)
{
    *preview=NULL;hash[0]=0;char *raw=NULL;
    if(!s->ai_undo_node[0]||ui_ai_assistant_get(s->ai,s->ai_run,&raw))return 0;
    yyjson_doc *d=yyjson_read(raw,strlen(raw),0);yyjson_val *nodes=d?yyjson_obj_get(yyjson_doc_get_root(d),"nodes"):NULL,*n;
    size_t i,count;int ok=0;
    yyjson_arr_foreach(nodes,i,count,n){
        const char *id=yyjson_get_str(yyjson_obj_get(n,"node")),*binding=yyjson_get_str(yyjson_obj_get(n,"undo_binding")),*text=yyjson_get_str(yyjson_obj_get(n,"undo_preview"));
        if(id&&!strcmp(id,s->ai_undo_node)&&binding&&strlen(binding)==64&&text&&*text&&yyjson_is_true(yyjson_obj_get(n,"saved"))){
            strcpy_s(hash,65,binding);*preview=_strdup(text);ok=*preview!=NULL;break;
        }
    }
    yyjson_doc_free(d);ui_ai_release(raw);return ok;
}

static ui_status_t ai_assistant_undo_check(void *data,const char *run,const char *hash,uint64_t generation)
{
    host_window_t *s=data;char binding[65],*preview=NULL;
    if(s->exiting||!assistant_visible(s)||!s->ai_display_valid||strcmp(run,s->ai_run)||
       generation!=s->ai_display_generation||s->ai_projection_generation!=s->ai_projection_rendered||!ai_projection_marker(s))return UI_STATUS_PERMISSION_DENIED;
    int ok=ai_assistant_undo_snapshot(s,binding,&preview)&&!strcmp(hash,binding);
    ui_element_presentation_t p={0};p.size=sizeof(p);
    if(ok)ok=!ui_web_view_get_presentation(s->view,"ai-node-undo-preview",&p)&&p.visible&&p.rect.width>0&&p.rect.height>0&&!strcmp(preview,p.text_utf8);
    free(preview);return ok?UI_STATUS_OK:UI_STATUS_PERMISSION_DENIED;
}

static void ai_assistant_undo_bindings(host_window_t *s)
{
    char hash[65],*preview=NULL;
    int valid=ai_assistant_undo_snapshot(s,hash,&preview)&&
        ai_assistant_undo_check(s,s->ai_run,hash,s->ai_display_generation)==UI_STATUS_OK;
    free(preview);
    int same=valid&&!strcmp(hash,s->ai_undo_hash)&&s->ai_undo_generation==s->ai_display_generation;
    if(s->ai_undo_binding&&!same){
        ui_status_t status=ui_ai_graph_unbind(s->ai,s->ai_undo_binding);
        if(!status||status==UI_STATUS_NOT_FOUND){s->ai_undo_binding=0;s->ai_undo_hash[0]=0;}
    }
    if(valid&&!s->ai_undo_binding){
        ui_ai_assistant_undo_binding_t d={0};d.size=sizeof(d);d.version=1;d.view=s->view;
        d.control_id="ai-node-undo";d.run_id=s->ai_run;d.node_id=s->ai_undo_node;d.binding_hash=hash;
        d.generation=s->ai_display_generation;d.check=ai_assistant_undo_check;d.user_data=s;
        if(!ui_ai_assistant_bind_node_undo(s->ai,&d,&s->ai_undo_binding)){
            strcpy_s(s->ai_undo_hash,65,hash);s->ai_undo_generation=s->ai_display_generation;
        }
    }
}

static ui_status_t ai_assistant_draft_check(void *data,const char *run,const char *hash,uint64_t generation)
{
    host_window_t *s=data;ui_element_presentation_t adopt={0};adopt.size=sizeof(adopt);
    if(s->exiting||!assistant_visible(s)||!s->ai_display_valid||generation!=s->ai_display_generation||
       s->ai_projection_generation!=s->ai_projection_rendered||strcmp(run,s->ai_run)||
       strcmp(run,s->ai_preview_run)||strcmp(hash,s->ai_preview_hash)||!ai_projection_marker(s)||
       !ai_assistant_draft_displayed(s)||
       ui_web_view_get_presentation(s->view,"ai-draft-adopt",&adopt)||!adopt.visible||!adopt.enabled)
        return UI_STATUS_PERMISSION_DENIED;
    return UI_STATUS_OK;
}

static void ai_assistant_bindings(host_window_t *s)
{
    if(!s->ai||!s->ai_general||!s->view)return;
    if(s->ai_unified&&!s->ai_send_binding){
        ui_ai_assistant_send_binding_t send={0};
        send.size=sizeof(send);send.version=1;send.view=s->view;send.control_id="ai-model-propose";
        send.submit=ai_assistant_native_submit;send.user_data=s;
        (void)ui_ai_assistant_bind_light_send(s->ai,&send,&s->ai_send_binding);
    }
    char *disclosure=NULL;ui_status_t status=ui_ai_assistant_get_disclosure(s->ai,s->ai_run,&disclosure);
    yyjson_doc *current=!status&&disclosure?yyjson_read(disclosure,strlen(disclosure),0):NULL;
    yyjson_val *display=yyjson_doc_get_root(current);
    int plan=yyjson_is_str(yyjson_obj_get(display,"finite_plan"))||yyjson_is_true(yyjson_obj_get(display,"operation_review"));
    const char *current_hash=current?yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(current),"binding_hash")):NULL;
    int draft=yyjson_is_str(yyjson_obj_get(display,"draft_hash"));
    ui_ai_model_display_check_fn check=draft?ai_assistant_draft_check:ai_model_display_check;
    int valid=plan&&current_hash&&!strcmp(current_hash,s->ai_preview_hash)&&
        check(s,s->ai_run,current_hash,s->ai_display_generation)==UI_STATUS_OK;
    yyjson_doc_free(current);
    int same=valid&&!strcmp(s->ai_preview_hash,s->ai_assistant_binding_hash)&&s->ai_assistant_generation==s->ai_display_generation;
    if(s->ai_assistant_binding&&!same){
        status=ui_ai_graph_unbind(s->ai,s->ai_assistant_binding);
        if(!status||status==UI_STATUS_NOT_FOUND){s->ai_assistant_binding=0;s->ai_assistant_binding_hash[0]=0;}
    }
    if(valid&&!s->ai_assistant_binding){
        ui_ai_assistant_display_binding_t d={0};d.size=sizeof(d);d.version=1;
        d.binding.size=sizeof(d.binding);d.binding.version=1;d.binding.view=s->view;
        d.binding.control_id=draft?"ai-draft-adopt":"ai-model-confirm";d.binding.run_id=s->ai_run;d.binding.node_id="";
        d.binding.binding_hash=s->ai_preview_hash;d.binding.action=UI_AI_GRAPH_CONFIRM;
        d.generation=s->ai_display_generation;d.check=check;d.user_data=s;
        if(!ui_ai_assistant_bind_light_display(s->ai,&d,&s->ai_assistant_binding)){
            strcpy_s(s->ai_assistant_binding_hash,65,s->ai_preview_hash);s->ai_assistant_generation=s->ai_display_generation;
        }
    }
    ui_ai_release(disclosure);
    ai_assistant_undo_bindings(s);
}

static void ai_assistant_tick(host_window_t *s)
{
    if(!s->ai_general)return;
    int price=s->ai_price_version[0]&&ai_assistant_price_current(s->ai_price_version);
    if(s->ai_price_ready!=price){s->ai_price_ready=price;++s->ai_projection_generation;schedule_refresh(s);}
    char *selected=NULL,*active=NULL;ui_ai_service_state_t state={0};state.size=sizeof(state);state.version=1;
    if(s->ai_run[0])(void)ui_ai_assistant_get(s->ai,s->ai_run,&selected);
    if(!ui_ai_service_get_state(s->ai,&state)){
        const char *control_run=state.active_run_id[0]?state.active_run_id:s->ai_handoff_run;
        if(control_run[0])(void)ui_ai_assistant_get(s->ai,control_run,&active);
    }
    if(strcmp(selected?selected:"",s->ai_general_state?s->ai_general_state:"")||strcmp(active?active:"",s->ai_general_active?s->ai_general_active:"")){
        replace_text(&s->ai_general_state,selected?selected:"");replace_text(&s->ai_general_active,active?active:"");
        ++s->ai_projection_generation;schedule_refresh(s);
    }
    ui_ai_release(selected);ui_ai_release(active);
}

static void ai_assistant_free(host_window_t *s)
{
    free(s->ai_chat_messages);s->ai_chat_messages=NULL;
    ai_assistant_draft_clear(s);
    yyjson_doc_free(s->ai_release);s->ai_release=NULL;
    ai_assistant_attachments_clear(s);free(s->ai_general_catalog);free(s->ai_database_path);free(s->ai_general_state);free(s->ai_general_active);s->ai_general_state=s->ai_general_active=NULL;
    s->ai_general_catalog=s->ai_database_path=NULL;
}
