#define OP_DECLARATIONS 8u
#define OP_DECLARATION_BYTES 8192u

static const char *op_text(yyjson_val *o,const char *key,size_t maximum)
{
    yyjson_val *v=yyjson_obj_get(o,key);const char *s=yyjson_get_str(v);
    return s&&strlen(s)==yyjson_get_len(v)&&ui_cap_text(s,maximum,0)?s:NULL;
}

static int op_action_sources(yyjson_val *action,yyjson_val *fields,yyjson_val *read,yyjson_val *write)
{
    yyjson_val *identity=yyjson_obj_get(action,"identity"),*sources=yyjson_obj_get(action,"sources");
    yyjson_val *rp=yyjson_obj_get(read,"properties"),*wp=yyjson_obj_get(write,"properties");
    if(!yyjson_is_arr(identity)||yyjson_arr_size(identity)>16||!yyjson_is_obj(sources)||yyjson_obj_size(sources)>32)return 0;
    size_t i,n;yyjson_val *key,*value;
    yyjson_arr_foreach(identity,i,n,value){
        const char *name=yyjson_get_str(value);
        if(!name||strlen(name)!=yyjson_get_len(value)||!yyjson_obj_get(rp,name)||!yyjson_obj_get(wp,name)||
           !yyjson_equals_str(yyjson_obj_get(fields,name),"value")||yyjson_obj_get(sources,name))return 0;
        for(size_t j=0;j<i;++j)if(yyjson_equals_str(yyjson_arr_get(identity,j),name))return 0;
    }
    yyjson_obj_foreach(sources,i,n,key,value){
        const char *parameter=yyjson_get_str(key);size_t j,count;yyjson_val *field;
        if(strlen(parameter)!=yyjson_get_len(key)||!yyjson_obj_get(wp,parameter)||!yyjson_is_arr(value)||
           !yyjson_arr_size(value)||yyjson_arr_size(value)>16)return 0;
        yyjson_arr_foreach(value,j,count,field){
            const char *name=yyjson_get_str(field);
            if(!name||strlen(name)!=yyjson_get_len(field)||!yyjson_obj_get(fields,name))return 0;
        }
    }
    return 1;
}

static int op_projection(yyjson_val *fields,yyjson_val *schema)
{
    yyjson_val *properties=yyjson_obj_get(schema,"properties");
    const char *revision=op_text(yyjson_obj_get(properties,"revision"),"type",16);
    if(!revision||strcmp(revision,"string")||!yyjson_is_obj(fields)||
       !yyjson_obj_size(fields)||yyjson_obj_size(fields)>16||yyjson_obj_get(fields,"revision"))return 0;
    size_t i,n;yyjson_val *key,*value;
    yyjson_obj_foreach(fields,i,n,key,value){
        const char *field=yyjson_get_str(key);
        if(strlen(field)!=yyjson_get_len(key)||!ui_cap_text(field,127,0))return 0;
        const char *type=op_text(yyjson_obj_get(properties,field),"type",16);
        if(!type)return 0;
        if(yyjson_equals_str(value,"count")){if(strcmp(type,"array"))return 0;}
        else if(!yyjson_equals_str(value,"value")||
            (strcmp(type,"string")&&strcmp(type,"integer")&&strcmp(type,"number")&&strcmp(type,"boolean")))return 0;
    }
    return 1;
}
static int op_read_fields(yyjson_val *fields,yyjson_val *schema)
{
    if(!yyjson_is_arr(fields)||!yyjson_arr_size(fields)||yyjson_arr_size(fields)>16)return 0;
    yyjson_val *props=yyjson_obj_get(schema,"properties"),*field;size_t i,n;
    yyjson_arr_foreach(fields,i,n,field){
        const char *name=yyjson_get_str(field);
        if(!name||strlen(name)!=yyjson_get_len(field)||!ui_cap_text(name,127,0)||!yyjson_obj_get(props,name))return 0;
        for(size_t j=0;j<i;++j)if(yyjson_equals_str(yyjson_arr_get(fields,j),name))return 0;
    }
    return 1;
}

