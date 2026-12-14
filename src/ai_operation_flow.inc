/* One confirmed operation uses one Service and successive exact Coordinator
 * packets. Only the declared readback of the last persisted P4 receipt can
 * advance the observed revision. The original finite-plan path stays separate. */
static int ao_current(ui_ai_service_t *s,ai_run_t *r)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    const ui_cap_target_v2_t *fixed=&a->targets[0];
    ui_app_instance_info_t app;ui_cap_target_t live={0};live.size=sizeof(live);live.version=1;
    if(ag_app(s,fixed,&app)||ui_capability_bind(app.host,fixed->resource.resource_id,&live))return 0;
    const char *revision=op->phase==AO_VERIFY?op->next_revision:op->revision;
    if(live.instance_id!=fixed->resource.instance_id||live.kind!=fixed->resource.kind||
       strcmp(live.host_epoch,fixed->resource.host_epoch)||strcmp(live.open_epoch,fixed->resource.open_epoch)||
       strcmp(live.expected_revision,revision)||ag_app(s,fixed,&app))return 0;
    char *current=NULL;
    int ok=!ui_cap_operation_get(app.host,op->id,&current,NULL);
    if(ok&&op->registration_hash[0]){
        char hash[65];ok=!ui_cap_hash_bytes(current,strlen(current),hash)&&!strcmp(hash,op->registration_hash);
    }else if(ok)ok=!strcmp(current,a->scope);
    free(current);return ok;
}

/* This runs at the existing UI-owned gates with a root reference. The
 * registered callback and its guidance stay out of all request data. */
static int ao_require_ready(ui_ai_service_t *s,ai_run_t *r)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    if(!op||!op->check_readiness)return 1;
    char hint[UI_AI_OPERATION_HINT_BYTES+1]={0};
    ui_cap_target_t target=r->targets[0];
    strcpy_s(target.expected_revision,sizeof(target.expected_revision),op->revision);
    ui_app_instance_info_t app;
    ui_status_t status=ag_app(s,&a->targets[0],&app);
    if(!status)status=ui_ai_operation_preflight(app.host,op->id,&target,hint,sizeof(hint));
    if(!status)return 1;
    EnterCriticalSection(&s->lock);
    if(!r->terminal&&!r->cancel&&!a->stopped&&!s->store_failed&&s->phase==UI_AI_READY){
        const char *message=hint[0]?hint:status==UI_STATUS_VALIDATION_FAILED?
            "应用对象已变化。请重新选定对象后发起任务。":
            "当前应用尚未就绪。请检查本标签的编辑状态后发起任务。";
        strcpy_s(op->readiness_hint,sizeof(op->readiness_hint),message);
        as_stop(s,r,"operation_preflight_blocked");
    }
    LeaveCriticalSection(&s->lock);
    return 0;
}

static int ao_preflight(ui_ai_service_t *s,ai_run_t *r)
{
    as_run_t *a=r->model->assistant;
    if(a->composer_send&&!a->frame&&a->operation&&!a->operation->adopted_source[0]&&
       a->operation->phase==AO_GOAL&&!r->graph)return 1;
    return ao_require_ready(s,r);
}

static yyjson_val *ao_find(yyjson_val *rows,const char *key,const char *id)
{
    yyjson_val *row;size_t i,n;
    yyjson_arr_foreach(rows,i,n,row)if(yyjson_equals_str(yyjson_obj_get(row,key),id))return row;
    return NULL;
}

static int ao_includes(yyjson_val *values,const char *name)
{
    yyjson_val *v;size_t i,n;
    yyjson_arr_foreach(values,i,n,v)if(yyjson_equals_str(v,name))return 1;
    return 0;
}

static int ao_source(yyjson_val *source,yyjson_val *observations,yyjson_val *fields)
{
    if(yyjson_obj_size(source)==1)return yyjson_obj_get(source,"value")!=NULL;
    return yyjson_obj_size(source)==2&&ao_find(observations,"id",ag_str(source,"from"))&&
        yyjson_obj_get(fields,ag_str(source,"field"));
}

static yyjson_val *ao_value(yyjson_val *source,yyjson_val *facts)
{
    yyjson_val *literal=yyjson_obj_get(source,"value");
    return literal?literal:yyjson_obj_get(yyjson_obj_get(facts,ag_str(source,"from")),ag_str(source,"field"));
}

static int ao_observations_shape(yyjson_val *reads)
{
    size_t i,n;yyjson_val *row;
    if(!yyjson_is_arr(reads)||!yyjson_arr_size(reads)||yyjson_arr_size(reads)>4)return 0;
    yyjson_arr_foreach(reads,i,n,row){
        const char *id=ag_str(row,"id");yyjson_val *params=yyjson_obj_get(row,"parameters");
        if(yyjson_obj_size(row)!=2||!ai_id(id)||ao_find(reads,"id",id)!=row||
           !yyjson_is_obj(params)||yyjson_obj_size(params)>16)return 0;
    }
    return 1;
}

static int ao_compact_observe(yyjson_mut_doc *d,yyjson_mut_val *rows,const char *id,yyjson_mut_val *parameters)
{
    yyjson_mut_val *row=yyjson_mut_obj(d);
    return row&&parameters&&yyjson_mut_obj_add_strcpy(d,row,"id",id)&&
        yyjson_mut_obj_add_val(d,row,"parameters",parameters)&&yyjson_mut_arr_add_val(rows,row);
}

static yyjson_mut_val *ao_compact_value(yyjson_mut_doc *d,yyjson_val *value,yyjson_val *ref)
{
    yyjson_mut_val *binding=yyjson_mut_obj(d);
    if(!binding)return NULL;
    if(!ref)return value&&yyjson_mut_obj_add_val(d,binding,"value",yyjson_val_mut_copy(d,value))?binding:NULL;
    yyjson_val *source=yyjson_arr_get(ref,0),*field=yyjson_arr_get(ref,1);
    const char *id=yyjson_get_str(source),*name=yyjson_get_str(field);
    return yyjson_arr_size(ref)==2&&id&&name&&strlen(id)==yyjson_get_len(source)&&strlen(name)==yyjson_get_len(field)&&
        yyjson_mut_obj_add_strcpy(d,binding,"from",id)&&yyjson_mut_obj_add_strcpy(d,binding,"field",name)?binding:NULL;
}

/* Normalize the daily wire format into the same finite plan used by preview,
 * review, dispatch and readback. Only the catalog can define the write identity. */
