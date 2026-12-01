/* A newly finished task may evict older runs to make room for metering.
 * Retain only compact artwork snapshots, charged to the same Service budget. */
#define AO_ADOPTED_WORKS 8u

typedef struct as_adopted_work {
    struct as_adopted_work *next;
    ui_cap_resource_ref_v2_t resource;
    char operation[65],registration[65],run[65],revision[128],preview_hash[65];
    char *context,*image;
    size_t bytes;
} as_adopted_work_t;

static as_adopted_work_t **ao_adopted_slot(ui_ai_service_t *s,const ui_cap_resource_ref_v2_t *ref,
                                           const char *operation)
{
    as_adopted_work_t **link=&s->adopted_work;
    while(*link){
        const as_adopted_work_t *work=*link;
        const ui_cap_resource_ref_v2_t *previous=&work->resource;
        if(previous->instance_id==ref->instance_id&&previous->kind==ref->kind&&
           !strcmp(previous->resource_id,ref->resource_id)&&!strcmp(previous->host_epoch,ref->host_epoch)&&
           !strcmp(previous->open_epoch,ref->open_epoch)&&!strcmp(work->operation,operation))break;
        link=&(*link)->next;
    }
    return link;
}

static void ao_drop_adopted(ui_ai_service_t *s,as_adopted_work_t **link)
{
    as_adopted_work_t *work=*link;
    *link=work->next;s->bytes-=work->bytes;
    free(work->context);free(work->image);free(work);
}

static void ao_dispose_adopted(ui_ai_service_t *s)
{
    while(s->adopted_work)ao_drop_adopted(s,&s->adopted_work);
}

/* The terminal record is durable and the Service lock is held. The edit graph
 * is the verified commit packet, not the model's proposal or readback packet. */
static void ao_remember_adoption(ui_ai_service_t *s,ai_run_t *r)
{
    as_run_t *a=r->model&&!r->model->recovered?r->model->assistant:NULL;
    as_operation_t *op=a?a->operation:NULL;
    if(!op||!op->registration_hash[0]||!op->png||strcmp(r->outcome,"completed")||
       op->phase!=AO_DONE||op->committed!=1||op->verified!=1||!r->graph||r->graph->count!=1)return;
    const ag_node_t *commit=&r->graph->nodes[0];
    if(!commit->write||!commit->params)return;

    yyjson_doc *previous=op->adopted_context?yyjson_read(op->adopted_context,strlen(op->adopted_context),0):NULL;
    const char *goal=op->adopted_context?
        yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(previous),"original_goal")):r->input;
    yyjson_doc *args=yyjson_read(commit->params,strlen(commit->params),0);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *o=d?yyjson_mut_obj(d):NULL;
    char *context=NULL;
    if(o&&goal&&args&&yyjson_mut_obj_add_strcpy(d,o,"original_goal",goal)&&
       yyjson_mut_obj_add_strcpy(d,o,"capability",commit->capability)&&
       yyjson_mut_obj_add_val(d,o,"composition",yyjson_val_mut_copy(d,yyjson_doc_get_root(args)))&&
       yyjson_mut_obj_add_strcpy(d,o,"revision",op->revision)&&
       yyjson_mut_obj_add_strcpy(d,o,"preview_sha256",op->draft_hash))
        context=yyjson_mut_val_write(o,0,NULL);
    yyjson_mut_doc_free(d);yyjson_doc_free(args);yyjson_doc_free(previous);
    char *image=context?as_png_url(op->png,op->png_bytes):NULL;
    as_adopted_work_t *work=image?calloc(1,sizeof(*work)):NULL;
    if(!work){free(context);free(image);return;}
    work->resource=a->targets[0].resource;
    work->context=context;work->image=image;
    work->bytes=sizeof(*work)+strlen(context)+strlen(image)+2;
    strcpy_s(work->operation,sizeof(work->operation),op->id);
    strcpy_s(work->registration,sizeof(work->registration),op->registration_hash);
    strcpy_s(work->run,sizeof(work->run),r->id);
    strcpy_s(work->revision,sizeof(work->revision),op->revision);
    strcpy_s(work->preview_hash,sizeof(work->preview_hash),op->draft_hash);

    as_adopted_work_t **link=ao_adopted_slot(s,&work->resource,op->id);
    if(*link)ao_drop_adopted(s,link);
    if(work->bytes>UI_AI_MAX_BYTES-s->bytes){free(context);free(image);free(work);return;}
    unsigned count=1;
    for(link=&s->adopted_work;*link;link=&(*link)->next){
        if(count++==AO_ADOPTED_WORKS){ao_drop_adopted(s,link);break;}
    }
    work->next=s->adopted_work;s->adopted_work=work;s->bytes+=work->bytes;
}