static capability_t *op_capability(registry_t *r,resource_t *resource,yyjson_val *spec,int write)
{
    const char *id=op_text(spec,"capability",255);
    capability_t *c=id?find_cap(r,id):NULL;
    if(!c||c->retiring||c->desc.target_kind!=resource->desc.kind||
       strcmp(c->desc.effect,write?"write":"read"))return NULL;
    if(write)return c->v2&&c->v2->edit&&c->v2->edit->risk==UI_EDIT_REVERSIBLE&&
        !c->v2->execution_policy?c:NULL;
    return !c->v2&&(!c->entry_target||!strcmp(c->entry_target->resource_id,resource->id))?c:NULL;
}

static int op_check_spec(registry_t *r,yyjson_val *root,yyjson_mut_doc *normalized)
{
    const char *resource=op_text(root,"resource",255);
    resource_t *target=resource?find_resource(r,resource):NULL;
    yyjson_val *observe=yyjson_obj_get(root,"observe"),*fields=yyjson_obj_get(observe,"fields");
    yyjson_val *actions=yyjson_obj_get(root,"actions"),*max=yyjson_obj_get(root,"max_actions");
    yyjson_val *adopted=yyjson_obj_get(root,"adopted_revision_action");
    yyjson_val *selection=yyjson_obj_get(root,"selection_field");
    const char *field=op_text(root,"selection_field",127);
    const char *replacement=op_text(root,"adopted_revision_action",255);
    if(!target||target->retiring||!yyjson_is_obj(root)||yyjson_obj_size(root)!=7u+(adopted!=NULL)+(selection!=NULL)||
       !yyjson_is_uint(yyjson_obj_get(root,"version"))||yyjson_get_uint(yyjson_obj_get(root,"version"))!=1||
       !op_text(root,"id",64)||!op_text(root,"title",127)||
       !yyjson_is_arr(actions)||yyjson_arr_size(actions)>8||
       (adopted&&(!replacement||yyjson_arr_size(actions)<2))||
       !yyjson_is_uint(max)||(!yyjson_get_uint(max))!=(!yyjson_arr_size(actions))||yyjson_get_uint(max)>8)return 0;

    yyjson_mut_val *copy=normalized?yyjson_mut_doc_get_root(normalized):NULL;
    capability_t *reader=op_capability(r,target,observe,0);if(!reader)return 0;
    if(selection&&(!field||adopted||yyjson_arr_size(actions)!=1||yyjson_get_uint(max)!=1||
       yyjson_obj_size(fields)!=1||!yyjson_equals_str(yyjson_obj_get(fields,field),"value")||
       ui_cap_json_validate(reader->input,"{}",2)))return 0;
    if(!yyjson_arr_size(actions)&&ui_cap_json_validate(reader->input,"{}",2))return 0;
    int replacement_found=0;
    for(size_t i=0;i<=yyjson_arr_size(actions);++i){
        yyjson_val *spec=i?yyjson_arr_get(actions,i-1):observe;
        capability_t *cap=i?op_capability(r,target,spec,1):reader;
        if(!cap)return 0;
        if(i&&replacement&&!strcmp(cap->id,replacement))replacement_found=1;
        if(normalized){
            if(yyjson_obj_size(spec)!=(i?3u:2u))return 0;
            for(size_t j=0;i&&j+1<i;++j)
                if(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(actions,j),"capability"),cap->id))return 0;
            yyjson_doc *input=yyjson_read(cap->input,strlen(cap->input),0),*output=yyjson_read(cap->output,strlen(cap->output),0);
            yyjson_mut_val *row=i?yyjson_mut_arr_get(yyjson_mut_obj_get(copy,"actions"),i-1):yyjson_mut_obj_get(copy,"observe");
            yyjson_doc *read=i?yyjson_read(reader->input,strlen(reader->input),0):NULL;
            yyjson_val *properties=yyjson_obj_get(yyjson_doc_get_root(input),"properties");
            yyjson_val *published=yyjson_obj_get(yyjson_doc_get_root(output),"properties");
            int selected_ok=!field||(yyjson_equals_str(yyjson_obj_get(yyjson_obj_get(published,field),"type"),"string")&&
                yyjson_obj_size(properties)==i&&(!i||(!yyjson_arr_size(yyjson_obj_get(spec,"identity"))&&
                !yyjson_obj_size(yyjson_obj_get(spec,"sources"))&&
                yyjson_equals_str(yyjson_obj_get(yyjson_obj_get(properties,field),"type"),"string"))));
            int ok=input&&output&&selected_ok&&(yyjson_arr_size(actions)?op_projection(fields,yyjson_doc_get_root(output)):
                op_read_fields(fields,yyjson_doc_get_root(output)))&&
                (!i||(read&&op_action_sources(spec,fields,yyjson_doc_get_root(read),yyjson_doc_get_root(input))))&&
                yyjson_mut_obj_add_val(normalized,row,"input_schema",yyjson_val_mut_copy(normalized,yyjson_doc_get_root(input)))&&
                yyjson_mut_obj_add_strcpy(normalized,row,"descriptor_hash",cap->hash);
            yyjson_doc_free(input);yyjson_doc_free(output);yyjson_doc_free(read);
            if(!ok)return 0;
        }else if(!yyjson_equals_str(yyjson_obj_get(spec,"descriptor_hash"),cap->hash))return 0;
    }
    return !adopted||replacement_found;
}

