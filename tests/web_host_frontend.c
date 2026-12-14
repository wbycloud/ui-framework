/* Exercise the real host, resource page, JS bridge, window composition and
   application DLLs in one process. No test-only message transport is exposed. */
#define UI_HOST_TEST 1
#include "../examples/framework_host/main.c"

static int failures;
static host_window_t *confirm_host;
static uint64_t confirm_activate;
static int confirm_allow;

static void check(int condition,const char *text)
{if(!condition){fprintf(stderr,"Web host: %s (Windows error %lu)\n",text,(unsigned long)GetLastError());++failures;}}
static void pump(void)
{
    MSG message;unsigned dispatched=0;
    while(PeekMessageW(&message,NULL,0,0,PM_REMOVE)){
        if(message.message==WM_QUIT)continue;TranslateMessage(&message);DispatchMessageW(&message);
        if(++dispatched>2000){check(0,"message queue reaches idle");break;}
    }
}
static int click(ui_web_view_t *view,const char *id)
{
    ui_rect_t rect={0};ui_input_event_t event;int ok=ui_web_view_get_element_rect(view,id,&rect)==UI_STATUS_OK&&rect.width>0&&rect.height>0;
    check(ok,id);if(!ok)return 0;memset(&event,0,sizeof(event));event.size=sizeof(event);
    event.x=rect.x+rect.width/2;event.y=rect.y+rect.height/2;event.pointer_button=1;event.kind=UI_INPUT_POINTER_DOWN;
    check(ui_web_view_dispatch_input(view,&event)==UI_STATUS_OK,"dispatch real Web pointer down");event.kind=UI_INPUT_POINTER_UP;
    check(ui_web_view_dispatch_input(view,&event)==UI_STATUS_OK,"dispatch real Web pointer up");return 1;
}
static unsigned snapshot_value(host_window_t *s,uint64_t id,const char *key)
{
    ui_app_instance_info_t info;const char *snapshot=NULL,*position;char needle[80];unsigned value=(unsigned)-1;
    check(get_instance(s,id,&info),"snapshot instance exists");
    if(!info.assistant)return value;
    check(ui_assistant_get_state_snapshot(info.assistant,&snapshot)==UI_STATUS_OK,"get semantic snapshot");
    (void)snprintf(needle,sizeof(needle),"\"%s\":",key);position=snapshot?strstr(snapshot,needle):NULL;
    if(position)(void)sscanf(position+strlen(needle),"%u",&value);return value;
}
static BOOL CALLBACK reject_native_chrome(HWND window,LPARAM argument)
{
    wchar_t class_name[128];int *count=(int *)argument;GetClassNameW(window,class_name,128);
    if(!wcscmp(class_name,L"SysTabControl32")||!wcscmp(class_name,L"ToolbarWindow32")||!wcscmp(class_name,L"ComboBox"))++*count;
    return TRUE;
}
static void send_selection(host_window_t *s,const char *name,uint64_t id,const char *command)
{
    host_action_t action;char number[32];memset(&action,0,sizeof(action));
    (void)snprintf(number,sizeof(number),"%llu",(unsigned long long)id);
    action.action=(char *)name;action.id=number;action.command=(char *)command;process_action(s,&action);pump();
}