ui_status_t ui_ai_assistant_adopted_source(ui_ai_service_t *s,const ui_cap_target_v2_t *target,
                                          const char *operation,char out[65])
{
    if(out)out[0]=0;
    if(!ai_ui(s)||!out||!ai_text(operation,64,0)||!ag_target_shape(target))return UI_STATUS_INVALID_ARGUMENT;
    ui_app_instance_info_t app;char *raw=NULL;
    ui_status_t status=ag_app(s,target,&app);
    if(!status)status=ui_cap_operation_get(app.host,operation,&raw,NULL);
    if(status)return status;
    yyjson_doc *spec=yyjson_read(raw,strlen(raw),0);
    yyjson_val *root=yyjson_doc_get_root(spec);
    char hash[65];status=UI_STATUS_NOT_FOUND;
    if(yyjson_obj_get(root,"adopted_revision_action")&&
       yyjson_equals_str(yyjson_obj_get(root,"resource"),target->resource.resource_id)&&
       !ui_cap_hash_bytes(raw,strlen(raw),hash)){
        EnterCriticalSection(&s->lock);
        const as_adopted_work_t *source=*ao_adopted_slot(s,&target->resource,operation);
        if(source&&!strcmp(source->registration,hash)){
            status=UI_STATUS_VALIDATION_FAILED;
            if(!strcmp(source->revision,target->expected_revision)){
                strcpy_s(out,65,source->run);status=UI_STATUS_OK;
            }
        }
        LeaveCriticalSection(&s->lock);
    }
    yyjson_doc_free(spec);free(raw);return status;
}

static ui_status_t ao_copy_adoption(ui_ai_service_t *s,as_operation_t *op,
                                    const ui_cap_target_v2_t *target,const char *id)
{
    EnterCriticalSection(&s->lock);
    const as_adopted_work_t *source=*ao_adopted_slot(s,&target->resource,op->id);
    ui_status_t status=UI_STATUS_VALIDATION_FAILED;
    if(source&&!strcmp(source->run,id)&&!strcmp(source->registration,op->registration_hash)&&
       !strcmp(source->revision,target->expected_revision)){
        op->adopted_context=ai_copy(source->context);op->adopted_image=ai_copy(source->image);
        status=UI_STATUS_OUT_OF_MEMORY;
        if(op->adopted_context&&op->adopted_image){
            strcpy_s(op->adopted_source,65,source->run);strcpy_s(op->adopted_hash,65,source->preview_hash);
            status=UI_STATUS_OK;
        }
    }
    LeaveCriticalSection(&s->lock);return status;
}

static int ao_add_adopted_context(yyjson_mut_doc *d,yyjson_mut_val *o,as_operation_t *op)
{
    if(!op||!op->adopted_context)return 1;
    yyjson_doc *data=yyjson_read(op->adopted_context,strlen(op->adopted_context),0);
    int ok=data&&yyjson_mut_obj_add_val(d,o,"adopted_work",yyjson_val_mut_copy(d,yyjson_doc_get_root(data)));
    yyjson_doc_free(data);return ok;
}

static ui_status_t ao_scope_actions(as_run_t *a,yyjson_doc *spec,const char *replacement,int adopted)
{
    ui_status_t status=ui_cap_hash_bytes(a->scope,strlen(a->scope),a->operation->registration_hash);
    if(status)return status;
    yyjson_mut_doc *d=yyjson_doc_mut_copy(spec,NULL);
    if(!d)return UI_STATUS_OUT_OF_MEMORY;
    yyjson_mut_val *root=yyjson_mut_doc_get_root(d),*rows=yyjson_mut_obj_get(root,"actions");
    for(size_t i=yyjson_mut_arr_size(rows);i>0;--i){
        yyjson_mut_val *action=yyjson_mut_arr_get(rows,i-1);
        int replaces=yyjson_mut_equals_str(yyjson_mut_obj_get(action,"capability"),replacement);
        if(replaces!=adopted)yyjson_mut_arr_remove(rows,i-1);
    }
    yyjson_mut_obj_remove_key(root,"adopted_revision_action");
    char *filtered=yyjson_mut_write(d,0,NULL);yyjson_mut_doc_free(d);
    if(!filtered)return UI_STATUS_OUT_OF_MEMORY;
    free(a->scope);a->scope=filtered;return UI_STATUS_OK;
}
