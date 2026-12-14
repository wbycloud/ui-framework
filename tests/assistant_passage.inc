/* A real DLL loaded from a .uapp. Only the transport and the qualified clicks
 * are isolated fixtures. The adjacent paragraph is an exclusion sentinel. */
#define PASSAGE_ORIGINAL "早上我沿着海边走，潮水刚退下去，沙滩上留下了很多很小的水洼，里面映着天。"
#define PASSAGE_NEW "清晨潮退，沙滩上细小的水洼映着天空。"
#define PASSAGE_OTHER "走到旧灯塔下面时，第一班渡船正驶出防波堤。岸上的人把围巾又绕紧了一圈。"
static int selection_value(ui_host_t *host,const char *resource,const char *read,const char *field,
                           const char *expected,const char *version)
{
    ui_cap_target_t target={0};target.size=sizeof(target);target.version=1;
    uint64_t call=0;
    if(ui_capability_bind(host,resource,&target)||
       ui_capability_prepare(host,read,&target,"{}",&call))return 0;
    ui_cap_result_t result={0};result.size=sizeof(result);result.version=1;
    int ok=!ui_capability_dispatch(host,call)&&!ui_capability_get_result(host,call,&result)&&
        result.outcome==UI_CAP_OK&&result.output_json;
    yyjson_doc *d=ok?host_daily_json(result.output_json):NULL;
    yyjson_val *o=yyjson_doc_get_root(d);
    fprintf(stderr,"Selection revision=%s document=%s\n",target.expected_revision,ok?result.output_json:"unavailable");
    ok=ok&&!strcmp(target.expected_revision,version)&&yyjson_obj_size(o)==2&&
       yyjson_equals_str(yyjson_obj_get(o,"revision"),version)&&yyjson_equals_str(yyjson_obj_get(o,field),expected);
    yyjson_doc_free(d);
    return !ui_capability_forget(host,call)&&ok;
}

static int passage_value(ui_host_t *host,const char *expected,const char *version)
{
    return selection_value(host,"passage.selection","passage.read","text",expected,version);
}

static ui_web_view_t *passage_view(ui_host_t *host,const char *expected)
{
    ui_element_presentation_t p={0};p.size=sizeof(p);
    for(ui_web_view_t *v=host->web_views;v;v=v->host_next){
        if(!ui_web_view_get_presentation(v,"p0",&p)&&p.text_utf8&&!strcmp(p.text_utf8,expected)&&
           !ui_web_view_get_presentation(v,"p1",&p)&&p.text_utf8&&!strcmp(p.text_utf8,PASSAGE_OTHER))return v;
    }
    return NULL;
}

static int passage_change_selection(ui_web_view_t *view)
{
    ui_element_presentation_t p={0};p.size=sizeof(p);
    if(!view||ui_web_view_get_presentation(view,"second",&p)||!p.visible||!p.enabled||p.clip.height!=p.rect.height)return 0;
    ui_input_event_t event={0};event.size=sizeof(event);
    event.x=p.rect.x+p.rect.width/2;event.y=p.rect.y+p.rect.height/2;
    event.pointer_button=1;event.kind=UI_INPUT_POINTER_DOWN;
    if(ui_web_view_dispatch_input(view,&event))return 0;
    event.kind=UI_INPUT_POINTER_UP;return !ui_web_view_dispatch_input(view,&event);
}