static unsigned param_calls;
static void param_command(ui_host_t *host,uint64_t request,const char *command,
    const char *params,const char *source,void *data)
{
    (void)command;(void)source;(void)data;++param_calls;
    check(ui_host_reply(host,request,1,params)==UI_STATUS_OK,"parameter command replies through original contract");
}
static void param_text(host_window_t *host,const char *id,const char *text)
{
    ui_input_event_t e={0};check(click(host->view,id),"parameter input focus");
    e.size=sizeof(e);e.kind=UI_INPUT_KEY_DOWN;e.key_code='A';e.modifiers=UI_INPUT_MODIFIER_CONTROL;
    check(ui_web_view_dispatch_input(host->view,&e)==UI_STATUS_OK,"select parameter text");
    e.kind=UI_INPUT_TEXT;e.modifiers=0;e.text_utf8=text;
    check(ui_web_view_dispatch_input(host->view,&e)==UI_STATUS_OK,"actual parameter text input");pump();
}
static void test_params(host_window_t *host,uint64_t instance,int registering)
{
    static const char schema[]="{\"type\":\"object\",\"properties\":{\"count\":{\"type\":\"integer\"},\"name\":{\"type\":\"string\"},\"enabled\":{\"type\":\"boolean\"}}}";
    ui_app_instance_info_t info={0};ui_command_desc_t cmd={0};ui_assistant_command_desc_t allowed={0};
    host_action_t action={0};ui_element_presentation_t p={0};char *saved;const char *raw;ui_language_info_t language={0};const char *yes,*hint;
    language.size=sizeof(language);check(ui_host_get_language(host->chrome_host,&language)==UI_STATUS_OK,"parameter frontend language query");check(!strcmp(language.language,"zh-CN")||!strcmp(language.language,"en-US"),"supported parameter frontend language");
    yes=!strcmp(language.language,"zh-CN")?"是":"Yes";hint=!strcmp(language.language,"zh-CN")?"此参数需要在高级区域配置，原有参数保持。":"Configure this parameter in Advanced; existing values are retained.";
    check(get_instance(host,instance,&info),"parameter fixture actual instance");
    cmd.size=sizeof(cmd);cmd.id="fixture.visual.params";cmd.title="参数测试";cmd.params_schema_json=schema;cmd.handler=param_command;
    if(registering)check(ui_host_register_command(info.host,&cmd)==UI_STATUS_OK,"parameter semantic command");
    allowed.size=sizeof(allowed);allowed.id=cmd.id;allowed.params_schema_json=schema;allowed.permission=UI_ASSISTANT_PERMISSION_READ;
    if(registering)check(ui_assistant_register_command(info.assistant,&allowed)==UI_STATUS_OK,"original assistant allowlist");
    param_calls=0;
    send_selection(host,"select-target",instance,NULL);send_selection(host,"select-command",instance,cmd.id);
    action.action="params";action.params="{\"count\":2,\"name\":\"old\",\"enabled\":false,\"extra\":\"keep\"}";process_action(host,&action);schedule_refresh(host);pump();
    param_text(host,"param-0","12");param_text(host,"param-1","Draft 中");check(click(host->view,"param-2"),"boolean parameter");pump();
    p.size=sizeof(p);check(ui_web_view_get_presentation(host->view,"param-2",&p)==UI_STATUS_OK&&p.visible&&!strcmp(p.text_utf8,yes),"boolean feedback updates immediately");
    raw=host->params;printf("Basic parameter JSON: %s\n",raw?raw:"<null>");check(raw&&strstr(raw,"\"count\":12")&&strstr(raw,"Draft 中")&&strstr(raw,"\"enabled\":true")&&strstr(raw,"\"extra\":\"keep\""),"basic edits preserve original JSON and unknown values");
    saved=copy_text(raw);param_text(host,"param-0","bad");raw=host->params;check(raw&&saved&&!strcmp(raw,saved),"invalid number does not mutate command JSON");free(saved);
    param_text(host,"param-1","Next");p.size=sizeof(p);check(ui_web_view_get_presentation(host->view,"param-0",&p)==UI_STATUS_OK&&!strcmp(p.text_utf8,"bad"),"invalid draft survives another field edit");
    check(ui_web_view_get_presentation(host->view,"invoke",&p)==UI_STATUS_OK&&!p.enabled,"invalid basic parameter blocks stale invocation");click(host->view,"invoke");pump();check(param_calls==0,"invalid draft cannot execute previous valid JSON");
    param_text(host,"param-0","13");check(click(host->view,"invoke"),"original invocation control");pump();check(param_calls==1,"parameter command executes once");
    {char extra[1101],large[3101],params[1280];memset(extra,'x',1100);extra[1100]=0;memset(large,'y',3100);large[3100]=0;snprintf(params,sizeof(params),"{\"count\":13,\"name\":\"Next\",\"enabled\":true,\"extra\":\"%s\"}",extra);action.params=params;process_action(host,&action);schedule_refresh(host);pump();param_text(host,"param-1",large);check(ui_web_view_get_presentation(host->view,"invoke",&p)==UI_STATUS_OK&&!p.enabled,"combined parameters retain original UTF8 budget");click(host->view,"invoke");pump();check(param_calls==1,"over-budget draft cannot execute old JSON");param_text(host,"param-1","Next");}
    action.params="{\"count\":13,\"name\":\"Next\",\"enabled\":true,\"extra\":9007199254741001}";process_action(host,&action);schedule_refresh(host);pump();check(ui_web_view_get_presentation(host->view,"param-hint",&p)==UI_STATUS_OK&&p.visible&&!strcmp(p.text_utf8,hint),"non-roundtrip number uses lossless advanced JSON");check(strstr(host->params,"9007199254741001")!=NULL,"large unknown integer bytes preserved");
    action.params="not-json";process_action(host,&action);schedule_refresh(host);pump();p.size=sizeof(p);
    {ui_status_t status=ui_web_view_get_presentation(host->view,"param-hint",&p);printf("Parameter recovery hint: status=%d visible=%d text=%s\n",status,p.visible,p.text_utf8);check(status==UI_STATUS_OK&&p.visible&&!strcmp(p.text_utf8,hint),"invalid raw JSON exposes advanced recovery");}
    action.params="{}";process_action(host,&action);send_selection(host,"select-command",instance,"fixture.add");pump();
}