static char *ao_compact_plan(yyjson_val *reply,yyjson_val *spec,const char *target_id)
{
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);char *result=NULL;
    if(!d)return NULL;
    yyjson_mut_val *plan=yyjson_mut_obj(d),*reads=plan?yyjson_mut_obj_add_arr(d,plan,"observations"):NULL;
    if(!reads)goto done;
    yyjson_mut_doc_set_root(d,plan);
    yyjson_val *read=yyjson_obj_get(reply,"read");
    if(read){
        if(yyjson_obj_size(reply)==1&&yyjson_is_obj(read)&&ao_compact_observe(d,reads,"target",yyjson_val_mut_copy(d,read)))
            result=yyjson_mut_write(d,0,NULL);
        goto done;
    }
    const char *cap=ag_str(reply,"action");
    yyjson_val *action=ao_find(yyjson_obj_get(spec,"actions"),"capability",cap);
    yyjson_val *args=yyjson_obj_get(reply,"args"),*refs=yyjson_obj_get(reply,"from"),*extra=yyjson_obj_get(reply,"reads");
    yyjson_val *expect=yyjson_obj_get(reply,"expect"),*progress=yyjson_obj_get(reply,"progress");
    if(!action||strlen(cap)!=yyjson_get_len(yyjson_obj_get(reply,"action"))||!yyjson_is_obj(args)||
       (refs&&!yyjson_is_obj(refs))||(extra&&!yyjson_is_obj(extra))||yyjson_obj_size(extra)>3||
       yyjson_obj_size(expect)!=1||yyjson_obj_size(args)+yyjson_obj_size(refs)>32||
       yyjson_obj_size(reply)!=3u+(refs!=NULL)+(extra!=NULL)+(progress!=NULL))goto done;

    yyjson_mut_val *parameters=yyjson_mut_obj(d),*locators=yyjson_mut_obj(d);
    if(!parameters||!locators)goto done;
    size_t i,n;yyjson_val *key,*value;
    yyjson_arr_foreach(yyjson_obj_get(action,"identity"),i,n,key){
        const char *name=yyjson_get_str(key);value=yyjson_obj_get(args,name);
        if(!value||!yyjson_mut_obj_add_val(d,locators,name,yyjson_val_mut_copy(d,value)))goto done;
    }
    if(!ao_compact_observe(d,reads,target_id,locators))goto done;
    yyjson_obj_foreach(extra,i,n,key,value){
        const char *id=yyjson_get_str(key);
        if(!ai_id(id)||strlen(id)!=yyjson_get_len(key)||!strcmp(id,target_id)||!yyjson_is_obj(value)||
           !ao_compact_observe(d,reads,id,yyjson_val_mut_copy(d,value)))goto done;
    }
    yyjson_obj_foreach(args,i,n,key,value){
        const char *name=yyjson_get_str(key);
        if(strlen(name)!=yyjson_get_len(key)||!yyjson_mut_obj_add_val(d,parameters,name,ao_compact_value(d,value,NULL)))goto done;
    }
    yyjson_obj_foreach(refs,i,n,key,value){
        const char *name=yyjson_get_str(key);
        if(strlen(name)!=yyjson_get_len(key)||yyjson_obj_get(args,name)||
           !yyjson_mut_obj_add_val(d,parameters,name,ao_compact_value(d,NULL,value)))goto done;
    }
    yyjson_obj_iter iter=yyjson_obj_iter_with(expect);
    key=yyjson_obj_iter_next(&iter);value=yyjson_obj_iter_get_val(key);
    const char *field=yyjson_get_str(key);
    yyjson_val *ref=yyjson_obj_get(value,"$ref");
    if(!field||strlen(field)!=yyjson_get_len(key)||(ref&&yyjson_obj_size(value)!=1)||
       (!ref&&!yyjson_is_num(value)&&!yyjson_is_str(value)&&!yyjson_is_bool(value)))goto done;

    yyjson_mut_val *writes=yyjson_mut_obj_add_arr(d,plan,"actions"),*write=writes?yyjson_mut_arr_add_obj(d,writes):NULL;
    yyjson_mut_val *goal=yyjson_mut_obj_add_obj(d,plan,"goal");
    if(write&&goal&&yyjson_mut_obj_add_str(d,write,"id","edit")&&yyjson_mut_obj_add_strcpy(d,write,"capability",cap)&&
       yyjson_mut_obj_add_strcpy(d,write,"readback",target_id)&&yyjson_mut_obj_add_val(d,write,"parameters",parameters)&&
       yyjson_mut_obj_add_strcpy(d,goal,"observation",target_id)&&yyjson_mut_obj_add_strcpy(d,goal,"field",field)&&
       yyjson_mut_obj_add_val(d,goal,"equals",ao_compact_value(d,value,ref))&&
       (!progress||yyjson_mut_obj_add_val(d,goal,"progress",yyjson_val_mut_copy(d,progress))))
        result=yyjson_mut_write(d,0,NULL);
done:
    yyjson_mut_doc_free(d);return result;
}

static int ao_validate_plan(yyjson_val *plan,yyjson_val *spec)
{
    yyjson_val *reads=yyjson_obj_get(plan,"observations"),*writes=yyjson_obj_get(plan,"actions"),*goal=yyjson_obj_get(plan,"goal");
    yyjson_val *fields=yyjson_obj_get(yyjson_obj_get(spec,"observe"),"fields");
    yyjson_val *progress=yyjson_obj_get(goal,"progress");
    if(yyjson_obj_size(plan)!=3||!ao_observations_shape(reads)||
       !yyjson_is_arr(writes)||!yyjson_arr_size(writes)||yyjson_arr_size(writes)>8||
       yyjson_obj_size(goal)!=(progress?4u:3u)||(progress&&!yyjson_equals_str(progress,"increase"))||
       !ao_find(reads,"id",ag_str(goal,"observation"))||!yyjson_obj_get(fields,ag_str(goal,"field"))||
       !ao_source(yyjson_obj_get(goal,"equals"),reads,fields))return 0;
    size_t i,n;yyjson_val *row;
    yyjson_arr_foreach(writes,i,n,row){
        yyjson_val *policy=ao_find(yyjson_obj_get(spec,"actions"),"capability",ag_str(row,"capability"));
        yyjson_val *read=ao_find(reads,"id",ag_str(row,"readback"));
        yyjson_val *params=yyjson_obj_get(row,"parameters"),*fixed=yyjson_obj_get(read,"parameters");
        yyjson_val *identity=yyjson_obj_get(policy,"identity"),*sources=yyjson_obj_get(policy,"sources");
        const char *id=ag_str(row,"id");
        if(yyjson_obj_size(row)!=4||!ai_id(id)||ao_find(writes,"id",id)!=row||!policy||!read||
           yyjson_obj_size(fixed)!=yyjson_arr_size(identity)||!yyjson_is_obj(params)||yyjson_obj_size(params)>32)return 0;
        size_t j,count;yyjson_val *v,*key;
        yyjson_arr_foreach(identity,j,count,v){
            const char *name=yyjson_get_str(v);
            yyjson_val *value=yyjson_obj_get(yyjson_obj_get(params,name),"value");
            if(!value||!yyjson_equals(value,yyjson_obj_get(fixed,name)))return 0;
        }
        yyjson_obj_foreach(params,j,count,key,v){
            const char *name=yyjson_get_str(key);
            if(!ao_source(v,reads,fields))return 0;
            if(!yyjson_obj_get(v,"value")&&!ao_includes(yyjson_obj_get(sources,name),ag_str(v,"field")))return 0;
        }
    }
    return 1;
}

static yyjson_mut_val *ao_parameters(yyjson_mut_doc *d,yyjson_val *bindings,yyjson_val *facts)
{
    yyjson_mut_val *params=yyjson_mut_obj(d);if(!params)return NULL;
    size_t i,n;yyjson_val *key,*binding;
    yyjson_obj_foreach(bindings,i,n,key,binding){
        yyjson_val *value=ao_value(binding,facts);
        if(!value||!yyjson_mut_obj_add_val(d,params,yyjson_get_str(key),yyjson_val_mut_copy(d,value)))return NULL;
    }
    return params;
}

/* Literal values are known now. Only the values of declared references wait. */
static int ao_literal_parameters(yyjson_val *schema,yyjson_val *bindings,char path[UI_CAP_JSON_PATH_BYTES])
{
    if(!yyjson_equals_str(yyjson_obj_get(schema,"type"),"object")||
       yyjson_obj_get(schema,"enum")||yyjson_obj_get(schema,"const"))return 0;
    yyjson_val *name,*binding;size_t i,n;
    yyjson_arr_foreach(yyjson_obj_get(schema,"required"),i,n,name){
        if(!yyjson_obj_getn(bindings,yyjson_get_str(name),yyjson_get_len(name))){
            ui_cap_json_path_prepend(path,yyjson_get_str(name),yyjson_get_len(name));
            return 0;
        }
    }
    yyjson_val *properties=yyjson_obj_get(schema,"properties");
    yyjson_obj_foreach(bindings,i,n,name,binding){
        yyjson_val *field=yyjson_obj_getn(properties,yyjson_get_str(name),yyjson_get_len(name));
        yyjson_val *literal=yyjson_obj_get(binding,"value");
        if(!field||(literal&&!ui_cap_json_value_matches(field,literal,path))){
            ui_cap_json_path_prepend(path,yyjson_get_str(name),yyjson_get_len(name));
            return 0;
        }
    }
    return 1;
}

static int ao_concrete_parameters(yyjson_val *schema,yyjson_mut_val *values,char path[UI_CAP_JSON_PATH_BYTES])
{
    char *raw=values?yyjson_mut_val_write(values,0,NULL):NULL;
    ui_cap_json_doc_t doc={0};
    int parsed=raw&&!ui_cap_parse(raw,strlen(raw),UI_CAPABILITY_OUTPUT_BYTES,&doc);
    int ok=parsed&&ui_cap_json_value_matches(schema,yyjson_doc_get_root(doc.doc),path);
    ui_cap_doc_free(&doc);free(raw);return ok;
}

