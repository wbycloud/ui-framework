/* Isolated SDK acceptance driver. Business names, sample data and the proposed
 * edit come from the consumer. No model or click fixture ships in the SDK. */
static int external_selection(host_window_t *s,const wchar_t *package,const wchar_t *spec,const wchar_t *folder)
{
    const char *resource,*read_id,*field,*title,*goal,*before,*after,*excluded,*proposal;
    const char *original_revision,*edited_revision,*undo_revision,*element;
    const struct {const char *key;const char **out;} schema[]={
        {"resource",&resource},{"read",&read_id},{"field",&field},{"title",&title},
        {"goal",&goal},{"before",&before},{"after",&after},{"excluded",&excluded},
        {"proposal",&proposal},{"original_revision",&original_revision},{"edited_revision",&edited_revision},
        {"undo_revision",&undo_revision},{"element",&element}};
    char *raw=malloc(16384);FILE *f=NULL;
    size_t n=raw&&!_wfopen_s(&f,spec,L"rb")?fread(raw,1,16384,f):0;
    if(f)fclose(f);
    yyjson_doc *d=n&&n<16384?yyjson_read(raw,n,0):NULL;
    free(raw);
    for(size_t i=0;i<_countof(schema);++i){
        yyjson_val *item=yyjson_obj_get(yyjson_doc_get_root(d),schema[i].key);
        const char *text=yyjson_get_str(item);
        CHECK(text&&*text&&strlen(text)==yyjson_get_len(item));
        *schema[i].out=text;
    }
    if(failures)goto done;
    const char *replies[]={"{\"inspect\":{}}",proposal,"{\"action\":\"edit\"}"};
    s->ai_unified=1;open_path(s,package);pump(s);
    ui_app_instance_info_t app={0};app.size=sizeof(app);
    CHECK(get_instance(s,ui_workspace_active(s->workspace),&app)&&app.host);
    CHECK(s->ai_price_version[0]&&strcmp(s->ai_price_version,"isolated-host-v1"));
    CHECK(host_daily_visible(s,"ai-native-scope",title)&&strcmp(before,after));
    if(failures)goto done;
    CHECK(selection_value(app.host,resource,read_id,field,before,original_revision));
    CHECK(visual_fixture_responses(s,replies,_countof(replies),0)&&visual_fixture_send(s,goal));
    CHECK(host_general_wait(s,"\"plan_waiting\":true"));
    if(failures)goto done;
    const char *body=s->ai->model_config->fixture_body;
    CHECK(s->ai->model_config->requests==2&&body&&strstr(body,before)&&!strstr(body,excluded));
    CHECK(selection_value(app.host,resource,read_id,field,before,original_revision));
    /* The Service publishes plan_waiting before the next host-page projection. */
    DWORD review=GetTickCount();
    int first=host_daily_visible(s,"ai-value-before",before)&&host_daily_visible(s,"ai-value-after",after);
    while(!host_daily_visible(s,"ai-value-after",after)&&GetTickCount()-review<5000)pump(s);
    printf("External review initially_visible=%d elapsed_ms=%lu\n",first,GetTickCount()-review);
    CHECK(host_daily_visible(s,"ai-value-before",before)&&host_daily_visible(s,"ai-value-after",after));
    CHECK(s->ai->model_config->requests==2&&selection_value(app.host,resource,read_id,field,before,original_revision));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    if(failures)goto done;
    capture_page(s,folder,L"external-review");
    click(s,"ai-view-scope");CHECK(host_general_binding(s,1));
    if(failures)goto done;
    CHECK(!ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm"));
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s)&&host_general_wait(s,"\"verified\":1"));
    CHECK(selection_value(app.host,resource,read_id,field,after,edited_revision));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    if(failures)goto done;
    ui_web_view_t *view=app.host->web_views;
    ui_element_presentation_t p={0};p.size=sizeof(p);
    while(view&&ui_web_view_get_presentation(view,element,&p))view=view->host_next;
    CHECK(view&&p.visible&&p.text_utf8&&!strcmp(p.text_utf8,after));
    if(view)capture_surface(view,folder,L"external-applied");
    DWORD start=GetTickCount();
    while(!host_daily_visible(s,"ai-undo-view-edit-1","撤销")&&GetTickCount()-start<5000)pump(s);
    click(s,"ai-undo-view-edit-1");start=GetTickCount();
    while(!s->ai_undo_binding&&GetTickCount()-start<5000)pump(s);
    CHECK(s->ai_undo_binding&&!ui_ai_graph_fixture_light(s->ai,s->view,"ai-node-undo"));
    CHECK(host_general_wait(s,"\"undo_finished\":true"));
    CHECK(selection_value(app.host,resource,read_id,field,before,undo_revision));
    CHECK(view&&!ui_web_view_get_presentation(view,element,&p)&&p.visible&&p.text_utf8&&!strcmp(p.text_utf8,before));
    CHECK(s->ai->model_config->requests==3);
done:
    yyjson_doc_free(d);CHECK(close_host(s));
    printf("External selection checks=%u failures=%u\n",checks,failures);
    return failures?1:0;
}