static void CALLBACK confirm_timer(HWND hwnd,UINT message,UINT_PTR timer,DWORD time)
{
    (void)message;(void)time;
    if(!confirm_host||!confirm_host->confirm_waiting)return;KillTimer(hwnd,timer);
    if(confirm_activate)(void)ui_workspace_activate(confirm_host->workspace,confirm_activate);
    (void)click(confirm_host->popup_view,confirm_allow?"confirm-yes":"confirm-no");
}
static void test_bridge(void)
{
    host_action_t *action;json_buffer_t json={0};
    action=parse_action("{\"action\":\"params\",\"params\":\"a\\\"b\\\\c\\n\\u4e2d\\ud83d\\ude00\"}");
    check(action&&action->params&&!strcmp(action->params,"a\"b\\c\n中😀"),"bridge decodes JSON escapes and surrogate pairs");action_free(action);
    check(parse_action("{\"action\":\"close\",\"action\":\"exit\"}")==NULL,"duplicate message fields rejected");
    check(parse_action("{\"action\":\"close\",\"id\":2}")==NULL,"numeric IDs rejected");
    check(parse_action("{\"action\":\"invoke\",\"pointer\":\"1\"}")==NULL,"unknown message fields rejected");
    check(parse_action("{\"action\":\"params\",\"params\":\"\\u0000\"}")==NULL,"embedded NUL rejected");
    check(parse_action("{\"action\":\"params\",\"params\":\"\\ud800\"}")==NULL,"unpaired surrogate rejected");
    check(parse_action("{\"action\":\"close\",}")==NULL,"trailing comma rejected");
    check(read_id("18446744073709551615")==UINT64_MAX&&read_id("18446744073709551616")==0,"uint64 IDs parse without JavaScript precision loss");
    json_string(&json,"<script>\"\\\n中");check(json.text&&!strcmp(json.text,"\"<script>\\\"\\\\\\u000a中\""),"state JSON quotes strings as data");free(json.text);
}