static int ao_parameter_failure(ui_ai_service_t *s,ai_run_t *r,const char *group,size_t i,char path[UI_CAP_JSON_PATH_BYTES])
{
    char index[32];snprintf(index,sizeof(index),"%zu",i);
    ui_cap_json_path_prepend(path,"parameters",10);
    ui_cap_json_path_prepend(path,index,strlen(index));
    ui_cap_json_path_prepend(path,group,strlen(group));
    EnterCriticalSection(&s->lock);
    as_run_t *a=r->model->assistant;
    strcpy_s(a->operation->parameter_path,sizeof(a->operation->parameter_path),path);
    snprintf(a->final_result,sizeof(a->final_result),"方案参数不符合应用要求（%s）。本次任务未修改应用内容。",path);
    as_stop(s,r,"operation_parameter_invalid");
    LeaveCriticalSection(&s->lock);
    return 0;
}

static int ao_require_parameters(ui_ai_service_t *s,ai_run_t *r,yyjson_val *spec,yyjson_val *plan,yyjson_val *facts)
{
    yyjson_val *row;size_t i,n;
    char path[UI_CAP_JSON_PATH_BYTES]={0};
    if(!facts){
        yyjson_val *schema=yyjson_obj_get(yyjson_obj_get(spec,"observe"),"input_schema");
        yyjson_arr_foreach(yyjson_obj_get(plan,"observations"),i,n,row){
            if(!ui_cap_json_value_matches(schema,yyjson_obj_get(row,"parameters"),path))
                return ao_parameter_failure(s,r,"observations",i,path);
        }
    }
    yyjson_arr_foreach(yyjson_obj_get(plan,"actions"),i,n,row){
        yyjson_val *action=ao_find(yyjson_obj_get(spec,"actions"),"capability",ag_str(row,"capability"));
        yyjson_val *schema=yyjson_obj_get(action,"input_schema"),*bindings=yyjson_obj_get(row,"parameters");
        int ok;
        if(facts){
            yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
            ok=d&&ao_concrete_parameters(schema,ao_parameters(d,bindings,facts),path);
            yyjson_mut_doc_free(d);
        }else ok=ao_literal_parameters(schema,bindings,path);
        if(!ok)return ao_parameter_failure(s,r,"actions",i,path);
    }
    return 1;
}

/* -1 invalid proof, 0 still needed, 1 exact match, 2 crossed a monotone goal. */
static int ao_goal(yyjson_val *plan,yyjson_val *facts)
{
    yyjson_val *goal=yyjson_obj_get(plan,"goal");
    yyjson_val *observed=yyjson_obj_get(yyjson_obj_get(facts,ag_str(goal,"observation")),ag_str(goal,"field"));
    yyjson_val *expected=ao_value(yyjson_obj_get(goal,"equals"),facts);
    if(!observed||!expected)return -1;
    if(yyjson_obj_get(goal,"progress")){
        if(!yyjson_is_uint(observed)||!yyjson_is_uint(expected))return -1;
        if(yyjson_get_uint(observed)>yyjson_get_uint(expected))return 2;
    }
    return yyjson_equals(observed,expected)?1:0;
}

static int ao_advances(yyjson_val *plan,yyjson_val *old,yyjson_val *fresh)
{
    yyjson_val *goal=yyjson_obj_get(plan,"goal");
    if(!yyjson_obj_get(goal,"progress"))return 1;
    const char *id=ag_str(goal,"observation"),*field=ag_str(goal,"field");
    return yyjson_get_uint(yyjson_obj_get(yyjson_obj_get(fresh,id),field))>
           yyjson_get_uint(yyjson_obj_get(yyjson_obj_get(old,id),field));
}

static yyjson_mut_val *ao_project(yyjson_mut_doc *d,yyjson_val *raw,yyjson_val *fields,const char *revision,int receipt)
{
    if(!yyjson_equals_str(yyjson_obj_get(raw,"revision"),revision))return NULL;
    yyjson_mut_val *object=yyjson_mut_obj(d);if(!object)return NULL;
    yyjson_val *key,*mode;size_t i,n;
    yyjson_obj_foreach(fields,i,n,key,mode){
        const char *name=yyjson_get_str(key);yyjson_val *value=yyjson_obj_get(raw,name);
        if(receipt&&!value)continue;
        if(yyjson_equals_str(mode,"count")){
            if(!yyjson_is_arr(value)||!yyjson_mut_obj_add_uint(d,object,name,yyjson_arr_size(value)))return NULL;
        }else if((!yyjson_is_str(value)&&!yyjson_is_num(value)&&!yyjson_is_bool(value))||
                !yyjson_mut_obj_add_val(d,object,name,yyjson_val_mut_copy(d,value)))return NULL;
    }
    return object;
}

static char *ao_observe(ai_graph_t *g,yyjson_val *spec,const char *revision)
{
    yyjson_val *fields=yyjson_obj_get(yyjson_obj_get(spec,"observe"),"fields");
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *rows=d?yyjson_mut_obj(d):NULL;
    int ok=rows!=NULL;if(ok)yyjson_mut_doc_set_root(d,rows);
    for(unsigned i=0;ok&&i<g->count;++i){
        ag_node_t *n=&g->nodes[i];yyjson_doc *output=n->result?yyjson_read(n->result,strlen(n->result),0):NULL;
        yyjson_doc *params=yyjson_read(n->params,strlen(n->params),0);
        yyjson_val *data=yyjson_doc_get_root(output),*locators=yyjson_doc_get_root(params),*key,*value;size_t j,count;
        ok=!strcmp(n->outcome,"completed")&&!strcmp(n->revision,revision)&&params;
        /* If a read declares an identity as observed, verify the app returned
         * the selected object's value. No locator is taken from a model reply. */
        yyjson_obj_foreach(locators,j,count,key,value)if(yyjson_obj_get(fields,yyjson_get_str(key))&&
            !yyjson_equals(value,yyjson_obj_get(data,yyjson_get_str(key))))ok=0;
        if(ok)ok=yyjson_mut_obj_add_val(d,rows,n->id,ao_project(d,data,fields,revision,0));
        yyjson_doc_free(output);yyjson_doc_free(params);
    }
    char *raw=ok?yyjson_mut_write(d,0,NULL):NULL;yyjson_mut_doc_free(d);return raw;
}

static int ao_packet_node(yyjson_mut_doc *d,yyjson_mut_val *nodes,const char *id,const char *operation,
                          yyjson_val *cap,yyjson_val *parameters,const char *prior)
{
    yyjson_mut_val *node=yyjson_mut_obj(d),*deps=yyjson_mut_arr(d);
    return node&&deps&&(!prior||yyjson_mut_arr_add_strcpy(d,deps,prior))&&
        yyjson_mut_obj_add_strcpy(d,node,"id",id)&&yyjson_mut_obj_add_strcpy(d,node,"operation_id",operation)&&
        yyjson_mut_obj_add_strcpy(d,node,"capability",ag_str(cap,"capability"))&&yyjson_mut_obj_add_uint(d,node,"target",0)&&
        yyjson_mut_obj_add_val(d,node,"params",yyjson_val_mut_copy(d,parameters))&&
        yyjson_mut_obj_add_val(d,node,"constraint",yyjson_val_mut_copy(d,yyjson_obj_get(cap,"input_schema")))&&
        yyjson_mut_obj_add_val(d,node,"dependencies",deps)&&yyjson_mut_arr_add_val(nodes,node);
}