static int host_passage(host_window_t *s,const wchar_t *package,const wchar_t *folder,const wchar_t *mode)
{
    int exclude=!wcscmp(mode,L"-exclude"),question=!wcscmp(mode,L"-question"),stale=!wcscmp(mode,L"-stale");
    int mismatch=!wcscmp(mode,L"-mismatch"),repeat=!wcscmp(mode,L"-repeat");
    CHECK(!*mode||exclude||question||stale||mismatch||repeat);
    const char *replies[]={"{\"inspect\":{}}",
        "{\"action\":\"passage.replace\",\"args\":{\"text\":\"" PASSAGE_NEW "\"},\"expect\":{\"text\":\"" PASSAGE_NEW "\"}}",
        "{\"action\":\"edit\"}"};
    s->ai_unified=1;
    open_path(s,package);pump(s);
    ui_app_instance_info_t app={0};app.size=sizeof(app);
    CHECK(get_instance(s,ui_workspace_active(s->workspace),&app)&&app.host);
    if(failures)goto done;
    CHECK(passage_value(app.host,PASSAGE_ORIGINAL,"selection-1"));
    CHECK(passage_view(app.host,PASSAGE_ORIGINAL)!=NULL);
    CHECK(host_daily_visible(s,"ai-native-scope","当前选段"));
    ui_element_presentation_t caption={0};caption.size=sizeof(caption);
    CHECK(!ui_web_view_get_presentation(s->view,"ai-native-scope",&caption)&&caption.visible&&
          strstr(caption.text_utf8,"可发送选中文字")&&strstr(caption.text_utf8,"第一段")&&
          caption.rect.height==caption.clip.height&&!caption.text_overflow);
    ui_element_presentation_t remove={0};remove.size=sizeof(remove);
    CHECK(!ui_web_view_get_presentation(s->view,"ai-unlink-object",&remove)&&remove.visible&&
          caption.rect.x+caption.rect.width<=remove.rect.x&&caption.rect.height>=38);
    fprintf(stderr,"Selection scope height=%d width=%d overflow=%d clip=%dx%d\n",caption.rect.height,
        caption.rect.width,caption.text_overflow,caption.clip.width,caption.clip.height);
    if(failures)goto done;
    if(exclude||question){
        if(exclude){click(s,"ai-unlink-object");pump(s);CHECK(host_daily_hidden(s,"ai-native-scope"));}
        const char *simple[]={exclude?"先去掉多余的修饰。":"{\"reply\":\"先去掉多余的修饰。\"}"};
        CHECK(visual_fixture_responses(s,simple,1,0)&&visual_fixture_send(s,"怎么把句子写得简洁一些？"));
        CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s)&&model_wait(s,"\"tool_calls\":0"));
        const char *request=s->ai->model_config->fixture_body;
        CHECK(s->ai->model_config->requests==1&&request&&!strstr(request,PASSAGE_ORIGINAL)&&!strstr(request,"旧灯塔")&&
              (!exclude||(!strstr(request,"passage.")&&strstr(request,"\"tools\":[]"))));
        CHECK(passage_value(app.host,PASSAGE_ORIGINAL,"selection-1"));
        goto done;
    }
    if(repeat)replies[1]=replies[0];
    if(mismatch)replies[1]="{\"action\":\"passage.replace\",\"args\":{\"text\":\"真实写入\"},\"expect\":{\"text\":\"另一份稿子\"}}";
    CHECK(visual_fixture_responses(s,replies,_countof(replies),0));
    CHECK(visual_fixture_send(s,"请把当前选段润色得简洁一些。"));
    if(mismatch||repeat){
        CHECK(model_wait(s,"\"outcome\":\"failed\"")&&host_daily_idle(s)&&host_general_wait(s,"operation_proposal_rejected"));
        CHECK(!s->ai_assistant_binding&&ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        CHECK(s->ai->model_config->requests==2&&passage_value(app.host,PASSAGE_ORIGINAL,"selection-1"));
        goto done;
    }
    CHECK(host_general_wait(s,"\"plan_waiting\":true"));
    CHECK(passage_value(app.host,PASSAGE_ORIGINAL,"selection-1"));
    if(failures)goto done;
    const char *body=s->ai->model_config->fixture_body;
    CHECK(s->ai->model_config->requests==2&&body&&strstr(body,PASSAGE_ORIGINAL)&&!strstr(body,"旧灯塔"));
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    DWORD review=GetTickCount();
    while(!host_daily_visible(s,"ai-value-after",PASSAGE_NEW)&&GetTickCount()-review<5000)pump(s);
    CHECK(host_daily_visible(s,"ai-value-before",PASSAGE_ORIGINAL)&&host_daily_visible(s,"ai-value-after",PASSAGE_NEW));
    ui_element_presentation_t before={0},after={0};before.size=after.size=sizeof(before);
    CHECK(!ui_web_view_get_presentation(s->view,"ai-value-before",&before)&&before.rect.height>=55);
    CHECK(!ui_web_view_get_presentation(s->view,"ai-value-after",&after)&&after.rect.height>=38&&
          after.rect.y>=before.rect.y+before.rect.height);
    if(!stale){
        capture_surface(passage_view(app.host,PASSAGE_ORIGINAL),folder,L"paper-light");
        capture_page(s,folder,L"passage-proposed");
    }
    click(s,"ai-view-scope");CHECK(host_general_binding(s,1));
    if(failures)goto done;
    if(stale){
        CHECK(passage_change_selection(passage_view(app.host,PASSAGE_ORIGINAL)));pump(s);
        CHECK(passage_value(app.host,PASSAGE_OTHER,"selection-2"));
        CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
        CHECK(model_wait(s,"\"outcome\":\"failed\"")&&host_general_wait(s,"operation_target_changed"));
        CHECK(host_daily_idle(s)&&s->ai->model_config->requests==2&&passage_view(app.host,PASSAGE_ORIGINAL));
        goto done;
    }
    CHECK(!ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm"));
    CHECK(model_wait(s,"\"outcome\":\"completed\"")&&host_daily_idle(s));
    CHECK(host_general_wait(s,"\"verified\":1")&&s->ai->model_config->requests==3);
    CHECK(passage_value(app.host,PASSAGE_NEW,"selection-2"));
    CHECK(passage_view(app.host,PASSAGE_NEW)!=NULL);
    CHECK(!ui_host_set_theme(app.host,UI_THEME_DARK));pump(s);
    if(!failures)capture_surface(passage_view(app.host,PASSAGE_NEW),folder,L"paper-dark");
    CHECK(ui_ai_graph_fixture_light(s->ai,s->view,"ai-model-confirm")!=UI_STATUS_OK);
    if(failures)goto done;
    DWORD start=GetTickCount();
    while(!host_daily_visible(s,"ai-undo-view-edit-1","撤销")&&GetTickCount()-start<5000)pump(s);
    capture_page(s,folder,L"passage-verified");
    click(s,"ai-undo-view-edit-1");start=GetTickCount();
    while(!s->ai_undo_binding&&GetTickCount()-start<5000)pump(s);
    CHECK(s->ai_undo_binding&&!ui_ai_graph_fixture_light(s->ai,s->view,"ai-node-undo"));
    CHECK(host_general_wait(s,"\"undo_finished\":true"));
    CHECK(passage_value(app.host,PASSAGE_ORIGINAL,"selection-3"));
    CHECK(passage_view(app.host,PASSAGE_ORIGINAL)&&s->ai->model_config->requests==3);
done:
    CHECK(close_host(s));printf("Selected passage checks=%u failures=%u\n",checks,failures);
    return failures?1:0;
}