int wmain(int argc,wchar_t **argv)
{
    host_window_t host;HWND root,panel_a,panel_b,surface_a,surface_b;ui_app_instance_info_t info;
    uint64_t first,second,legacy_first,legacy_second,cpp=0;ui_rect_t workspace,main,pixel,logical,control;char tab[80];int native_chrome=0;
    HRGN mask;int i,j;const int sizes[][2]={{1920,1080},{1280,720},{800,600},{640,480}};const uint32_t dpis[]={96,144,192};
    {host_window_t incomplete={0};pointer_menu=&incomplete;close_popup(&incomplete);
        check(pointer_menu==NULL,"failed framework menu hook creation clears borrowed host");}
    test_bridge();if(argc<3){fprintf(stderr,"Usage: web_host_frontend minimal_eda.uapp frontend_fixture.uapp [cpp_fixture.uapp]\n");return 2;}
    check(ui_framework_initialize()==UI_STATUS_OK,"initialize per-monitor DPI");memset(&host,0,sizeof(host));
    root=create_host(&host,GetModuleHandleW(NULL));check(root!=NULL,"create standalone Web host");if(!root)return 1;
    ShowWindow(root,SW_HIDE);pump();check(ui_workspace_count(host.workspace)==0,"empty start");
    check(!assistant_visible(&host),"assistant starts collapsed");
    check(GetMenu(root)==NULL,"Web host never installs a Win32 menu");
    check(host.web_hwnd&&IsWindow(host.web_hwnd),"real lightweight Web rendering window");
    check(ui_web_view_get_element_rect(host.view,"workspace",&workspace)==UI_STATUS_OK&&workspace.width>400&&workspace.height>300,"HTML computes initial viewport");
    check(click(host.view,"menu"),"host options exists");pump();check(click(host.popup_view,"popup-item-5"),"Web secondary theme entry exists");pump();check(host.dark,"theme action crosses JS/C bridge");
    open_path(&host,argv[1]);pump();first=ui_workspace_active(host.workspace);
    open_path(&host,argv[1]);pump();second=ui_workspace_active(host.workspace);
    check(first&&second&&first!=second&&ui_workspace_count(host.workspace)==2,"two independent EDA instances");
    EnumChildWindows(root,reject_native_chrome,(LPARAM)&native_chrome);check(!native_chrome,"no native tabs, toolbars or assistant combos");
    check(get_instance(&host,first,&info),"first instance info");panel_a=(HWND)ui_native_shell_panel_handle(info.shell,"eda.properties");
    surface_a=info.host->surfaces?(HWND)ui_surface_native_handle(info.host->surfaces):NULL;
    check(get_instance(&host,second,&info),"second instance info");panel_b=(HWND)ui_native_shell_panel_handle(info.shell,"eda.properties");
    surface_b=info.host->surfaces?(HWND)ui_surface_native_handle(info.host->surfaces):NULL;
    check(panel_a&&panel_b&&panel_a!=panel_b&&surface_a&&surface_b&&surface_a!=surface_b,"independent native panels and OpenGL surfaces");
    (void)snprintf(tab,sizeof(tab),"tab-%llu",(unsigned long long)first);click(host.view,tab);pump();
    check(ui_workspace_active(host.workspace)==first,"actual Web tab click switches instance");
    check(get_instance(&host,first,&info)&&ui_native_shell_panel_handle(info.shell,"eda.properties")==panel_a&&
        (HWND)ui_surface_native_handle(info.host->surfaces)==surface_a,"switch preserves HWND and GL surface");
    (void)snprintf(tab,sizeof(tab),"tab-%llu",(unsigned long long)second);click(host.view,tab);pump();
    check(click(host.view,"assistant-toggle"),"explicitly expand assistant");pump();check(assistant_visible(&host),"assistant expanded by user");
    send_selection(&host,"select-target",first,NULL);send_selection(&host,"select-command",first,"eda.add_block");
    click(host.view,"invoke");pump();
    check(snapshot_value(&host,first,"blocks")==0&&snapshot_value(&host,second,"blocks")==0,
        "legacy diagnostic cannot mutate either C2 EDA instance");
     {ui_cap_target_t target={0};ui_cap_result_t result={0};uint64_t call=0,request=0;
      target.size=sizeof(target);target.version=1;result.size=sizeof(result);result.version=1;
      check(ui_workspace_invoke(host.workspace,first,"eda.add_block","{}",&request)==UI_STATUS_PERMISSION_DENIED&&!request,
          "legacy entry rejects a C2 write before issuing a request");
      int found=get_instance(&host,first,&info);check(found,"fixed background EDA host");
      if(found){ui_status_t status=ui_capability_bind(info.host,"eda.document",&target);
          if(status==UI_STATUS_OK)status=ui_capability_prepare(info.host,"eda.document.read",&target,"{}",&call);
          if(status==UI_STATUS_OK)status=ui_capability_dispatch(info.host,call);
          DWORD start=GetTickCount();
          while(status==UI_STATUS_OK){pump();status=ui_capability_get_result(info.host,call,&result);
              if(status!=UI_STATUS_OK||result.state==UI_CAP_FINISHED||GetTickCount()-start>=5000)break;
              (void)MsgWaitForMultipleObjects(0,NULL,FALSE,1,QS_ALLINPUT);}
          check(status==UI_STATUS_OK&&target.instance_id==first&&ui_workspace_active(host.workspace)==second&&
              result.state==UI_CAP_FINISHED&&result.outcome==UI_CAP_OK&&result.output_json&&
              strstr(result.output_json,"\"objects\":[]")&&!strcmp(result.revision,target.expected_revision),
              "public C2 read returns the fixed background document and revision");
          if(call)check(ui_capability_forget(info.host,call)==UI_STATUS_OK,"C2 read releases its call");}}
    open_path(&host,argv[2]);pump();legacy_first=ui_workspace_active(host.workspace);
    open_path(&host,argv[2]);pump();legacy_second=ui_workspace_active(host.workspace);
    check(legacy_first&&legacy_second&&legacy_first!=legacy_second&&ui_workspace_count(host.workspace)==4,
        "two independent legacy diagnostic fixtures");
    send_selection(&host,"select-target",legacy_first,NULL);send_selection(&host,"select-command",legacy_first,"fixture.add");
    click(host.view,"invoke");pump();
    check(snapshot_value(&host,legacy_first,"count")==1&&snapshot_value(&host,legacy_second,"count")==0,
        "legacy diagnostic targets the background fixture");
    check(host.target==legacy_first&&strstr(host.log?host.log:"","fixture.add"),"fixed target and routed semantic result");
    for(int language=0;language<2;++language){
        ui_app_instance_info_t background={0},active={0};ui_language_info_t queried={0};
        const char *code=language?"zh-CN":"en-US",*other=language?"en-US":"zh-CN";
        check(get_instance(&host,legacy_first,&background)&&get_instance(&host,legacy_second,&active),"language pair exists");
        check(ui_host_set_language(background.host,other)==UI_STATUS_OK&&ui_host_set_language(active.host,code)==UI_STATUS_OK,"applications submit independent languages");pump();
        queried.size=sizeof(queried);check(ui_host_get_language(host.chrome_host,&queried)==UI_STATUS_OK&&queried.source==UI_LANGUAGE_APPLICATION&&!strcmp(queried.language,code),"frontend follows active instance language");
        printf("PARAMETER_LANGUAGE active=%s background=%s\n",code,other);
        test_params(&host,legacy_first,language==0);
    }
    click(host.view,"assistant-toggle");pump();
    click(host.view,"tool-fixture.increment.tool");pump();
    check(snapshot_value(&host,legacy_second,"count")==1,"Web toolbar calls active application command");
    check(ui_web_view_get_element_rect(host.view,"tool-fixture.increment.tool",&control)==UI_STATUS_OK&&control.width<=240,"toolbar respects declared bounded item width");
    printf("Short text tool width: %d\n",control.width);check(control.width<=160,"short text tools remain compact");
    {
        char long_text[12001];json_buffer_t popup={0};
        memset(long_text,'x',sizeof(long_text)-1);long_text[sizeof(long_text)-1]=0;
        append_log(&host,long_text);pump();
        check(host.log&&strlen(host.log)>HOST_DISPLAY_TEXT_LIMIT,"full log storage is retained");
        check(ui_web_view_get_element_rect(host.view,"tool-fixture.increment.tool",&control)==UI_STATUS_OK&&control.width>0,
            "long read-only preview does not interrupt chrome refresh");
        check(create_popup(&host,4,500,300),"long detail popup");
        popup_start(&host,&popup,"Long detail",long_text,0);popup_finish(&host,&popup);
        check(click(host.popup_view,"popup-dismiss"),"all detail chunks render before actions");pump();
        check(!host.popup_hwnd,"long detail popup remains interactive");
    }
    click(host.view,"menu");pump();check(host.popup_hwnd&&host.popup_view&&GetWindow(host.popup_hwnd,GW_OWNER)==root,"menu is an owned Web popup");
    {ui_input_event_t key={0};key.size=sizeof(key);key.kind=UI_INPUT_KEY_DOWN;key.key_code=VK_ESCAPE;
        check(ui_web_view_dispatch_input(host.popup_view,&key)==UI_STATUS_OK,"menu Esc closes through JS bridge");
        check(host.popup_hwnd!=NULL,"menu dismissal is queued outside JS callback");pump();check(!host.popup_hwnd,"popup dismiss is deferred out of JS callback");}
    click(host.view,"menu");pump();click(host.view,"menu");pump();check(!host.popup_hwnd,"repeated framework menu entry closes");
    click(host.view,"menu");pump();PostMessageW(root,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(800,750));pump();check(!host.popup_hwnd,"outside native click closes framework menu");
    click(host.view,"assistant-toggle");pump();check(ui_workspace_activate(host.workspace,legacy_first)==UI_STATUS_OK,"activate confirmation target");
    send_selection(&host,"select-target",legacy_first,NULL);
    send_selection(&host,"select-command",legacy_first,"fixture.destructive");confirm_host=&host;confirm_activate=legacy_second;confirm_allow=0;
    SetTimer(root,50,10,confirm_timer);click(host.view,"invoke");pump();check(snapshot_value(&host,legacy_first,"count")==1,"Web confirmation denial preserves original target");
    confirm_allow=1;SetTimer(root,51,10,confirm_timer);click(host.view,"invoke");pump();
    check(snapshot_value(&host,legacy_first,"count")==2&&snapshot_value(&host,legacy_second,"count")==1,"Web confirmation approval routes to submitted target despite tab switch");
    confirm_host=NULL;
    if(argc>3){
        open_path(&host,argv[3]);pump();cpp=ui_workspace_active(host.workspace);
        check(cpp&&cpp!=first&&cpp!=second,"C++ application loads");send_selection(&host,"select-target",cpp,NULL);
        send_selection(&host,"select-command",cpp,"fixture.cpp.count");check(click(host.view,"advanced-toggle"),"expand original transaction controls");pump();click(host.view,"begin");pump();
        check(host.transaction_id&&host.transaction_instance==cpp,"begin transaction through Web control");
        click(host.view,"invoke");pump();check(snapshot_value(&host,cpp,"count")==1,"C++ command works without OpenGL");
        click(host.view,"commit");pump();check(host.undo_id&&host.undo_instance==cpp&&!host.transaction_id,"commit records original instance");
        click(host.view,"undo");pump();check(snapshot_value(&host,cpp,"count")==0&&!host.undo_id,"Web undo uses committed original transaction");
    }
    (void)ui_workspace_activate(host.workspace,second);pump();
    for(i=0;i<4;++i)for(j=0;j<3;++j){
        /* Resize a real top window where Windows permits. Full logical/DPI
           matrices are exercised separately without desktop max-track limits. */
        MoveWindow(root,0,0,sizes[i][0],sizes[i][1],FALSE);host.dpi=dpis[j];layout(&host);pump();
        check(ui_web_view_get_element_rect(host.view,"workspace",&workspace)==UI_STATUS_OK,"responsive Web viewport query");
        check(workspace.width>=0&&workspace.height>=0,"responsive viewport has nonnegative size");
        check(get_instance(&host,second,&info),"DPI instance exists");
        (void)ui_host_get_rect(info.host,UI_LAYOUT_REGION_MAIN,&main);
        (void)ui_surface_get_rect(info.host->surfaces,&logical);(void)ui_surface_get_pixel_rect(info.host->surfaces,&pixel);
        check(logical.width==main.width&&logical.height==main.height,"GL tracks logical main area");
        check(pixel.width==MulDiv(main.x+main.width,(int)host.dpi,96)-MulDiv(main.x,(int)host.dpi,96),"GL framebuffer uses physical DPI size");
        mask=CreateRectRgn(0,0,0,0);check(GetWindowRgn(host.web_hwnd,mask)!=ERROR,"composition window has explicit region");
        if(main.width&&main.height)check(!PtInRegion(mask,MulDiv(workspace.x+main.x+main.width/2,(int)host.dpi,96),
            MulDiv(workspace.y+main.y+main.height/2,(int)host.dpi,96)),"Web chrome leaves native canvas input island");DeleteObject(mask);
        check(ui_web_view_get_element_rect(host.view,"menu",&control)==UI_STATUS_OK&&control.width>0,"public Web menu remains reachable");
    }
    host.dpi=GetDpiForWindow(root);layout(&host);pump();ShowWindow(root,SW_MINIMIZE);pump();ShowWindow(root,SW_RESTORE);pump();
    check(IsWindow(surface_a)&&IsWindow(surface_b),"minimize and restore preserve contexts");
    (void)snprintf(tab,sizeof(tab),"close-%llu",(unsigned long long)first);click(host.view,tab);pump();
    check(!get_instance(&host,first,&info)&&ui_workspace_active(host.workspace)==second,"closing background tab preserves active app");
    SendMessageW(root,WM_CLOSE,0,0);pump();check(!IsWindow(root),"host closes through normal lifecycle");
    if(failures){fprintf(stderr,"Web frontend failures: %d\n",failures);return 1;}
    puts("Web host frontend passed.");return 0;
}
