/* Real maintenance applications, isolated test runtime. No physical-input claim. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_framework/ai_edit_ui.h"
#include "ui_framework/capability_entry.h"
#include "ui_framework/capability_ui.h"
#include "ui_framework/capability_forms.h"
#include "ui_framework/app_data.h"
#include "ui_internal.h"
#include "yyjson.h"
#include "sqlite3.h"
__declspec(dllimport) ui_status_t ui_ai_edit_fixture_action(ui_ai_service_t *,int,const char *);
__declspec(dllimport) void ui_ai_edit_fixture(ui_ai_service_t *,int,uint64_t);
__declspec(dllimport) ui_status_t ui_ai_edit_fixture_manual(ui_host_t *,const char *,void *);
__declspec(dllimport) ui_status_t ui_ai_edit_fixture_form(ui_host_t *,const char *,const char *,const char *);
static unsigned checks,failures,sequence;
static ui_workspace_t *workspace;static ui_ai_service_t *service;static uint64_t first,second;
static ui_app_instance_info_t app;static const char *resource,*reader,*manual_params;static uint64_t manual_call;
static char state[524289],document[262145],id[65],path[4096];
#define CHECK(x) do{++checks;if(!(x)){++failures;fprintf(stderr,"line %d: %s\n",__LINE__,#x);}}while(0)
static void text_field(const char *json,const char *key,char *out,size_t n)
{yyjson_doc *d=yyjson_read(json,strlen(json),0);const char *s=d?yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(d),key)):NULL;strcpy_s(out,n,s?s:"");yyjson_doc_free(d);}
static int integer(const char *json,const char *key)
{yyjson_doc *d=yyjson_read(json,strlen(json),0);int n=d?(int)yyjson_get_int(yyjson_obj_get(yyjson_doc_get_root(d),key)):-1;yyjson_doc_free(d);return n;}
static void refresh(void)
{char *json=NULL;CHECK(ui_ai_edit_get_state(service,&json)==UI_STATUS_OK);if(json){CHECK(strlen(json)<sizeof(state));strcpy_s(state,sizeof(state),json);ui_ai_release(json);}}
static void pump(void)
{MSG m;unsigned n=0;while(n++<128&&PeekMessageW(&m,NULL,0,0,PM_REMOVE)){if(m.message!=WM_QUIT){TranslateMessage(&m);DispatchMessageW(&m);}}ui_workspace_poll(workspace);CHECK(ui_ai_service_poll(service,64)==UI_STATUS_OK);refresh();(void)MsgWaitForMultipleObjects(0,NULL,FALSE,1,QS_ALLINPUT);}
static int wait_phase(int wanted)
{DWORD start=GetTickCount();do{pump();if(integer(state,"phase")==wanted)return 1;}while(GetTickCount()-start<5000);fprintf(stderr,"state %.1600s\n",state);return 0;}
static int read_model(const char *cap,const char *params)
{ui_cap_target_t t={0};ui_cap_result_t result={0};uint64_t call=0;ui_status_t status;t.size=sizeof(t);t.version=1;status=ui_capability_bind(app.host,resource,&t);if(status)return 0;status=ui_capability_prepare(app.host,cap,&t,params,&call);if(status)return 0;status=ui_capability_dispatch(app.host,call);if(status){(void)ui_capability_forget(app.host,call);return 0;}result.size=sizeof(result);result.version=1;status=ui_capability_get_result(app.host,call,&result);if(!status&&result.outcome==UI_CAP_OK&&result.output_json){CHECK(strlen(result.output_json)<sizeof(document));strcpy_s(document,sizeof(document),result.output_json);}else status=UI_STATUS_VALIDATION_FAILED;CHECK(ui_capability_forget(app.host,call)==UI_STATUS_OK);return status==UI_STATUS_OK;}
static void expect(const char *fragment)
{CHECK(read_model(reader,"{}"));if(!strstr(document,fragment))fprintf(stderr,"document %.1200s expected %s\n",document,fragment);CHECK(strstr(document,fragment)!=NULL);}
static int act(ui_ai_edit_action_t action)
{char hash[65];refresh();text_field(state,"binding_hash",hash,65);return ui_ai_edit_fixture_action(service,action,hash);}
static void forget(void)
{refresh();text_field(state,"id",id,65);CHECK(ui_ai_edit_forget(service,id)==UI_STATUS_OK);}
static void propose(const char *cap,const char *params)
{ui_ai_edit_request_t q={0};ui_cap_target_t t={0};char client[65],*desc=NULL,*schema;yyjson_doc *d;
 CHECK(ui_capability_describe_v2(app.host,cap,&desc)==UI_STATUS_OK);if(!desc)return;d=yyjson_read(desc,strlen(desc),0);CHECK(d!=NULL);CHECK(yyjson_get_int(yyjson_obj_get(yyjson_doc_get_root(d),"edit_contract"))==1);schema=yyjson_val_write(yyjson_obj_get(yyjson_doc_get_root(d),"input_schema"),0,NULL);CHECK(schema!=NULL);
 t.size=sizeof(t);t.version=1;CHECK(ui_capability_bind(app.host,resource,&t)==UI_STATUS_OK);q.size=sizeof(q);q.version=1;snprintf(client,65,"application-%u",++sequence);q.client_request_id=client;q.capability_id=cap;q.params_json=params;q.parameter_constraint_schema=schema;q.target.size=sizeof(q.target);q.target.version=2;q.target.resource.size=sizeof(q.target.resource);q.target.resource.version=2;CHECK(ui_capability_resource_ref_v2(app.host,resource,&q.target.resource)==UI_STATUS_OK);strcpy_s(q.target.expected_revision,128,t.expected_revision);strcpy_s(q.target.scope_json,sizeof(q.target.scope_json),"{\"access\":\"write\"}");CHECK(ui_ai_edit_propose(service,&q,id)==UI_STATUS_OK);free(schema);yyjson_doc_free(d);ui_capability_release(desc);CHECK(wait_phase(UI_AI_EDIT_SCOPE_WAIT));}
static void finish(const char *fragment)
{CHECK(wait_phase(UI_AI_EDIT_DONE));CHECK(integer(state,"effect")==UI_CAP2_EFFECT_APPLIED);CHECK(strstr(state,"\"storage_confirmed\":true")&&strstr(state,"undo-"));expect(fragment);}
static void edit(const char *cap,const char *params,const char *before,const char *after)
{propose(cap,params);CHECK(act(UI_AI_EDIT_CONFIRM)==UI_STATUS_OK);if(integer(state,"risk")){CHECK(wait_phase(UI_AI_EDIT_APPROVAL_WAIT));CHECK(act(UI_AI_EDIT_APPROVE)==UI_STATUS_OK);CHECK(act(UI_AI_EDIT_APPROVE)!=UI_STATUS_OK);}CHECK(ui_workspace_activate(workspace,second)==UI_STATUS_OK);CHECK(wait_phase(UI_AI_EDIT_COMMIT));expect(before);finish(after);}
static void cancelled(const char *cap,const char *params,const char *before)
{propose(cap,params);CHECK(act(UI_AI_EDIT_CONFIRM)==UI_STATUS_OK);CHECK(wait_phase(UI_AI_EDIT_COMMIT));expect(before);CHECK(ui_ai_edit_cancel(service,id)==UI_STATUS_OK);CHECK(wait_phase(UI_AI_EDIT_DONE));CHECK(integer(state,"effect")==UI_CAP2_EFFECT_NONE&&strstr(state,"\"rolled_back\":true"));expect(before);forget();}
static void undo(const char *fragment)
{CHECK(act(UI_AI_EDIT_UNDO)==UI_STATUS_OK);if(integer(state,"risk")){CHECK(wait_phase(UI_AI_EDIT_APPROVAL_WAIT));CHECK(act(UI_AI_EDIT_APPROVE)==UI_STATUS_OK);}finish(fragment);forget();}
static ui_status_t collect(const ui_cap_ui_context_t *c,char *out,size_t capacity,size_t *length,void *data)
{(void)c;(void)data;*length=strlen(manual_params);if(*length>=capacity)return UI_STATUS_LIMIT_EXCEEDED;memcpy(out,manual_params,*length+1);return UI_STATUS_OK;}
static void notice(const ui_cap_ui_notice_t *n,void *data){(void)data;if(n->call_id)manual_call=n->call_id;}
static ui_status_t manual(const char *cap,const char *params)
{ui_menu_item_desc_t item={0};ui_cap_ui_binding_desc_t bind={0};ui_cap_result_v2_t result={0};char menu[64];uint64_t binding=0;ui_status_t status;snprintf(menu,64,"app-test-%u",++sequence);item.size=sizeof(item);item.id=menu;item.title=menu;item.menu_path="Test";item.command_id=cap;CHECK(ui_host_register_menu_item(app.host,&item)==UI_STATUS_OK);bind.size=sizeof(bind);bind.version=1;bind.capability_id=cap;bind.menu_item_id=menu;bind.purpose=UI_CAP_UI_INVOKE;bind.collect=collect;bind.observe=notice;bind.resource.size=sizeof(bind.resource);bind.resource.version=2;CHECK(ui_capability_resource_ref_v2(app.host,resource,&bind.resource)==UI_STATUS_OK);CHECK(ui_capability_ui_bind(app.host,&bind,&binding)==UI_STATUS_OK);manual_params=params;manual_call=0;CHECK(ui_workspace_activate(workspace,first)==UI_STATUS_OK);status=ui_ai_edit_fixture_manual(app.host,menu,&bind);
 if(manual_call){result.size=sizeof(result);result.version=2;CHECK(ui_capability_get_result_v2(app.host,manual_call,&result)==UI_STATUS_OK);if(!status)CHECK(result.outcome==UI_CAP2_OK);CHECK(ui_capability_forget_v2(app.host,manual_call)==UI_STATUS_OK);}CHECK(ui_capability_ui_begin_unbind(app.host,binding)==UI_STATUS_OK);CHECK(ui_capability_ui_finish_unbind(app.host,binding)==UI_STATUS_OK);return status;}
static void properties(const char *cap,int stateful)
{ui_component_t *form=ui_component_find(app.host,"form"),*dialog=ui_component_find(app.host,"dialog");ui_cell_t cell={0};ui_cap_form_state_t f={0};CHECK(form&&dialog);CHECK(ui_ai_edit_fixture_form(app.host,"form","name","uncommitted form")==UI_STATUS_OK);CHECK(ui_ai_edit_fixture_form(app.host,"dialog","name","uncommitted dialog")==UI_STATUS_OK);expect("\"name\":\"Untitled\"");
 edit(cap,stateful?"{\"fields\":{\"name\":\"AI property\",\"mode\":\"high\",\"color\":\"#123456FF\"}}":"{\"fields\":{\"name\":\"AI property\",\"size\":2.5,\"enabled\":false,\"mode\":\"手动\",\"notes\":\"actual notes\"}}","\"name\":\"Untitled\"","\"name\":\"AI property\"");
 f.size=sizeof(f);f.version=1;CHECK(ui_capability_form_get_state(form,&f)==UI_STATUS_OK&&f.conflict_fields>0);CHECK(ui_capability_form_get_state(dialog,&f)==UI_STATUS_OK&&f.conflict_fields>0);cell.size=sizeof(cell);CHECK(ui_component_get_field(form,"name",&cell)==UI_STATUS_OK&&!strcmp(cell.text,"uncommitted form"));CHECK(ui_component_get_field(dialog,"name",&cell)==UI_STATUS_OK&&!strcmp(cell.text,"uncommitted dialog"));CHECK(ui_ai_edit_fixture_form(app.host,"form",NULL,"submit")==UI_STATUS_VALIDATION_FAILED);expect("\"name\":\"AI property\"");undo("\"name\":\"Untitled\"");
 CHECK(ui_workspace_activate(workspace,first)==UI_STATUS_OK);CHECK(ui_ai_edit_fixture_form(app.host,"form",NULL,"conflict-keep")==UI_STATUS_OK);CHECK(ui_ai_edit_fixture_form(app.host,"form",NULL,"submit")==UI_STATUS_OK);expect("\"name\":\"uncommitted form\"");}
static void stateful(void)
{CHECK(manual("test.edit","{\"id\":\"9007199254741000\",\"column\":\"value\",\"text\":\"55\"}")==UI_STATUS_OK);
 cancelled("test.edit","{\"id\":\"9007199254741000\",\"column\":\"value\",\"text\":\"99\"}","\"changed_cells\":1");edit("test.edit","{\"id\":\"9007199254741000\",\"column\":\"value\",\"text\":\"66\"}","\"changed_cells\":1","\"changed_cells\":1");CHECK(read_model("state.cell.read","{\"id\":\"9007199254741000\",\"column\":\"value\"}")&&strstr(document,"\"text\":\"66\""));undo("\"changed_cells\":1");CHECK(read_model("state.cell.read","{\"id\":\"9007199254741000\",\"column\":\"value\"}")&&strstr(document,"\"text\":\"55\""));properties("test.submit",1);
 edit("test.modal.close","{\"fields\":{\"name\":\"shared dialog name\"}}","\"name\":\"uncommitted form\"","\"name\":\"shared dialog name\"");undo("\"name\":\"uncommitted form\"");
 /* Existing file effects remain explicitly policy-only; never touch a user path. */
 resource="state.preferences";for(unsigned i=0;i<3;++i){const char *caps[]={"state.save","language.zh","language.en"};propose(caps[i],"{}");CHECK(act(UI_AI_EDIT_CONFIRM)==UI_STATUS_OK);CHECK(wait_phase(UI_AI_EDIT_APPROVAL_WAIT));if(i==2)ui_ai_edit_fixture(service,2,4);CHECK(act(UI_AI_EDIT_APPROVE)==UI_STATUS_OK);if(i==2){CHECK(wait_phase(UI_AI_EDIT_UNKNOWN));CHECK(act(UI_AI_EDIT_RECONCILE)==UI_STATUS_OK);CHECK(wait_phase(UI_AI_EDIT_DONE));CHECK(strstr(state,"reconciled")&&integer(state,"effect")==UI_CAP2_EFFECT_NONE);{char transaction[65];text_field(state,"transaction_id",transaction,65);CHECK(!transaction[0]);}}else{CHECK(wait_phase(UI_AI_EDIT_DONE));CHECK(strstr(state,"effect_not_enabled")&&integer(state,"effect")==UI_CAP2_EFFECT_NONE);}forget();}resource="state.document";}