static operation_declaration_t *op_find(registry_t *registry,const char *id)
{
    for(operation_declaration_t *p=registry->operations;p;p=p->next)if(!strcmp(p->id,id))return p;
    return NULL;
}

static ui_status_t op_register(ui_host_t *host,const char *raw,ui_ai_operation_preflight_fn preflight,
    ui_ai_operation_preview_fn preview,void *user_data)
{
    registry_t *r;ui_status_t status=registry(host,&r);
    if(status)return status;
    if(!host->capability_read_entries||is_closing(r)||host->dispatch_blocked)return UI_STATUS_PERMISSION_DENIED;
    size_t length=bounded_length(raw,OP_DECLARATION_BYTES);
    if(!raw||length>OP_DECLARATION_BYTES||r->operation_count>=OP_DECLARATIONS)return UI_STATUS_LIMIT_EXCEEDED;
    char *canonical=NULL;status=ui_cap_json_canonicalize(raw,length,&canonical,&length);
    if(status)return status;
    yyjson_doc *d=yyjson_read(canonical,length,0);free(canonical);
    yyjson_val *root=yyjson_doc_get_root(d);
    const char *id=op_text(root,"id",64);
    if(!id){yyjson_doc_free(d);return UI_STATUS_VALIDATION_FAILED;}
    if(op_find(r,id)){yyjson_doc_free(d);return UI_STATUS_ALREADY_EXISTS;}
    yyjson_mut_doc *normalized=yyjson_doc_mut_copy(d,NULL);
    if(!status&&!normalized)status=UI_STATUS_OUT_OF_MEMORY;
    if(!status&&(((preview||preflight)&&!yyjson_arr_size(yyjson_obj_get(root,"actions")))||
                  (preview&&yyjson_obj_get(root,"selection_field"))||
                  (!preview&&yyjson_obj_get(root,"adopted_revision_action"))||
                  !op_check_spec(r,root,normalized)))status=UI_STATUS_VALIDATION_FAILED;
    char *json=!status?yyjson_mut_write(normalized,0,&length):NULL;
    yyjson_mut_doc_free(normalized);
    if(!status&&!json)status=UI_STATUS_OUT_OF_MEMORY;
    if(!status&&length>OP_DECLARATION_BYTES)status=UI_STATUS_LIMIT_EXCEEDED;
    size_t bytes=json?sizeof(operation_declaration_t)+length+strlen(id)+2:0;
    if(!status&&bytes>UI_CAPABILITY_CATALOG_BYTES-r->catalog_bytes)status=UI_STATUS_LIMIT_EXCEEDED;
    if(!status){
        operation_declaration_t *p=calloc(1,sizeof(*p));
        if(!p||!(p->id=ui_strdup(id))){free(p);status=UI_STATUS_OUT_OF_MEMORY;}
        else{
            p->json=json;p->preflight=preflight;p->preview=preview;p->user_data=user_data;p->next=r->operations;
            r->operations=p;r->catalog_bytes+=bytes;++r->operation_count;json=NULL;
        }
    }
    free(json);yyjson_doc_free(d);return status;
}