static ui_status_t ao_packet(ui_ai_service_t *s,ai_run_t *r,yyjson_val *spec,yyjson_val *plan,
                             yyjson_val *action,yyjson_val *parameters,int phase,const char *revision)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;ai_graph_t *old=r->graph;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *o=d?yyjson_mut_obj(d):NULL,*nodes=d?yyjson_mut_arr(d):NULL;
    char id[65];int ok=o&&nodes;
    if(ok&&action){
        snprintf(id,sizeof(id),"edit-%u",op->attempted+1);
        yyjson_val *cap=ao_find(yyjson_obj_get(spec,"actions"),"capability",ag_str(action,"capability"));
        ok=ao_packet_node(d,nodes,id,id,cap,parameters,NULL);
    }else if(ok){
        yyjson_val *read;size_t i,n;const char *prior=NULL;
        yyjson_arr_foreach(yyjson_obj_get(plan,"observations"),i,n,read){
            snprintf(id,sizeof(id),"observe-%u-%zu",op->attempted,i+1);
            const char *name=ag_str(read,"id");
            if(!ao_packet_node(d,nodes,name,id,yyjson_obj_get(spec,"observe"),yyjson_obj_get(read,"parameters"),prior)){ok=0;break;}
            prior=name;
        }
    }
    if(ok){yyjson_mut_doc_set_root(d,o);ok=yyjson_mut_obj_add_val(d,o,"nodes",nodes);}
    char *raw=ok?yyjson_mut_write(d,0,NULL):NULL;yyjson_mut_doc_free(d);
    if(!raw)return UI_STATUS_OUT_OF_MEMORY;
    ui_cap_target_v2_t target=a->targets[0];strcpy_s(target.expected_revision,128,revision);
    ui_ai_graph_request_t q={0};q.size=sizeof(q);q.version=1;q.client_request_id=r->client;
    q.input_utf8=r->input;q.graph_json=raw;q.targets=&target;q.target_count=1;
    ai_graph_t *g=NULL;ui_status_t status=ag_build(s,&q,&g);free(raw);
    if(status)return status==UI_STATUS_PENDING?UI_STATUS_VALIDATION_FAILED:status;
    uint64_t version=old?old->version:0;
    char signature[256],hash[65];
    ui_cap_hash_bytes(g->json,strlen(g->json),hash);
    snprintf(signature,sizeof(signature),"%s:%s:%llu:%s",r->id,s->session,(unsigned long long)(version+1),hash);
    status=ui_cap_hash_bytes(signature,strlen(signature),g->binding);
    EnterCriticalSection(&s->lock);
    if(!status&&(r->cancel||a->stopped||a->control!=AS_CONTROL_AI||s->phase!=UI_AI_READY||
       s->store_failed||s->close_requested||s->active!=(int)(r-s->runs)||r->graph!=old))status=UI_STATUS_CANCELLED;
    if(!status&&r->refs!=1)status=UI_STATUS_PENDING;
    if(!status){
        g->admitted=1;g->version=version+1;g->persisted=version;g->confirmed=action!=NULL;g->scope_until=a->until;
        /* Keep the Coordinator's structural charge. Actual model requests
         * remain in the one root ledger and are never reserved by this packet. */
        r->graph=g;op->phase=phase;a->stage=AS_EXECUTING;
        if(action){
            ++op->attempted;
            strcpy_s(op->readback,65,ag_str(action,"readback"));
            strcpy_s(op->capability,256,ag_str(action,"capability"));
        }
        if(phase==AO_VERIFY){ai_graph_free(s,op->last_commit);op->last_commit=old;}
        else ai_graph_free(s,old);
        g=NULL;
    }
    ai_graph_free(s,g);LeaveCriticalSection(&s->lock);return status;
}

static int ao_ready(ui_ai_service_t *s,ai_run_t *r)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    return r->model->confirmation_saved&&!r->cancel&&!a->stopped&&a->control==AS_CONTROL_AI&&
        a->until&&ai_now(s)<a->until&&!a->fee_unknown&&as_policy_ready(&a->policy)&&
        s->model_config&&r->model->revision==s->model_config->revision&&
        (op->phase==AO_OBSERVE||op->phase==AO_QUERY||(op->granted&&(op->phase==AO_APPLY||op->phase==AO_VERIFY)));
}

static char *ao_items(ai_run_t *r,yyjson_val *plan,yyjson_val *facts)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    yyjson_doc *spec=yyjson_read(a->scope,strlen(a->scope),0);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *o=d?yyjson_mut_obj(d):NULL,*options=d?yyjson_mut_arr(d):NULL;
    int ok=spec&&o&&options&&yyjson_mut_obj_add_strcpy(d,o,"user_goal",r->input)&&yyjson_mut_obj_add_strcpy(d,o,"revision",op->revision)&&
        yyjson_mut_obj_add_val(d,o,"observations",yyjson_val_mut_copy(d,facts))&&
        yyjson_mut_obj_add_val(d,o,"goal",yyjson_val_mut_copy(d,yyjson_obj_get(plan,"goal")));
    yyjson_val *row;size_t i,n;
    yyjson_arr_foreach(yyjson_obj_get(plan,"actions"),i,n,row){
        if(!ok)break;
        yyjson_mut_val *option=yyjson_mut_obj(d),*params=ao_parameters(d,yyjson_obj_get(row,"parameters"),facts);
        yyjson_val *registered=ao_find(yyjson_obj_get(yyjson_doc_get_root(spec),"actions"),"capability",ag_str(row,"capability"));
        ok=option&&ao_concrete_parameters(yyjson_obj_get(registered,"input_schema"),params,NULL)&&
            yyjson_mut_obj_add_strcpy(d,option,"id",ag_str(row,"id"))&&
            yyjson_mut_obj_add_strcpy(d,option,"capability",ag_str(row,"capability"))&&
            yyjson_mut_obj_add_val(d,option,"parameters",params)&&yyjson_mut_arr_add_val(options,option);
    }
    if(ok)ok=yyjson_mut_obj_add_val(d,o,"permitted_actions",options);
    char *context=ok?yyjson_mut_val_write(o,0,NULL):NULL;yyjson_mut_val *items=d?yyjson_mut_arr(d):NULL,*item=d?yyjson_mut_obj(d):NULL;
    ok=context&&items&&item&&yyjson_mut_obj_add_str(d,item,"role","user")&&
        yyjson_mut_obj_add_strcpy(d,item,"content",context)&&yyjson_mut_arr_add_val(items,item);
    if(ok)yyjson_mut_doc_set_root(d,items);
    char *raw=ok?yyjson_mut_write(d,0,NULL):NULL;free(context);yyjson_mut_doc_free(d);yyjson_doc_free(spec);
    if(raw&&strlen(raw)>AI_CONTEXT){free(raw);return NULL;}return raw;
}

static void ao_continue(ui_ai_service_t *s,ai_run_t *r,yyjson_val *spec,yyjson_val *plan,yyjson_val *facts)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    int goal=ao_goal(plan,facts);
    int adopting=op->png&&op->phase==AO_REVIEW&&op->granted;
    if(goal==1&&!adopting){
        yyjson_val *g=yyjson_obj_get(plan,"goal");
        char *value=yyjson_val_write(yyjson_obj_get(yyjson_obj_get(facts,ag_str(g,"observation")),ag_str(g,"field")),0,NULL);
        snprintf(a->final_result,sizeof(a->final_result),"已核对目标。实际读回 %s。%s",value?value:"",op->verified?"":"已有目标值，本次无需修改。");
        if(op->selected_text){
            const char *text=ag_str(yyjson_obj_get(facts,ag_str(g,"observation")),ag_str(g,"field"));
            snprintf(a->final_result,sizeof(a->final_result),"%s\n\n%s",op->verified?
                "已替换选段，并在原文档中核对。":"选段已是目标内容，没有修改。",text);
        }
        free(value);op->phase=AO_DONE;return;
    }
    if(goal&&!(goal==1&&adopting)){as_stop(s,r,"operation_goal_unverified");return;}
    if(op->repair_source[0]||op->png){
        if(op->attempted||op->phase!=AO_REVIEW||!op->granted){
            as_stop(s,r,"operation_goal_unverified");return;
        }
        yyjson_val *action=yyjson_arr_get(yyjson_obj_get(plan,"actions"),0);
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *bound=d?ao_parameters(d,yyjson_obj_get(action,"parameters"),op->png?facts:NULL):NULL;
        char *raw=bound?yyjson_mut_val_write(bound,0,NULL):NULL;
        yyjson_doc *params=raw?yyjson_read(raw,strlen(raw),0):NULL;
        ui_status_t status=params?ao_packet(s,r,spec,plan,action,yyjson_doc_get_root(params),AO_APPLY,op->revision):
            UI_STATUS_VALIDATION_FAILED;
        yyjson_doc_free(params);free(raw);yyjson_mut_doc_free(d);
        if(status&&status!=UI_STATUS_PENDING)as_stop(s,r,"operation_proposal_rejected");
        return;
    }
    if(op->attempted>=op->limit||a->used>=a->policy.requests){as_stop(s,r,"operation_limit");return;}
    char *items=ao_items(r,plan,facts);
    if(!items){as_stop(s,r,"operation_context_limit");return;}
    EnterCriticalSection(&s->lock);
    if(!r->cancel&&!a->stopped&&a->control==AS_CONTROL_AI&&!s->close_requested&&s->phase==UI_AI_READY){
        strcpy_s(a->frame_input,sizeof(a->frame_input),items);a->frame=AO_FRAME;a->node=0;
        a->response[0]=0;op->phase=AO_NEXT;a->stage=AS_FRAME_QUEUED;
        (void)ai_start_locked(s);
    }
    LeaveCriticalSection(&s->lock);free(items);
}

