#include "../examples/general_assistant/native_panel.h"

static int panel_input(ui_web_view_t *v,const char *id,const char *value)
{
    ui_element_presentation_t item={0};item.size=sizeof(item);
    if(ui_web_view_get_presentation(v,id,&item)||!item.enabled||!item.visible)return 0;
    ui_input_event_t e={0};e.size=sizeof(e);e.pointer_button=1;
    e.x=item.rect.x+item.rect.width/2;e.y=item.rect.y+item.rect.height/2;e.kind=UI_INPUT_POINTER_DOWN;
    if(ui_web_view_dispatch_input(v,&e))return 0;
    e.kind=UI_INPUT_POINTER_UP;ui_status_t status=ui_web_view_dispatch_input(v,&e);
    if(!value){
        fprintf(stderr,"Embedded unqualified input status=%d\n",status);
        return status==UI_STATUS_PERMISSION_DENIED;
    }
    if(status)return 0;
    e.kind=UI_INPUT_TEXT;e.text_utf8=value;
    return !ui_web_view_dispatch_input(v,&e);
}

static int host_embedded(host_window_t *s,const wchar_t *folder)
{
    const char *reply[]={"初冬的海岸很安静。"};
    example_chat_panel_t panel={0};
    ui_light_web_config_t config={0};config.size=sizeof(config);config.parent_hwnd=s->hwnd;config.enable_native_input=1;
    ui_web_backend_t *backend=ui_light_web_backend_create(&config);
    ui_web_view_t *v=backend?ui_web_view_create(s->chrome_host,backend):NULL;
    CHECK(v&&visual_fixture_responses(s,reply,1,0));
    if(!v)goto done;
    ui_status_t status=example_chat_attach(&panel,s->workspace,s->ai,v);
    if(status)fprintf(stderr,"Panel attach %d\n",status);
    CHECK(!status&&!ui_web_view_resize(v,360,540,144));
    if(failures)goto done;
    CHECK(panel_input(v,"message","用一句话写海岸。"));
    CHECK(panel_input(v,"submit",NULL));pump(s);
    CHECK(!panel.busy&&!panel.run[0]&&!s->ai->model_config->requests);
    status=ui_ai_model_fixture_light(s->ai,v,"submit");
    if(status)fprintf(stderr,"Panel isolated qualified gesture %d hint=%s\n",status,panel.notice?panel.notice:"");
    CHECK(!status&&panel.busy&&panel.run[0]);
    CHECK(ui_ai_model_fixture_light(s->ai,v,"submit")!=UI_STATUS_OK);
    DWORD start=GetTickCount();
    do{pump(s);status=example_chat_tick(&panel);}while(!status&&panel.busy&&GetTickCount()-start<5000);
    CHECK(!status&&!panel.busy&&s->ai->model_config->requests==1);
    ui_element_presentation_t value={0};value.size=sizeof(value);
    CHECK(!ui_web_view_get_presentation(v,"reply",&value)&&value.visible&&!strcmp(value.text_utf8,reply[0]));
    CHECK(!ui_web_view_get_presentation(v,"message",&value)&&!*value.text_utf8);
    const char *request=s->ai->model_config->fixture_body;
    CHECK(request&&strstr(request,"用一句话写海岸。")&&strstr(request,"\"tools\":[]"));
    if(!failures)capture_surface(v,folder,L"embedded");
    CHECK(!example_chat_theme(&panel,1));
    ui_element_presentation_t kept={0};kept.size=sizeof(kept);
    CHECK(!ui_web_view_get_presentation(v,"reply",&kept)&&kept.visible&&!strcmp(kept.text_utf8,reply[0]));
    if(!failures)capture_surface(v,folder,L"embedded-dark");
    CHECK(!example_chat_theme(&panel,0)&&s->ai->model_config->requests==1);
    CHECK(!example_chat_detach(&panel)&&!panel.view&&!panel.send);
    CHECK(ui_ai_model_fixture_light(s->ai,v,"submit")!=UI_STATUS_OK&&s->ai->model_config->requests==1);
done:
    if(panel.view)CHECK(!example_chat_detach(&panel));
    if(v)ui_web_view_destroy(v);
    if(backend)ui_light_web_backend_destroy(backend);
    CHECK(close_host(s));printf("Embedded checks=%u failures=%u\n",checks,failures);
    return failures?1:0;
}
