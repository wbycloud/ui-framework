/* Both views belong to the same public example. Only the model and qualified
 * input are fixtures. Inspect the app's own state and all five on-screen codes. */
static int palette_value(ui_host_t *host,const char *scheme,const char *version)
{
    static const char *const tide[]={"#173F52","#326978","#68A49E","#ADD2C6","#F0E7D3"};
    static const char *const dawn[]={"#56364F","#B45766","#E78A6C","#F6BB8A","#FDE9CD"};
    static const char *const dusk[]={"#2F3157","#555D91","#8C89BC","#CBB5D8","#F6E0DD"};
    const char *const *codes=!strcmp(scheme,"tide")?tide:!strcmp(scheme,"dawn")?dawn:dusk;
    if(!selection_value(host,"colors.sheet","colors.read","scheme",scheme,version))return 0;
    for(int i=0;i<5;i++){
        char id[12];snprintf(id,sizeof(id),"hex%d",i);
        ui_element_presentation_t p={0};p.size=sizeof(p);
        if(ui_web_view_get_presentation(host->web_views,id,&p)||!p.visible||!p.text_utf8||strcmp(p.text_utf8,codes[i]))return 0;
    }
    return 1;
}

static int host_palette(host_window_t *s,const wchar_t *package,const wchar_t *folder,int reader,int revise)
{
    ui_app_instance_info_t app={0};app.size=sizeof(app);s->ai_unified=1;
    open_path_view(s,package,reader?"reader":NULL);pump(s);
    CHECK(get_instance(s,ui_workspace_active(s->workspace),&app)&&app.host&&app.host->web_views);
    if(failures)goto done;
    CHECK(palette_value(app.host,"tide","card-1"));
    assistant_context_choice_t choice={0};char caption[640];
    CHECK(ai_composer_scope(s,&choice,caption)&&!!choice.registered_read==reader&&strstr(caption,"当前色卡"));
    if(failures)goto done;
    if(reader){
        char *list=NULL;int supports=-1;
        CHECK(!ui_ai_operation_list(app.host,&list)&&list&&!strstr(list,"colors.apply")&&!strstr(list,"colors.replace"));
        ui_capability_release(list);
        CHECK(!ui_ai_operation_preview_supported(app.host,"colors.card",&supports)&&!supports);
        CHECK(registered_read_fixture(s,"colors.read","当前是海潮色系。"));
        CHECK(visual_fixture_send(s,"当前是哪种色系？")&&model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s));
        CHECK(model_wait(s,"\"tool_calls\":1")&&s->ai->model_config->requests==2);
        const char *body=s->ai->model_config->fixture_body;
        CHECK(body&&strstr(body,"tide")&&strstr(body,"card-1")&&!strstr(body,"colors.apply"));
        CHECK(palette_value(app.host,"tide","card-1"));
        capture_page(s,folder,L"palette-reader");
        goto done;
    }
    const char *update="再换成更凉一点的暮色。";
    const char *keep="{\"visual\":\"已看到完整的五列颜色。\",\"keep\":true}";
    const char *frames[]={
        "{\"action\":\"colors.apply\",\"args\":{\"scheme\":\"dawn\"},\"expect\":{\"scheme\":\"dawn\"}}",keep,
        "{\"visual\":\"改用暮色\",\"plan\":{\"action\":\"colors.apply\",\"args\":{\"scheme\":\"dusk\"},\"expect\":{\"scheme\":\"dusk\"}}}",keep,
        "{\"action\":\"colors.replace\",\"args\":{\"scheme\":\"dawn\"},\"expect\":{\"scheme\":\"dawn\"}}",keep
    };
    CHECK(visual_fixture_responses(s,frames,4,0)&&visual_fixture_send(s,"把色卡换成朝霞，先看预览。"));
    ui_ai_assistant_draft_t draft={0};draft.size=sizeof(draft);draft.version=1;
    CHECK(visual_fixture_draft(s,1,UI_AI_DRAFT_CHECKED,&draft));
    if(failures)goto done;
    char root[65],hash[65];strcpy_s(root,sizeof(root),s->ai_run);strcpy_s(hash,sizeof(hash),draft.sha256);
    CHECK(visual_fixture_image(s,&draft,"")&&palette_value(app.host,"tide","card-1"));
    capture_page(s,folder,L"palette-dawn");
    CHECK(visual_fixture_send(s,update)&&visual_fixture_draft(s,2,UI_AI_DRAFT_CHECKED,&draft));
    if(failures)goto done;
    CHECK(!strcmp(s->ai_run,root)&&strcmp(hash,draft.sha256)&&visual_fixture_image(s,&draft,update));
    CHECK(s->ai->model_config->requests==4&&palette_value(app.host,"tide","card-1"));
    CHECK(ui_ai_assistant_discard_draft(s->ai,root,1)==UI_STATUS_NOT_FOUND);
    capture_page(s,folder,L"palette-dusk");
    if(failures)goto done;
    CHECK(!ui_ai_graph_fixture_light(s->ai,s->view,"ai-draft-adopt"));
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s)&&host_general_wait(s,"\"verified\":1"));
    CHECK(s->ai->model_config->requests==4&&palette_value(app.host,"dusk","card-2"));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-draft-adopt")!=UI_STATUS_OK);
    if(failures)goto done;
    capture_surface(app.host->web_views,folder,L"palette-applied");
    if(revise){
        /* Model fixtures use an ordinal local to the root. This request must
         * use the replacement action and a new approval. */
        CHECK(visual_fixture_responses(s,frames+4,2,0));
        schedule_refresh(s);pump(s);
        memset(&choice,0,sizeof(choice));
        CHECK(ai_composer_scope(s,&choice,caption)&&choice.include_adopted&&!strcmp(choice.adopted_source,root)&&
              strstr(caption,"上次采用"));
        CHECK(host_daily_visible(s,"ai-native-scope","上次采用"));
        CHECK(visual_fixture_send(s,"改回更暖的朝霞。")&&visual_fixture_draft(s,1,UI_AI_DRAFT_CHECKED,&draft));
        if(failures)goto done;
        CHECK(strcmp(root,s->ai_run)&&!strcmp(hash,draft.sha256)&&visual_fixture_image(s,&draft,"")&&
              s->ai->model_config->requests==6&&palette_value(app.host,"dusk","card-2"));
        CHECK(!ui_ai_graph_fixture_light(s->ai,s->view,"ai-draft-adopt"));
        CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s)&&host_general_wait(s,"\"verified\":1"));
        CHECK(palette_value(app.host,"dawn","card-3")&&s->ai->model_config->requests==6);
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-draft-adopt")!=UI_STATUS_OK);
        if(failures)goto done;
    }
    DWORD start=GetTickCount();
    while(!host_daily_visible(s,"ai-undo-view-edit-1","撤销")&&GetTickCount()-start<5000)pump(s);
    click(s,"ai-undo-view-edit-1");start=GetTickCount();
    while(!s->ai_undo_binding&&GetTickCount()-start<5000)pump(s);
    CHECK(s->ai_undo_binding&&!ui_ai_graph_fixture_light(s->ai,s->view,"ai-node-undo"));
    CHECK(host_general_wait(s,"\"undo_finished\":true")&&palette_value(app.host,revise?"dusk":"tide",revise?"card-4":"card-3"));
done:
    CHECK(close_host(s));printf("Palette reader=%d revise=%d checks=%u failures=%u\n",reader,revise,checks,failures);
    return failures?1:0;
}