static int ao_single_question(as_operation_t *op,yyjson_val *reply)
{
    const char *text=ag_str(reply,"question");
    if(yyjson_obj_size(reply)!=1||strlen(text)!=yyjson_get_len(yyjson_obj_get(reply,"question"))||!ai_text(text,1024,0))return 0;
    strcpy_s(op->question,sizeof(op->question),text);return 1;
}

static int ao_settled(ai_graph_t *g)
{
    if(!g||g->dirty||g->version!=g->persisted)return 0;
    for(unsigned i=0;i<g->count;++i)if(g->nodes[i].state!=AG_COLLECTED)return 0;
    return 1;
}

static int ao_unapplied_step(as_operation_t *op,ai_graph_t *g)
{
    if(op->phase!=AO_APPLY||!g->failed||g->unknown||g->count!=1)return 0;
    ai_edit_t *edit=g->nodes[0].edit;
    return edit&&edit->phase==AE_DONE&&edit->effect==UI_CAP2_EFFECT_NONE&&!edit->committed;
}

static void ao_review(ui_ai_service_t *s,ai_run_t *r)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;ai_graph_t *g=r->graph;
    char plan[65],facts[65],scope[65],identity[544];
    if(ui_cap_hash_bytes(op->plan,strlen(op->plan),plan)||ui_cap_hash_bytes(op->facts,strlen(op->facts),facts)||
       ui_cap_hash_bytes(r->plan,strlen(r->plan),scope)){as_stop(s,r,"operation_identity");return;}
    snprintf(identity,sizeof(identity),"%s:%s:%s:%s:%s:%s%s%s",r->id,s->session,op->revision,plan,facts,scope,
        op->png?":":"",op->draft_hash);
    if(ui_cap_hash_bytes(identity,strlen(identity),g->binding)){as_stop(s,r,"operation_identity");return;}
    op->phase=AO_REVIEW;g->needs_scope=1;ag_dirty(g);
    EnterCriticalSection(&s->lock);a->stage=AS_PLAN_WAIT;LeaveCriticalSection(&s->lock);
}

#include "ai_operation_visual.inc"

/* Called under the Service lock. The UI reaches AS_RESPONSE only after the
 * original frame and its accepted usage have been saved by the worker. */
static int ao_format_retry_allowed(ui_ai_service_t *s,ai_run_t *r)
{
    am_run_t *m=r->model;as_run_t *a=m->assistant;as_operation_t *op=a->operation;
    const as_ticket_t *first=&a->tickets[0];
    return a->composer_send&&op->preview&&!a->frame&&op->phase==AO_GOAL&&a->stage==AS_RESPONSE&&
        !r->graph&&r->committed&&s->active==(int)(r-s->runs)&&
        m->confirmation_saved&&m->preview&&m->ordinal==1&&a->used==1&&a->used<a->policy.requests&&
        m->net.sent&&m->net.finished&&m->net.response_complete&&
        first->entered==2&&first->ended&&first->priced&&!first->unknown&&!a->estimated&&
        a->known<a->policy.budget&&s->model_config&&m->revision==s->model_config->revision&&as_send_allowed(s,r);
}

static int ao_retry_format(ui_ai_service_t *s,ai_run_t *r,size_t response_bytes)
{
    am_run_t *m=r->model;as_run_t *a=m->assistant;
    EnterCriticalSection(&s->lock);int allowed=ao_format_retry_allowed(s,r);LeaveCriticalSection(&s->lock);
    if(!allowed)return 0;

    yyjson_read_err error={0};
    yyjson_doc *response=yyjson_read_opts(a->response,response_bytes,0,NULL,&error);
    yyjson_doc_free(response);
    /* Syntactically valid but disallowed JSON, limits and allocation failures
     * retain the normal rejection path. No part of the reply is resent. */
    if(error.code<YYJSON_READ_ERROR_UNEXPECTED_CONTENT||error.code>YYJSON_READ_ERROR_LITERAL)return 0;
    if(!ao_current(s,r)){as_stop(s,r,"operation_target_changed");return 0;}
    if(!ao_require_ready(s,r))return 0;

    size_t byte=error.pos+1;
    char notice[288];
    snprintf(notice,sizeof(notice),"The previous reply was not valid JSON. The parser stopped at UTF-8 byte %zu (1-based). "
        "Generate one new complete JSON object for the same request.",byte);
    yyjson_doc *initial=yyjson_read(m->preview,strlen(m->preview),0);
    yyjson_mut_doc *request=initial?yyjson_doc_mut_copy(initial,NULL):NULL;
    yyjson_mut_val *items=request?yyjson_mut_doc_get_root(request):NULL;
    char *frame=items&&as_native_input(request,items,NULL,notice,NULL)?yyjson_mut_write(request,0,NULL):NULL;
    yyjson_mut_doc_free(request);yyjson_doc_free(initial);
    int queued=0;
    if(frame&&strlen(frame)<=AI_CONTEXT){
        EnterCriticalSection(&s->lock);
        if(ao_format_retry_allowed(s,r)){
            strcpy_s(a->frame_input,sizeof(a->frame_input),frame);
            a->operation->format_error_byte=byte;
            a->frame=AO_FORMAT_RETRY_FRAME;a->node=0;a->response[0]=0;a->stage=AS_FRAME_QUEUED;
            queued=ai_start_locked(s);
        }
        LeaveCriticalSection(&s->lock);
    }
    free(frame);return queued;
}

/* The initial trusted send can offer one named selection. A model request
 * cannot name another resource, change the projection or send a second read. */
static void ao_selection_request(ui_ai_service_t *s,ai_run_t *r,yyjson_val *spec,yyjson_val *facts)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    const char *field=ag_str(spec,"selection_field");
    yyjson_val *observed=yyjson_obj_get(facts,"target"),*value=yyjson_obj_get(observed,field);
    if(!op->selected_text||!a->composer_send||a->frame||!op->inspecting||op->attempted||
       yyjson_obj_size(observed)!=1||!yyjson_is_str(value)||yyjson_get_len(value)!=strlen(yyjson_get_str(value))||
       !as_current(s,r)){as_stop(s,r,"operation_target_changed");return;}
    if(a->used>=a->policy.requests){as_stop(s,r,"operation_limit");return;}
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *o=d?yyjson_mut_obj(d):NULL;
    int ok=o&&yyjson_mut_obj_add_str(d,o,"user_goal",r->input)&&
        yyjson_mut_obj_add_str(d,o,"revision",op->revision)&&
        yyjson_mut_obj_add_str(d,o,"field",field)&&
        yyjson_mut_obj_add_str(d,o,"selection",yyjson_get_str(value))&&
        yyjson_mut_obj_add_val(d,o,"action",yyjson_val_mut_copy(d,yyjson_arr_get(yyjson_obj_get(spec,"actions"),0)));
    if(ok){
        op->phase=AO_GOAL;
        ok=as_queue_frame(s,r,AO_SELECTION_FRAME,0,d,o);
    }
    yyjson_mut_doc_free(d);
    if(!ok)as_stop(s,r,"operation_context_limit");
}