static void sample(void)
{cancelled("demo.rename","{\"id\":\"1\",\"text\":\"cancelled tree\"}","\"changes\":[]");properties("demo.submit",0);edit("demo.edit","{\"id\":\"9007199254741000\",\"column\":\"checked\",\"text\":\"true\"}","\"changes\":[]","\"text\":\"true\"");undo("\"changes\":[]");edit("demo.rename","{\"id\":\"1\",\"text\":\"Real tree name\"}","\"changes\":[]","Real tree name");{ui_element_presentation_t p={0};p.size=sizeof(p);CHECK(ui_component_get_presentation(ui_component_find(app.host,"tree"),"tree-label-1",&p)==UI_STATUS_OK&&strstr(p.text_utf8,"Real tree name"));}undo("\"changes\":[]");{ui_element_presentation_t p={0};p.size=sizeof(p);CHECK(ui_component_get_presentation(ui_component_find(app.host,"tree"),"tree-label-1",&p)==UI_STATUS_OK&&!strstr(p.text_utf8,"Real tree name"));}}
static BOOL CALLBACK find_note(HWND window,LPARAM data)
{wchar_t name[32];HWND *note=(HWND *)data;if(GetDlgCtrlID(window)==2&&GetClassNameW(window,name,32)&&!_wcsicmp(name,L"EDIT")){*note=window;return FALSE;}return TRUE;}
static double real_field(const char *json,const char *key)
{yyjson_doc *d=yyjson_read(json,strlen(json),0);double n=d?yyjson_get_num(yyjson_obj_get(yyjson_doc_get_root(d),key)):-1;yyjson_doc_free(d);return n;}
static void expect_eda_blocks(size_t expected)
{
    yyjson_doc *parsed;
    yyjson_val *objects;
    int read_ok = read_model(reader, "{}");
    CHECK(read_ok);
    if (!read_ok) return;
    parsed = yyjson_read(document, strlen(document), 0);
    objects = yyjson_obj_get(yyjson_doc_get_root(parsed), "objects");
    CHECK(yyjson_is_arr(objects) && yyjson_arr_size(objects) == expected);
    yyjson_doc_free(parsed);
}
static void eda_instance_writes(void)
{
    ui_app_instance_info_t original = app, other = {0};
    uint64_t original_first = first;
    ui_status_t status;

    CHECK(manual("eda.add_block", "{}") == UI_STATUS_OK);
    other.size = sizeof(other);
    status = ui_workspace_get_instance(workspace, second, &other);
    CHECK(status == UI_STATUS_OK);
    if (status != UI_STATUS_OK) return;
    first = second;
    app = other;
    expect_eda_blocks(0);
    CHECK(manual("eda.add_block", "{}") == UI_STATUS_OK);
    CHECK(manual("eda.add_block", "{}") == UI_STATUS_OK);
    expect_eda_blocks(2);
    first = original_first;
    app = original;
    expect_eda_blocks(1);
}
static void eda(void)
{eda_instance_writes();edit("eda.add_block","{}","\"id\":\"1\"","\"id\":\"2\"");undo("\"id\":\"1\"");cancelled("eda.add_block","{}","\"id\":\"1\"");propose("eda.clear","{}");CHECK(act(UI_AI_EDIT_CONFIRM)==UI_STATUS_OK);CHECK(wait_phase(UI_AI_EDIT_APPROVAL_WAIT));expect("\"id\":\"1\"");CHECK(ui_ai_edit_cancel(service,id)==UI_STATUS_OK);CHECK(wait_phase(UI_AI_EDIT_DONE));expect("\"id\":\"1\"");forget();
 edit("eda.clear","{}","\"id\":\"1\"","\"objects\":[]");undo("\"id\":\"1\"");
 {HWND note=NULL;wchar_t draft[128];char revision[128],params[1024];EnumChildWindows((HWND)app.native_container,find_note,(LPARAM)&note);CHECK(note!=NULL);CHECK(SetWindowTextW(note,L"preserved native draft"));SendMessageW(GetParent(note),WM_COMMAND,MAKEWPARAM(2,EN_CHANGE),(LPARAM)note);resource="eda.view";reader="eda.view.read";expect("\"draft_dirty\":true");resource="eda.document";reader="eda.document.read";CHECK(read_model(reader,"{}"));text_field(document,"revision",revision,128);snprintf(params,sizeof(params),"{\"text\":\"committed AI note\",\"base_revision\":\"%s\",\"generation\":\"1\"}",revision);edit("eda.note.submit",params,"\"id\":\"1\"","\"note\":\"committed AI note\"");CHECK(act(UI_AI_EDIT_UNDO)==UI_STATUS_OK);CHECK(wait_phase(UI_AI_EDIT_DONE));CHECK(integer(state,"effect")==UI_CAP2_EFFECT_APPLIED);expect("\"id\":\"1\"");CHECK(!strstr(document,"committed AI note"));CHECK(GetWindowTextW(note,draft,128)>0&&!wcscmp(draft,L"preserved native draft"));resource="eda.view";reader="eda.view.read";expect("\"draft_conflict\":true");resource="eda.document";reader="eda.document.read";forget();edit("eda.add_block","{}","\"id\":\"1\"","\"id\":\"4\"");undo("\"id\":\"1\"");}
 /* Clear retains its existing view reset even when the document is empty. */
 CHECK(ui_workspace_activate(workspace,first)==UI_STATUS_OK);CHECK(manual("eda.clear","{}")==UI_STATUS_OK);resource="eda.view";CHECK(manual("eda.zoom_in","{}")==UI_STATUS_OK);reader="eda.view.read";CHECK(read_model(reader,"{}")&&real_field(document,"zoom")>1);resource="eda.document";reader="eda.document.read";edit("eda.clear","{}","\"objects\":[]","\"objects\":[]");resource="eda.view";reader="eda.view.read";CHECK(read_model(reader,"{}")&&real_field(document,"zoom")==1);resource="eda.document";reader="eda.document.read";forget();}
