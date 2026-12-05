#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "ui_framework/native.h"
#include "ui_framework/menus.h"
#include "ui_framework/language.h"

static int failures,hits,clicked;
static HMENU popup;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);++failures;}}while(0)
static void action(ui_host_t *host,uint64_t request,const char *id,const char *args,const char *source,void *data)
{(void)id;(void)args;(void)source;(void)data;++hits;CHECK(ui_host_reply(host,request,1,"{}")==0);}

static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp)
{
    if(msg==WM_TIMER && wp==1){
        if(clicked){EndMenu();return 0;}
        RECT r;DWORD pid=0;wchar_t cls[80]={0};
        if(!GetMenuItemRect(NULL,popup,0,&r)){EndMenu();return 0;}
        POINT p={(r.left+r.right)/2,(r.top+r.bottom)/2};
        HWND target=WindowFromPoint(p);GetWindowThreadProcessId(target,&pid);
        GetClassNameW(target,cls,80);
        if(pid!=GetCurrentProcessId() || wcscmp(cls,L"#32768") || GetForegroundWindow()!=w){EndMenu();return 0;}
        if(!SetCursorPos(p.x,p.y)){EndMenu();return 0;}
        INPUT clicks[2]={0};clicks[0].type=clicks[1].type=INPUT_MOUSE;
        clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        clicked=SendInput(2,clicks,sizeof(INPUT))==2;
        if(!clicked)EndMenu();
        return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
static void click_leaf(HWND w,HMENU sub)
{
    clicked=0;popup=sub;SetTimer(w,1,100,NULL);
    TrackPopupMenu(sub,TPM_LEFTALIGN|TPM_LEFTBUTTON,180,180,0,w,NULL);
    KillTimer(w,1);CHECK(clicked);
    MSG msg;
    while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
}
/* Feed physical Ctrl+E through the same UI-thread dispatch entry as an app. */
static void press_shortcut(HWND w,ui_host_t *h,int enabled)
{
    if(GetForegroundWindow()!=w){CHECK(0);return;}
    SetFocus(w);
    INPUT keys[4]={0};WORD vk[]={VK_CONTROL,'E','E',VK_CONTROL};
    for(int i=0;i<4;++i){keys[i].type=INPUT_KEYBOARD;keys[i].ki.wVk=vk[i];
        if(i>=2)keys[i].ki.dwFlags=KEYEVENTF_KEYUP;}
    CHECK(SendInput(4,keys,sizeof(INPUT))==4);
    int seen=0,released=0;ULONGLONG deadline=GetTickCount64()+2000;
    while(!released && GetTickCount64()<deadline){
        MSG msg;
        while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE)){
            if(msg.hwnd==w && msg.message==WM_KEYDOWN && msg.wParam=='E'){
                ++seen;CHECK(GetKeyState(VK_CONTROL)<0);
                CHECK(!!ui_host_dispatch_shortcut(h,'E',1,0)==enabled);continue;
            }
            if(msg.hwnd==w && msg.message==WM_KEYUP && msg.wParam==VK_CONTROL)released=1;
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if(!released)MsgWaitForMultipleObjects(0,NULL,FALSE,20,QS_ALLINPUT);
    }
    CHECK(seen==1 && released);
}
static void title(HMENU m,const wchar_t *expected)
{
    wchar_t name[80]={0};CHECK(GetMenuStringW(m,0,name,80,MF_BYPOSITION)>0 && !wcscmp(name,expected));
}
int main(void)
{
    ui_framework_initialize();WNDCLASSW wc={0};wc.hInstance=GetModuleHandleW(NULL);
    wc.lpszClassName=L"NativeMenuState";wc.lpfnWndProc=proc;CHECK(RegisterClassW(&wc));
    HWND w=CreateWindowW(wc.lpszClassName,L"Menu state",WS_OVERLAPPEDWINDOW|WS_VISIBLE,40,40,520,340,NULL,NULL,wc.hInstance,NULL);
    SetForegroundWindow(w);
    ui_host_config_t cfg={0};cfg.size=sizeof(cfg);cfg.api_version=UI_FRAMEWORK_API_VERSION;cfg.native_parent=w;
    ui_host_t *h=ui_host_create(&cfg);if(!h)return 1;
    ui_command_desc_t cmd={0};cmd.size=sizeof(cmd);cmd.id="edit";cmd.title="Edit";cmd.shortcut_key='E';cmd.shortcut_modifiers=1;cmd.handler=action;
    CHECK(ui_host_register_command(h,&cmd)==0);
    ui_menu_group_desc_t group={0};group.size=sizeof(group);group.path="file";group.title="File";group.access_key='F';
    CHECK(ui_host_register_menu_group(h,&group)==0);
    group.path="file/edit";group.title="Edit";group.access_key='E';CHECK(ui_host_register_menu_group(h,&group)==0);
    ui_menu_item_desc_t item={0};item.size=sizeof(item);item.id="edit.item";item.command_id="edit";item.title="Replace";item.menu_path=group.path;item.access_key='R';
    CHECK(ui_host_register_menu_item(h,&item)==0);
    ui_native_shell_config_t sc={0};sc.size=sizeof(sc);sc.host=h;sc.native_parent=w;
    ui_native_shell_t *shell=ui_native_shell_create(&sc);if(!shell)return 1;
    CHECK(ui_native_window_set_menu_layout(w,144,13,6)==0);
    CHECK(ui_host_set_title(h,UI_TEXT_MENU_ITEM,"edit.item","替换")==0);
    CHECK(ui_host_set_title(h,UI_TEXT_MENU_GROUP,"file/edit","编辑")==0);
    CHECK(ui_host_set_title(h,UI_TEXT_MENU_GROUP,"file","文件")==0);
    HMENU root=GetMenu(w),sub=GetSubMenu(root,0),leaf=GetSubMenu(sub,0);
    title(root,L"文件(&F)");title(sub,L"编辑(&E)");title(leaf,L"替换(&R)");
    MENUITEMINFOW mi={sizeof(mi)};mi.fMask=MIIM_FTYPE;
    CHECK(GetMenuItemInfoW(root,0,TRUE,&mi) && (mi.fType&MFT_OWNERDRAW));
    UINT id=GetMenuItemID(leaf,0);
    ui_command_state_t state={0};state.size=sizeof(state);state.visible=1;
    CHECK(ui_host_set_command_state(h,"edit",&state)==0);
    CHECK(GetMenuState(leaf,0,MF_BYPOSITION)&MF_GRAYED);
    click_leaf(w,leaf);CHECK(hits==0);
    press_shortcut(w,h,0);CHECK(hits==0);
    ui_native_shell_handle_message(shell,w,WM_COMMAND,id,0,NULL);CHECK(hits==0);
    CHECK(ui_host_set_title(h,UI_TEXT_MENU_ITEM,"edit.item","Replace")==0);
    leaf=GetSubMenu(GetSubMenu(GetMenu(w),0),0);title(leaf,L"Replace(&R)");
    CHECK(GetMenuState(leaf,0,MF_BYPOSITION)&MF_GRAYED);
    state.enabled=1;CHECK(ui_host_set_command_state(h,"edit",&state)==0);
    CHECK(!(GetMenuState(leaf,0,MF_BYPOSITION)&MF_GRAYED));
    click_leaf(w,leaf);CHECK(hits==1);
    press_shortcut(w,h,1);CHECK(hits==2);
    ui_native_window_set_menu_layout(w,0,0,0);ui_native_shell_destroy(shell);ui_host_destroy(h);DestroyWindow(w);
    printf("expected 2 enabled callbacks; actual %d; failures %d\n",hits,failures);
    return failures!=0;
}