static void ao_selection_review(ui_ai_service_t *s,ai_run_t *r,yyjson_val *spec,yyjson_val *reply)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    const char *field=ag_str(spec,"selection_field");
    yyjson_val *args=yyjson_obj_get(reply,"args"),*text=yyjson_obj_get(args,field);
    if(!op->selected_text||!op->inspecting||!ao_settled(r->graph)||op->attempted||
       !as_current(s,r)){as_stop(s,r,"operation_target_changed");return;}
    if(ao_single_question(op,reply)){as_stop(s,r,"operation_needs_input");return;}
    int shape=yyjson_obj_size(reply)==3&&yyjson_obj_size(args)==1&&yyjson_is_str(text)&&
        yyjson_get_len(text)&&strlen(yyjson_get_str(text))==yyjson_get_len(text)&&
        yyjson_equals(args,yyjson_obj_get(reply,"expect"));
    char *raw=shape?ao_compact_plan(reply,spec,"target"):NULL;
    yyjson_doc *proposal=raw&&strlen(raw)<=AO_PLAN_BYTES?yyjson_read(raw,strlen(raw),0):NULL;
    yyjson_val *plan=yyjson_doc_get_root(proposal);
    if(!proposal||!ao_validate_plan(plan,spec))as_stop(s,r,"operation_proposal_rejected");
    else if(ao_require_parameters(s,r,spec,plan,NULL)){
        strcpy_s(op->plan,sizeof(op->plan),raw);
        ao_review(s,r);
    }
    yyjson_doc_free(proposal);free(raw);
}

static void ao_ui_step(ui_ai_service_t *s,ai_run_t *r,yyjson_val *spec,yyjson_val *plan)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;ai_graph_t *g=r->graph;
    int stage=as_stage(s,a);ui_status_t status=UI_STATUS_OK;
    if(op->phase==AO_VISUAL){
        if(stage==AS_RESPONSE)ao_visual_reply(s,r,spec,plan);
        return;
    }
    if(op->repair_source[0]&&op->phase==AO_GOAL&&stage==AS_RESPONSE){
        status=ao_validate_plan(plan,spec)&&as_current(s,r)?
            ao_packet(s,r,spec,plan,NULL,NULL,AO_OBSERVE,op->revision):UI_STATUS_VALIDATION_FAILED;
        if(status&&status!=UI_STATUS_PENDING)as_stop(s,r,"operation_proposal_rejected");
        return;
    }
    if((op->phase==AO_GOAL||op->phase==AO_NEXT)&&stage==AS_RESPONSE){
        char *canonical=NULL;size_t length=0,response_bytes=strlen(a->response);
        if(response_bytes>AO_PLAN_BYTES||ui_cap_json_canonicalize(a->response,response_bytes,&canonical,&length)){
            if((response_bytes>AO_PLAN_BYTES||!ao_retry_format(s,r,response_bytes))&&!a->stopped)
                as_stop(s,r,"operation_invalid_response");
            return;
        }
        yyjson_doc *response=yyjson_read(canonical,length,0);yyjson_val *reply=yyjson_doc_get_root(response);
        if(op->phase==AO_GOAL&&a->frame==AO_SELECTION_FRAME){
            ao_selection_review(s,r,spec,reply);
            yyjson_doc_free(response);free(canonical);return;
        }
        yyjson_val *inspect=yyjson_obj_get(reply,"inspect");
        if(op->selected_text&&op->phase==AO_GOAL&&!a->frame&&inspect){
            if(yyjson_obj_size(reply)!=1||!yyjson_is_obj(inspect)||yyjson_obj_size(inspect)||g||!as_current(s,r)){
                as_stop(s,r,"operation_proposal_rejected");
            }else{
                static const char read[]="{\"observations\":[{\"id\":\"target\",\"parameters\":{}}]}";
                yyjson_doc *q=yyjson_read(read,sizeof(read)-1,0);
                strcpy_s(op->plan,sizeof(op->plan),read);
                status=q?ao_packet(s,r,spec,yyjson_doc_get_root(q),NULL,NULL,AO_QUERY,op->revision):UI_STATUS_OUT_OF_MEMORY;
                if(!status)op->inspecting=1;
                else if(status!=UI_STATUS_PENDING)as_stop(s,r,"operation_proposal_rejected");
                yyjson_doc_free(q);
            }
            yyjson_doc_free(response);free(canonical);return;
        }
        if(a->composer_send&&op->phase==AO_GOAL&&(yyjson_obj_get(reply,"read")||yyjson_obj_get(reply,"action"))){
            char *expanded=ao_compact_plan(reply,spec,"target");
            yyjson_doc_free(response);free(canonical);canonical=expanded;
            length=canonical?strlen(canonical):0;
            response=length&&length<=AO_PLAN_BYTES?yyjson_read(canonical,length,0):NULL;
            reply=yyjson_doc_get_root(response);
        }
        const char *answer=ag_str(reply,"reply");
        if(a->composer_send&&op->phase==AO_GOAL&&yyjson_obj_size(reply)==1&&
           ai_text(answer,AO_PLAN_BYTES,0)&&strlen(answer)==yyjson_get_len(yyjson_obj_get(reply,"reply"))){
            EnterCriticalSection(&s->lock);
            strcpy_s(r->reply,UI_AI_MAX_REPLY+1,answer);r->reply_length=strlen(answer);
            strcpy_s(a->final_result,sizeof(a->final_result),answer);op->phase=AO_DONE;a->stage=AS_DONE;
            (void)ai_start_locked(s);LeaveCriticalSection(&s->lock);
        }
        else if(ao_single_question(op,reply))as_stop(s,r,"operation_needs_input");
        else if(op->phase==AO_GOAL){
            int query=a->composer_send&&yyjson_obj_size(reply)==1&&ao_observations_shape(yyjson_obj_get(reply,"observations"));
            if(length>AO_PLAN_BYTES||(!query&&(op->selected_text||!ao_validate_plan(reply,spec)))||!as_current(s,r))status=UI_STATUS_VALIDATION_FAILED;
            else if(ao_require_parameters(s,r,spec,reply,NULL)){
                strcpy_s(op->plan,sizeof(op->plan),canonical);
                status=ao_packet(s,r,spec,reply,NULL,NULL,query?AO_QUERY:AO_OBSERVE,op->revision);
            }
        }else{
            yyjson_val *write=ao_find(yyjson_obj_get(plan,"actions"),"id",ag_str(reply,"action"));
            yyjson_doc *evidence=yyjson_read(op->facts,strlen(op->facts),0);
            yyjson_mut_doc *params=yyjson_mut_doc_new(NULL);
            yyjson_mut_val *bound=write&&params?ao_parameters(params,yyjson_obj_get(write,"parameters"),yyjson_doc_get_root(evidence)):NULL;
            char *text=bound?yyjson_mut_val_write(bound,0,NULL):NULL;yyjson_doc *values=text?yyjson_read(text,strlen(text),0):NULL;
            yyjson_val *concrete=yyjson_obj_get(reply,"parameters");
            int selection=a->composer_send&&yyjson_obj_size(reply)==1&&
                yyjson_get_len(yyjson_obj_get(reply,"action"))==strlen(ag_str(reply,"action"));
            if(selection)concrete=yyjson_doc_get_root(values);
            if(!op->granted||!ao_settled(g)||op->attempted>=op->limit||!values||!as_current(s,r)||
               (!selection&&(yyjson_obj_size(reply)!=3||!yyjson_equals_str(yyjson_obj_get(reply,"revision"),op->revision)||
                 !yyjson_is_obj(concrete)||!yyjson_equals(yyjson_doc_get_root(values),concrete))))
                status=UI_STATUS_PERMISSION_DENIED;
            else status=ao_packet(s,r,spec,plan,write,concrete,AO_APPLY,op->revision);
            yyjson_doc_free(values);free(text);yyjson_mut_doc_free(params);yyjson_doc_free(evidence);
        }
        yyjson_doc_free(response);free(canonical);
        if(status&&status!=UI_STATUS_PENDING)as_stop(s,r,"operation_proposal_rejected");
        return;
    }
    if(!ao_settled(g)||op->phase==AO_GOAL||op->phase==AO_NEXT||op->phase==AO_DONE)return;
    if(g->failed){
        if(ao_unapplied_step(op,g)&&!ao_preflight(s,r))return;
        as_stop(s,r,"operation_step_unconfirmed");return;
    }
    if(op->phase==AO_APPLY){
        ag_node_t *n=&g->nodes[0];ai_edit_t *e=n->edit;
        if(!e||e->phase!=AE_DONE||!e->committed||e->effect!=UI_CAP2_EFFECT_APPLIED||!e->transaction[0]||
           !e->undo_id[0]||!n->revision[0]||!strcmp(n->revision,op->revision)||strcmp(n->revision,e->revision_after)){
            as_stop(s,r,"operation_receipt_unverified");return;
        }
        yyjson_doc *d=n->result?yyjson_read(n->result,strlen(n->result),0):NULL;
        yyjson_mut_doc *p=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *value=p?ao_project(p,yyjson_doc_get_root(d),yyjson_obj_get(yyjson_obj_get(spec,"observe"),"fields"),n->revision,1):NULL;
        char *receipt=value?yyjson_mut_val_write(value,0,NULL):NULL;
        int ok=receipt&&strlen(receipt)<=AG_RESULT;
        if(ok){strcpy_s(op->receipt_facts,sizeof(op->receipt_facts),receipt);strcpy_s(op->next_revision,128,n->revision);}
        free(receipt);yyjson_mut_doc_free(p);yyjson_doc_free(d);
        if(!ok){as_stop(s,r,"operation_receipt_unverified");return;}
        op->committed=op->attempted;
        status=ao_packet(s,r,spec,plan,NULL,NULL,AO_VERIFY,op->next_revision);
        if(status&&status!=UI_STATUS_PENDING)as_stop(s,r,"operation_readback_rejected");
        return;
    }
    if(!as_current(s,r)){as_stop(s,r,"operation_target_changed");return;}
    if(op->phase==AO_REVIEW){
        if(!g->confirmed)return;
        op->granted=1;
        yyjson_doc *d=yyjson_read(op->facts,strlen(op->facts),0);
        ao_continue(s,r,spec,plan,yyjson_doc_get_root(d));yyjson_doc_free(d);return;
    }
    const char *revision=op->phase==AO_VERIFY?op->next_revision:op->revision;
    char *observations=ao_observe(g,spec,revision);
    yyjson_doc *fresh=observations?yyjson_read(observations,strlen(observations),0):NULL;
    yyjson_val *facts=yyjson_doc_get_root(fresh);
    int ok=fresh&&strlen(observations)<=AO_FACT_BYTES&&(op->phase==AO_QUERY||ao_goal(plan,facts)>=0);
    if(ok&&op->phase==AO_VERIFY){
        yyjson_doc *last=yyjson_read(op->facts,strlen(op->facts),0),*receipt=yyjson_read(op->receipt_facts,strlen(op->receipt_facts),0);
        yyjson_val *actual=yyjson_obj_get(facts,op->readback),*key,*value;size_t i,n;
        ok=receipt&&yyjson_is_obj(actual)&&ao_advances(plan,yyjson_doc_get_root(last),facts);
        yyjson_obj_foreach(yyjson_doc_get_root(receipt),i,n,key,value)
            if(!yyjson_equals(value,yyjson_obj_get(actual,yyjson_get_str(key))))ok=0;
        yyjson_doc_free(last);yyjson_doc_free(receipt);
    }
    if(ok){
        strcpy_s(op->facts,sizeof(op->facts),observations);
        if(op->phase==AO_QUERY&&op->inspecting)ao_selection_request(s,r,spec,facts);
        else if(op->phase==AO_QUERY){
            snprintf(a->final_result,sizeof(a->final_result),"已读取当前对象。\n%s",op->facts);
            op->phase=AO_DONE;
        }else if(op->phase==AO_OBSERVE){
            if(ao_require_parameters(s,r,spec,plan,facts)){
                if(!op->preview)ao_review(s,r);
                else{
                    status=ao_render_draft(s,r,plan,facts);
                    if(status)as_stop(s,r,"operation_preview_rejected");
                    else if(ao_enqueue_visual(s,r,""))ao_show_unchecked(s,r);
                }
            }
        }
        else{
            strcpy_s(op->revision,128,op->next_revision);op->verified=op->committed;
            ao_continue(s,r,spec,plan,facts);
            if(op->last_commit&&op->phase==AO_DONE){
                /* The verify packet has settled. Restore the actual edit and its
                 * existing undo receipt to the terminal graph, without rearming it. */
                EnterCriticalSection(&s->lock);
                ai_graph_t *commit=op->last_commit;
                commit->version=g->version;commit->persisted=g->persisted;commit->confirmed=0;
                commit->needs_scope=0;commit->scope_until=0;ag_dirty(commit);
                r->graph=commit;op->last_commit=NULL;ai_graph_free(s,g);
                LeaveCriticalSection(&s->lock);
            }
        }
    }else as_stop(s,r,"operation_observation_unverified");
    yyjson_doc_free(fresh);free(observations);
}