ui_status_t ui_ai_operation_register_with_preview(ui_host_t *host,const char *raw,
    ui_ai_operation_preflight_fn preflight,ui_ai_operation_preview_fn preview,void *user_data)
{
    return preview?op_register(host,raw,preflight,preview,user_data):UI_STATUS_INVALID_ARGUMENT;
}

ui_status_t ui_ai_operation_register_with_preflight(ui_host_t *host,const char *raw,
    ui_ai_operation_preflight_fn preflight,void *user_data)
{
    return op_register(host,raw,preflight,NULL,user_data);
}

ui_status_t ui_ai_operation_register(ui_host_t *host,const char *raw)
{return ui_ai_operation_register_with_preflight(host,raw,NULL,NULL);}

ui_status_t ui_cap_operation_get(ui_host_t *host,const char *id,char **out,int *with_preflight)
{
    registry_t *r;ui_status_t status=registry(host,&r);*out=NULL;
    if(status)return status;
    if(is_closing(r)||host->dispatch_blocked)return UI_STATUS_CANCELLED;
    operation_declaration_t *p=op_find(r,id);if(!p)return UI_STATUS_NOT_FOUND;
    yyjson_doc *d=yyjson_read(p->json,strlen(p->json),0);
    int live=d&&op_check_spec(r,yyjson_doc_get_root(d),NULL);yyjson_doc_free(d);
    if(!live)return UI_STATUS_NOT_FOUND;
    if(with_preflight)*with_preflight=p->preflight!=NULL;
    *out=ui_strdup(p->json);return *out?UI_STATUS_OK:UI_STATUS_OUT_OF_MEMORY;
}

static int op_preflight_live(ui_host_t *host,registry_t *r,resource_t *resource,uint64_t generation)
{
    return !is_closing(r)&&!host->dispatch_blocked&&!host->modal_component&&
        !resource->retiring&&r->generation==generation;
}

static ui_status_t op_preflight_revision(ui_host_t *host,registry_t *r,resource_t *resource,
    uint64_t generation,const char *expected)
{
    char actual[128];
    if(!op_preflight_live(host,r,resource,generation))return UI_STATUS_CANCELLED;
    ui_status_t status=revision(host,r,resource,actual);
    if(status)return status;
    if(!op_preflight_live(host,r,resource,generation))return UI_STATUS_CANCELLED;
    return strcmp(actual,expected)?UI_STATUS_VALIDATION_FAILED:UI_STATUS_OK;
}

ui_status_t ui_ai_operation_preview_supported(ui_host_t *host,const char *id,int *supported)
{
    if(supported)*supported=0;
    if(!supported||!ui_cap_text(id,64,0))return UI_STATUS_INVALID_ARGUMENT;
    char *live=NULL;ui_status_t status=ui_cap_operation_get(host,id,&live,NULL);
    free(live);if(status)return status;
    registry_t *r;status=registry(host,&r);
    if(!status)*supported=op_find(r,id)->preview!=NULL;
    return status;
}