static void counter(void)
{CHECK(manual("counter.increment","{}")==UI_STATUS_OK);cancelled("counter.increment","{}","\"count\":1");edit("counter.increment","{}","\"count\":1","\"count\":2");undo("\"count\":1");}
int wmain(int argc,wchar_t **argv)
{
 ui_workspace_config_t wc={0};ui_ai_service_config_t sc={0};ui_ai_service_state_t ss={0};char package[32768],folder[4096];DWORD start;sqlite3 *db=NULL;sqlite3_stmt *q=NULL;int complete=0;HWND parent=NULL;GUID unique;char unique_text[33];
 if(argc!=5)return 2;CHECK(CreateDirectoryW(argv[3],NULL)||GetLastError()==ERROR_ALREADY_EXISTS);CHECK(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,argv[3],-1,folder,sizeof(folder),NULL,NULL)>0);CHECK(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,argv[1],-1,package,sizeof(package),NULL,NULL)>0);CHECK(CoCreateGuid(&unique)==S_OK);for(unsigned i=0;i<16;++i)snprintf(unique_text+i*2,3,"%02x",((const unsigned char *)&unique)[i]);snprintf(path,sizeof(path),"%s/ai-%s.db",folder,unique_text);SetEnvironmentVariableW(L"UI_API7_OSMESA_DLL",argv[4]);SetEnvironmentVariableW(L"UI_API7_BACKEND",L"light");SetEnvironmentVariableW(L"UI_STATE_EXAMPLE_HOME",argv[3]);SetEnvironmentVariableW(L"UI_FEATURES_NO_GL",!wcscmp(argv[2],L"features_no_gl")?L"1":NULL);
 wc.size=sizeof(wc);wc.run_mode=UI_RUN_OFFSCREEN;if(!wcscmp(argv[2],L"minimal_eda")||!wcscmp(argv[2],L"generic_components")){parent=CreateWindowExW(0,L"STATIC",L"P4 hidden real WGL workspace",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,-16000,-16000,1100,800,NULL,NULL,GetModuleHandleW(NULL),NULL);CHECK(parent!=NULL);wc.native_parent=parent;wc.run_mode=UI_RUN_WINDOWED;}workspace=ui_workspace_create(&wc);CHECK(workspace!=NULL);if(!workspace)return 1;CHECK(ui_workspace_set_rect(workspace,&(ui_rect_t){0,0,1100,800},96)==UI_STATUS_OK);{ui_status_t status=ui_workspace_open(workspace,package,&first);if(status)fprintf(stderr,"open %d: %s\n",status,ui_workspace_last_error(workspace));CHECK(status==UI_STATUS_OK);if(status)return 1;CHECK(ui_workspace_open(workspace,package,&second)==UI_STATUS_OK);}app.size=sizeof(app);CHECK(ui_workspace_get_instance(workspace,first,&app)==UI_STATUS_OK);if(!app.host)return 1;
 if(!wcscmp(argv[2],L"stateful_components")){resource="state.document";reader="state.document.read";}else if(!wcscmp(argv[2],L"minimal_eda")){resource="eda.document";reader="eda.document.read";}else if(!wcscmp(argv[2],L"web_counter")){resource="counter.document";reader="counter.read";}else{resource="demo.document";reader="demo.document.read";}
 sc.size=sizeof(sc);sc.version=1;sc.workspace=workspace;sc.storage_path_utf8=path;CHECK(ui_ai_service_create(&sc,&service)==UI_STATUS_OK);CHECK(ui_ai_service_open(service)==UI_STATUS_OK);ss.size=sizeof(ss);ss.version=1;start=GetTickCount();do{ui_workspace_poll(workspace);CHECK(ui_ai_service_poll(service,64)==UI_STATUS_OK);CHECK(ui_ai_service_get_state(service,&ss)==UI_STATUS_OK);if(ss.phase==UI_AI_READY)break;SwitchToThread();}while(GetTickCount()-start<5000);CHECK(ss.phase==UI_AI_READY);CHECK(ui_ai_edit_enable(service)==UI_STATUS_OK);start=GetTickCount();do{pump();if(integer(state,"schema")==1&&strstr(state,"migration_confirmation_required"))break;}while(GetTickCount()-start<5000);CHECK(integer(state,"schema")==1);CHECK(act(UI_AI_EDIT_MIGRATE)==UI_STATUS_OK);start=GetTickCount();do{pump();if(integer(state,"schema")==2&&integer(state,"phase")==UI_AI_EDIT_IDLE)break;}while(GetTickCount()-start<5000);CHECK(integer(state,"schema")==2);
 if(!wcscmp(argv[2],L"stateful_components"))stateful();else if(!wcscmp(argv[2],L"minimal_eda"))eda();else if(!wcscmp(argv[2],L"web_counter"))counter();else sample();
 CHECK(ui_ai_service_request_close(service)==UI_STATUS_OK);start=GetTickCount();do{pump();CHECK(ui_ai_service_get_state(service,&ss)==UI_STATUS_OK);if(ss.phase==UI_AI_CLOSED&&!ss.worker_alive){complete=1;break;}}while(GetTickCount()-start<5000);CHECK(complete);complete=0;start=GetTickCount();do{ui_status_t destroyed=ui_ai_service_destroy(service);if(destroyed==UI_STATUS_OK){complete=1;service=NULL;break;}CHECK(destroyed==UI_STATUS_PENDING);pump();}while(GetTickCount()-start<5000);CHECK(complete);if(!complete)return 1;CHECK(ui_workspace_close_all(workspace)==UI_STATUS_OK);start=GetTickCount();while(ui_workspace_count(workspace)&&GetTickCount()-start<5000){ui_workspace_poll(workspace);SwitchToThread();}CHECK(ui_workspace_count(workspace)==0);CHECK(ui_workspace_destroy(workspace)==UI_STATUS_OK);if(parent)DestroyWindow(parent);
 CHECK(sqlite3_open_v2(path,&db,SQLITE_OPEN_READONLY,NULL)==SQLITE_OK);CHECK(sqlite3_prepare_v2(db,"SELECT count(*) FROM runs WHERE terminal=0",-1,&q,NULL)==SQLITE_OK);CHECK(sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==0);sqlite3_finalize(q);CHECK(sqlite3_prepare_v2(db,"SELECT count(*) FROM runs r WHERE (SELECT count(*) FROM events e WHERE e.run_id=r.id AND e.terminal=1)<>1",-1,&q,NULL)==SQLITE_OK);CHECK(sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==0);sqlite3_finalize(q);sqlite3_close(db);
 printf("P4 real app %ls checks=%u failures=%u\n",argv[2],checks,failures);return failures?1:0;
}