static void ao_ui(ui_ai_service_t *s,ai_run_t *r)
{
    as_run_t *a=r->model->assistant;
    if(r->terminal||r->cancel||a->stopped||a->control!=AS_CONTROL_AI||!r->model->confirmed||s->store_failed)return;
    if(a->until&&ai_now(s)>=a->until){as_stop(s,r,"operation_deadline");return;}
    if(a->fee_unknown||!as_policy_ready(&a->policy)){as_stop(s,r,"operation_billing_unavailable");return;}
    if(!s->model_config||r->model->revision!=s->model_config->revision){as_stop(s,r,"operation_model_changed");return;}
    EnterCriticalSection(&s->lock);
    int eligible=!r->refs&&s->active==(int)(r-s->runs);
    if(eligible)++r->refs;LeaveCriticalSection(&s->lock);
    if(!eligible)return;
    yyjson_doc *spec=yyjson_read(a->scope,strlen(a->scope),0);
    yyjson_doc *plan=yyjson_read(a->operation->plan,strlen(a->operation->plan),0);
    if(spec)ao_ui_step(s,r,yyjson_doc_get_root(spec),yyjson_doc_get_root(plan));else as_stop(s,r,"operation_scope_unavailable");
    yyjson_doc_free(plan);yyjson_doc_free(spec);
    EnterCriticalSection(&s->lock);--r->refs;LeaveCriticalSection(&s->lock);
}

static void ao_snapshot(ui_ai_service_t *s,ai_run_t *r,yyjson_mut_doc *d,yyjson_mut_val *root)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    yyjson_mut_val *o=yyjson_mut_obj(d);if(!o)return;
    unsigned committed=op->committed;
    if(r->graph&&op->phase==AO_APPLY&&r->graph->nodes[0].edit&&
       r->graph->nodes[0].edit->committed&&r->graph->nodes[0].edit->phase==AE_DONE)committed=op->attempted;
    yyjson_mut_obj_add_int(d,o,"phase",op->phase);yyjson_mut_obj_add_bool(d,o,"granted",op->granted!=0);
    yyjson_mut_obj_add_strcpy(d,o,"plan",op->plan);yyjson_mut_obj_add_strcpy(d,o,"facts",op->facts);
    yyjson_mut_obj_add_strcpy(d,o,"revision",op->revision);yyjson_mut_obj_add_strcpy(d,o,"candidate_revision",op->next_revision);
    yyjson_mut_obj_add_strcpy(d,o,"action",op->capability);yyjson_mut_obj_add_strcpy(d,o,"question",op->question);
    if(op->parameter_path[0])yyjson_mut_obj_add_strcpy(d,o,"parameter_path",op->parameter_path);
    if(a->composer_send&&op->preview)yyjson_mut_obj_add_bool(d,o,"visual_preview",true);
    if(op->selected_text)yyjson_mut_obj_add_bool(d,o,"selected_text",true);
    if(op->adopted_source[0])yyjson_mut_obj_add_strcpy(d,o,"adopted_source_run",op->adopted_source);
    if(op->format_error_byte)yyjson_mut_obj_add_uint(d,o,"format_error_byte",op->format_error_byte);
    if(op->png){
        yyjson_mut_obj_add_uint(d,o,"draft_generation",op->draft_generation);
        yyjson_mut_obj_add_strcpy(d,o,"draft_hash",op->draft_hash);
        yyjson_mut_obj_add_strcpy(d,o,"visual_note",op->visual_note);
        if(op->visual_instruction[0])yyjson_mut_obj_add_strcpy(d,o,"latest_adjustment",op->visual_instruction);
        yyjson_mut_obj_add_int(d,o,"visual_check",r->terminal&&op->visual_check==UI_AI_DRAFT_CHECKING?
            UI_AI_DRAFT_UNCHECKED:op->visual_check);
    }
    yyjson_mut_obj_add_uint(d,o,"attempted",op->attempted);yyjson_mut_obj_add_uint(d,o,"committed",committed);
    yyjson_mut_obj_add_uint(d,o,"verified",op->verified);yyjson_mut_obj_add_uint(d,o,"limit",op->limit);
    yyjson_mut_obj_add_uint(d,o,"request_limit",a->policy.requests);yyjson_mut_obj_add_uint(d,o,"budget_nano_usd",a->policy.budget);
    yyjson_mut_obj_add_uint(d,o,"deadline_ms",a->policy.deadline_ms);
    if(op->repair_source[0])yyjson_mut_obj_add_strcpy(d,o,"repair_source",op->repair_source);
    if(op->visual_error[0])yyjson_mut_obj_add_strcpy(d,o,"visual_error",op->visual_error);
    (void)s;
    yyjson_mut_obj_add_val(d,root,"operation_task",o);
}