ui_status_t ui_cap_operation_preview(ui_host_t *host,const char *id,const ui_ai_operation_preview_request_t *request,
    void **png,size_t *length)
{
    *png=NULL;*length=0;
    registry_t *r;ui_status_t status=registry(host,&r);if(status)return status;
    const ui_cap_target_t *fixed=request->target;
    operation_declaration_t *p=op_find(r,id);resource_t *resource=find_resource(r,fixed->resource_id);
    if(!p||!p->preview||!resource||fixed->instance_id!=r->instance||fixed->kind!=resource->desc.kind||
       strcmp(fixed->host_epoch,r->epoch)||strcmp(fixed->open_epoch,resource->epoch))return UI_STATUS_NOT_FOUND;
    yyjson_doc *doc=yyjson_read(p->json,strlen(p->json),0);
    yyjson_val *spec=yyjson_doc_get_root(doc),*row;size_t i,n;
    int permitted=0;
    if(doc&&op_check_spec(r,spec,NULL)&&yyjson_equals_str(yyjson_obj_get(spec,"resource"),resource->id)){
        yyjson_arr_foreach(yyjson_obj_get(spec,"actions"),i,n,row){
            if(yyjson_equals_str(yyjson_obj_get(row,"capability"),request->capability_id)){permitted=1;break;}
        }
    }
    yyjson_doc_free(doc);if(!permitted)return UI_STATUS_PERMISSION_DENIED;
    if(r->callbacks)return UI_STATUS_PENDING;
    uint64_t generation=r->generation;
    ++resource->references;enter(host,r);
    status=op_preflight_revision(host,r,resource,generation,fixed->expected_revision);
    if(!status){
        ui_rgba_desc_t frame={0};frame.size=sizeof(frame);
        status=p->preview(request,&frame,p->user_data);
        ui_status_t live=op_preflight_revision(host,r,resource,generation,fixed->expected_revision);
        if(live)status=live;
        if(!status){
            if(frame.size<sizeof(frame)||!frame.width||!frame.height||
               frame.width>UI_AI_PREVIEW_SIDE||frame.height>UI_AI_PREVIEW_SIDE||frame.stride>UI_AI_PREVIEW_SIDE*4u||
               frame.bytes>UI_AI_PREVIEW_SIDE*UI_AI_PREVIEW_SIDE*4u)status=UI_STATUS_LIMIT_EXCEEDED;
            else{
                ui_image_id_t image=0;
                status=ui_image_create(host,&frame,&image);
#ifdef _WIN32
                IStream *stream=NULL;
                if(!status)status=ui_image_png_stream(host,image,(void **)&stream);
                if(!status){
                    STATSTG stat={0};ULONG read=0;
                    if(FAILED(stream->lpVtbl->Stat(stream,&stat,STATFLAG_NONAME)))status=UI_STATUS_PLATFORM_ERROR;
                    else if(!stat.cbSize.QuadPart||stat.cbSize.QuadPart>UI_AI_PREVIEW_PNG_BYTES)status=UI_STATUS_LIMIT_EXCEEDED;
                    else{
                        *png=malloc((size_t)stat.cbSize.QuadPart);
                        if(!*png)status=UI_STATUS_OUT_OF_MEMORY;
                        else if(FAILED(stream->lpVtbl->Read(stream,*png,(ULONG)stat.cbSize.QuadPart,&read))||
                                read!=stat.cbSize.QuadPart){free(*png);*png=NULL;status=UI_STATUS_PLATFORM_ERROR;}
                        else *length=read;
                    }
                }
                if(stream)stream->lpVtbl->Release(stream);
#else
                if(!status)status=UI_STATUS_UNSUPPORTED;
#endif
                if(image)(void)ui_image_release(host,image);
            }
        }
    }
    --resource->references;leave(host,r);
    return status;
}