static int ao_collect(ui_ai_service_t *s,ai_run_t *r)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;ai_graph_t *g=r->graph;
    if(!r->cancel&&!a->stopped&&!g->unknown&&op->phase!=AO_DONE)return 0;
    EnterCriticalSection(&s->lock);
    int inflight=r->model->net.started&&!r->model->net.finished;
    LeaveCriticalSection(&s->lock);
    if(inflight)return 0;
    int takeover=r->cancel&&(a->control==AS_CONTROL_DRAIN||a->control==AS_CONTROL_MANUAL);
    if(r->cancel||a->stopped||g->unknown){
        unsigned committed=op->committed;
        if(op->phase==AO_APPLY&&g->nodes[0].edit&&g->nodes[0].edit->committed&&g->nodes[0].edit->phase==AE_DONE)committed=op->attempted;
        const char *reason=g->unknown?"业务回执尚未确定。保留当前状态供核对。":
            takeover&&a->fee_unknown?"已停止后续操作。已发请求的远端结果和费用尚不确定。":
            takeover?"已停止后续操作。":
            op->readiness_hint[0]?op->readiness_hint:
            ao_unapplied_step(op,g)?"应用的执行校验未通过，这一步未提交。请检查对象状态后发起任务。":
            op->question[0]?op->question:!strcmp(a->error,"operation_limit")?"已达到本次执行限额。":
            r->cancel&&!a->stopped?"已停止后续动作。":"当前范围、版本或执行结果需要重新核对。";
        if(!op->parameter_path[0]||g->unknown||takeover)
            snprintf(a->final_result,sizeof(a->final_result),"%s\n已确认提交 %u 项，独立读回核实 %u 项。",reason,committed,op->verified);
    }
    strcpy_s(r->reply,UI_AI_MAX_REPLY+1,a->final_result);r->reply_length=strlen(r->reply);
    strcpy_s(r->outcome,32,g->unknown?"unknown":takeover?"cancelled":a->stopped?"failed":r->cancel?"cancelled":"completed");
    a->stage=AS_DONE;return 1;
}

static ui_status_t ao_disclosure(ui_ai_service_t *s,ai_run_t *r,char **out)
{
    as_run_t *a=r->model->assistant;as_operation_t *op=a->operation;
    yyjson_doc *plan=yyjson_read(op->plan,strlen(op->plan),0),*facts=yyjson_read(op->facts,strlen(op->facts),0);
    int goal=ao_goal(yyjson_doc_get_root(plan),yyjson_doc_get_root(facts));
    int local=op->repair_source[0]!=0||op->png;
    char *items=!local&&goal==0?ao_items(r,yyjson_doc_get_root(plan),yyjson_doc_get_root(facts)):NULL;
    am_run_t projection={0};projection.assistant=a;projection.items=items;strcpy_s(projection.model,128,r->model->model);
    char *wire=items?am_body_for(&projection,AO_FRAME):NULL;
    yyjson_doc *request=wire?yyjson_read(wire,strlen(wire),0):NULL;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *o=d?yyjson_mut_obj(d):NULL;
    int ok=o&&plan&&facts&&(local?goal>=0:(goal>0||request));
    if(ok){
        yyjson_mut_doc_set_root(d,o);
        ok=yyjson_mut_obj_add_uint(d,o,"version",1)&&yyjson_mut_obj_add_strcpy(d,o,"run_id",r->id)&&
            yyjson_mut_obj_add_strcpy(d,o,"binding_hash",r->graph->binding)&&yyjson_mut_obj_add_strcpy(d,o,"fixed_targets",r->targets_json)&&
            yyjson_mut_obj_add_strcpy(d,o,"scope",r->plan)&&yyjson_mut_obj_add_bool(d,o,"operation_review",true)&&
            yyjson_mut_obj_add_strcpy(d,o,"user_goal",r->input)&&
            yyjson_mut_obj_add_val(d,o,"approved_plan",yyjson_val_mut_copy(d,yyjson_doc_get_root(plan)))&&
            yyjson_mut_obj_add_val(d,o,"observed",yyjson_val_mut_copy(d,yyjson_doc_get_root(facts)))&&
            yyjson_mut_obj_add_str(d,o,"stop","同一目标内按核实版本顺序操作。遇到范围变化、结果不明或限额即停。可随时接管。");
        if(ok&&request)ok=yyjson_mut_obj_add_val(d,o,"request",yyjson_val_mut_copy(d,yyjson_doc_get_root(request)));
        if(ok&&op->repair_source[0])ok=yyjson_mut_obj_add_strcpy(d,o,"repair_source",op->repair_source);
        if(ok&&op->png)ok=yyjson_mut_obj_add_strcpy(d,o,"draft_hash",op->draft_hash)&&
            yyjson_mut_obj_add_uint(d,o,"draft_generation",op->draft_generation);
        if(ok&&!request)ok=yyjson_mut_obj_add_str(d,o,"next_request",op->png?
            "采用屏幕上当前草图，执行一笔可撤销的本地操作。":local?
            "仅本地执行所示固定动作。目标已满足时不执行动作。":
            "目标已达到或不符合继续条件，当前没有后续发送。");
        if(ok){
            EnterCriticalSection(&s->lock);
            unsigned requests_left=a->used<a->policy.requests?a->policy.requests-a->used:0;
            uint64_t fees_left=a->known<a->policy.budget?a->policy.budget-a->known:0;
            fees_left=a->estimated<fees_left?fees_left-a->estimated:0;
            int fee_unknown=a->fee_unknown;
            LeaveCriticalSection(&s->lock);
            ok=yyjson_mut_obj_add_uint(d,o,"actions_limit",op->limit)&&
                yyjson_mut_obj_add_uint(d,o,"requests_limit",a->policy.requests)&&
                yyjson_mut_obj_add_uint(d,o,"requests_remaining",requests_left)&&
                yyjson_mut_obj_add_uint(d,o,"budget_nano_usd",a->policy.budget)&&
                (fee_unknown?yyjson_mut_obj_add_null(d,o,"budget_remaining_nano_usd"):
                    yyjson_mut_obj_add_uint(d,o,"budget_remaining_nano_usd",fees_left))&&
                yyjson_mut_obj_add_uint(d,o,"deadline_ms",a->policy.deadline_ms);
            if(ok)*out=yyjson_mut_write(d,YYJSON_WRITE_PRETTY,NULL);
        }
    }
    (void)s;yyjson_mut_doc_free(d);yyjson_doc_free(request);yyjson_doc_free(plan);yyjson_doc_free(facts);am_delete(wire);free(items);
    return *out?UI_STATUS_OK:UI_STATUS_VALIDATION_FAILED;
}