ui_status_t ui_ai_operation_preflight(ui_host_t *host,const char *id,const ui_cap_target_t *target,
    char *hint,size_t capacity)
{
    if(hint&&capacity)hint[0]=0;
    if(!hint||capacity<=UI_AI_OPERATION_HINT_BYTES||!ui_cap_text(id,64,0)||
       !target||target->size<sizeof(*target)||target->version!=1||
       !memchr(target->host_epoch,0,sizeof(target->host_epoch))||
       !memchr(target->open_epoch,0,sizeof(target->open_epoch))||
       !memchr(target->resource_id,0,sizeof(target->resource_id))||
       !memchr(target->scope_json,0,sizeof(target->scope_json))||
       !memchr(target->expected_revision,0,sizeof(target->expected_revision))||
       !ui_cap_text(target->expected_revision,127,0))return UI_STATUS_INVALID_ARGUMENT;
    if(strcmp(target->scope_json,"{\"access\":\"read\"}"))return UI_STATUS_PERMISSION_DENIED;
    registry_t *r;ui_status_t status=registry(host,&r);if(status)return status;
    operation_declaration_t *p=op_find(r,id);
    resource_t *resource=find_resource(r,target->resource_id);
    if(!p||!resource||target->instance_id!=r->instance||target->kind!=resource->desc.kind||
       strcmp(target->host_epoch,r->epoch)||strcmp(target->open_epoch,resource->epoch))return UI_STATUS_NOT_FOUND;
    uint64_t generation=r->generation;
    if(!op_preflight_live(host,r,resource,generation))return UI_STATUS_CANCELLED;
    if(r->callbacks)return UI_STATUS_PENDING;
    yyjson_doc *d=yyjson_read(p->json,strlen(p->json),0);
    yyjson_val *spec=yyjson_doc_get_root(d);
    int valid=yyjson_equals_str(yyjson_obj_get(spec,"resource"),resource->id)&&op_check_spec(r,spec,NULL);
    yyjson_doc_free(d);if(!valid)return UI_STATUS_NOT_FOUND;
    if(!p->preflight)return UI_STATUS_OK;
    char note[UI_AI_OPERATION_HINT_BYTES+1]={0};
    ui_cap_target_t fixed=*target;
    char expected[sizeof(fixed.expected_revision)];
    memcpy(expected,fixed.expected_revision,sizeof(expected));
    ++resource->references;enter(host,r);
    status=op_preflight_revision(host,r,resource,generation,expected);
    if(!status){
        status=p->preflight(&fixed,note,sizeof(note),p->user_data);
        ui_status_t current=op_preflight_revision(host,r,resource,generation,expected);
        if(current)status=current;
        else if(status==UI_STATUS_PERMISSION_DENIED&&!note[UI_AI_OPERATION_HINT_BYTES]&&
                ui_cap_text(note,UI_AI_OPERATION_HINT_BYTES,0))strcpy_s(hint,capacity,note);
    }
    --resource->references;leave(host,r);
    return status;
}

ui_status_t ui_ai_operation_list(ui_host_t *host,char **out)
{
    if(!out)return UI_STATUS_INVALID_ARGUMENT;
    *out=NULL;registry_t *r;ui_status_t status=registry(host,&r);
    if(status)return status;
    if(is_closing(r)||host->dispatch_blocked)return UI_STATUS_CANCELLED;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *rows=d?yyjson_mut_arr(d):NULL;
    if(!rows){yyjson_mut_doc_free(d);return UI_STATUS_OUT_OF_MEMORY;}yyjson_mut_doc_set_root(d,rows);
    for(operation_declaration_t *p=r->operations;p;p=p->next){
        yyjson_doc *v=yyjson_read(p->json,strlen(p->json),0);
        yyjson_val *root=yyjson_doc_get_root(v);
        int ok=v&&(!op_check_spec(r,root,NULL)||yyjson_mut_arr_add_val(rows,yyjson_val_mut_copy(d,root)));
        yyjson_doc_free(v);if(!ok){yyjson_mut_doc_free(d);return UI_STATUS_OUT_OF_MEMORY;}
    }
    *out=yyjson_mut_write(d,0,NULL);yyjson_mut_doc_free(d);
    return *out?UI_STATUS_OK:UI_STATUS_OUT_OF_MEMORY;
}
