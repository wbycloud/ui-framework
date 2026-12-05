#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "ui_framework/native.h"
#include "ui_framework/menus.h"

static int failures;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);++failures;}}while(0)
static void hit(ui_host_t *h,uint64_t request,const char *id,const char *args,const char *source,void *data)
{(void)id;(void)args;(void)source;++*(int *)data;CHECK(ui_host_reply(h,request,1,"{}")==UI_STATUS_OK);}

static ui_menu_contribution_item_t item(const char *id,const char *title,int order,int key,int *hits)
{
    ui_menu_contribution_item_t i={0};
    i.command.size=sizeof(i.command);i.command.id=id;i.command.title=title;i.command.handler=hit;
    i.command.user_data=hits;i.command.shortcut_key=key;i.command.shortcut_modifiers=key?1:0;
    i.menu.size=sizeof(i.menu);i.menu.id=id;i.menu.menu_path="file";i.menu.title=title;
    i.menu.command_id=id;i.menu.order=order;return i;
}

static void label(HMENU menu,int pos,const wchar_t *expected)
{
    wchar_t text[128]={0};CHECK(GetMenuStringW(menu,pos,text,128,MF_BYPOSITION)>0);
    if(wcscmp(text,expected))fwprintf(stderr,L"got [%ls] expected [%ls]\n",text,expected);
    CHECK(!wcscmp(text,expected));
}

int main(void)
{
    ui_framework_initialize();
    HWND w=CreateWindowW(L"STATIC",L"Menu contribution test",WS_OVERLAPPEDWINDOW|WS_VISIBLE,50,50,500,300,NULL,NULL,NULL,NULL);
    HWND parent=CreateWindowW(L"STATIC",L"",WS_CHILD,0,0,500,300,w,NULL,NULL,NULL);
    ui_host_config_t cfg={0};cfg.size=sizeof(cfg);cfg.api_version=UI_FRAMEWORK_API_VERSION;cfg.native_parent=parent;
    ui_host_t *h=ui_host_create(&cfg);if(!h)return 1;
    int ah=0,bh=0,xh=0,yh=0;
    ui_menu_contribution_item_t a=item("a","Alpha",10,'A',&ah),b=item("b","Beta",20,'B',&bh);
    ui_menu_group_desc_t group={0};group.size=sizeof(group);group.path="file";group.title="File";group.access_key='F';
    CHECK(ui_host_register_menu_group(h,&group)==UI_STATUS_OK);
    CHECK(ui_host_register_command(h,&a.command)==0 && ui_host_register_menu_item(h,&a.menu)==0);
    CHECK(ui_host_register_command(h,&b.command)==0 && ui_host_register_menu_item(h,&b.menu)==0);
    ui_native_shell_config_t sc={0};sc.size=sizeof(sc);sc.host=h;sc.native_parent=parent;sc.menu_owner=w;
    sc.flags=UI_NATIVE_SHELL_MANAGED_ACTIVATION;
    ui_native_shell_t *shell=ui_native_shell_create(&sc);if(!shell)return 1;
    CHECK(ui_native_shell_set_active(shell,1)==0);
    ui_command_shortcut_change_t swaps[]={{"a",'B',1},{"b",'A',1}};
    CHECK(ui_host_set_command_shortcuts(h,swaps,2)==0);
    HMENU menu=GetSubMenu(GetMenu(w),0);
    label(GetMenu(w),0,L"File(&F)");label(menu,0,L"Alpha\tCtrl+B");label(menu,1,L"Beta\tCtrl+A");
    CHECK(ui_host_dispatch_shortcut(h,'A',1,0) && ah==0 && bh==1);
    CHECK(ui_host_dispatch_shortcut(h,'B',1,0) && ah==1 && bh==1);
    swaps[0].key='A';CHECK(ui_host_set_command_shortcuts(h,swaps,1)==UI_STATUS_ALREADY_EXISTS);
    CHECK(menu==GetSubMenu(GetMenu(w),0));
    swaps[0].key=swaps[0].modifiers=0;CHECK(ui_host_set_command_shortcuts(h,swaps,1)==0);
    CHECK(!ui_host_dispatch_shortcut(h,'B',1,0));label(GetSubMenu(GetMenu(w),0),0,L"Alpha");
    ui_menu_contribution_item_t x=item("dynamic.x","First",30,0,&xh),y=item("dynamic.y","Other",40,0,&yh);
    x.menu.access_key='X';
    int zh=0;
    ui_menu_contribution_item_t initial[]={x,item("dynamic.z","Second export",35,0xbc,&zh)};
    CHECK(ui_host_replace_menu_contribution(h,"exports",initial,2)==0);
    menu=GetSubMenu(GetMenu(w),0);label(menu,3,L"Second export\tCtrl+,");
    SendMessageW(w,WM_MENUCOMMAND,3,(LPARAM)menu);CHECK(zh==1);
    UINT removed_id=GetMenuItemID(menu,3);
    CHECK(ui_host_replace_menu_contribution(h,"exports",&x,1)==0);
    CHECK(ui_native_shell_handle_message(shell,w,WM_COMMAND,removed_id,0,NULL)==UI_STATUS_NOT_FOUND);
    CHECK(!ui_host_dispatch_shortcut(h,0xbc,1,0) && zh==1);
    CHECK(ui_host_replace_menu_contribution(h,"other",&y,1)==0);
    menu=GetSubMenu(GetMenu(w),0);label(menu,2,L"First(&X)");label(menu,3,L"Other");
    SendMessageW(w,WM_MENUCOMMAND,2,(LPARAM)menu);CHECK(xh==1 && !yh);
    SendMessageW(w,WM_ENTERMENULOOP,0,0);
    CHECK(ui_host_replace_menu_contribution(h,"exports",NULL,0)==UI_STATUS_PENDING);
    CHECK(GetSubMenu(GetMenu(w),0)==menu);
    SendMessageW(w,WM_EXITMENULOOP,0,0);
    ui_menu_contribution_item_t bad[]={x,y};CHECK(ui_host_replace_menu_contribution(h,"exports",bad,2)==UI_STATUS_ALREADY_EXISTS);
    CHECK(GetSubMenu(GetMenu(w),0)==menu && GetMenuItemCount(menu)==4);
    swaps[0]=(ui_command_shortcut_change_t){"a",'P',1};
    swaps[1]=(ui_command_shortcut_change_t){"missing",'O',1};
    CHECK(ui_host_set_command_shortcuts(h,swaps,2)==UI_STATUS_NOT_FOUND);
    CHECK(!ui_host_dispatch_shortcut(h,'P',1,0));
    CHECK(ui_native_window_set_menu_layout(w,144,13,6)==0);
    CHECK(ui_native_window_set_menu_background(w,0xffffff)==0);
    x.menu.title="Renamed";x.menu.order=50;
    CHECK(ui_host_replace_menu_contribution(h,"exports",&x,1)==0);
    menu=GetSubMenu(GetMenu(w),0);label(menu,2,L"Other");label(menu,3,L"Renamed(&X)");
    MENUITEMINFOW mi={sizeof(mi)};mi.fMask=MIIM_FTYPE;
    CHECK(GetMenuItemInfoW(GetMenu(w),0,TRUE,&mi) && (mi.fType&MFT_OWNERDRAW));
    MENUINFO info={sizeof(info)};info.fMask=MIM_BACKGROUND;
    HIGHCONTRASTW hc={sizeof(hc)};
    CHECK(SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0));
    CHECK(GetMenuInfo(GetMenu(w),&info));
    if(hc.dwFlags&HCF_HIGHCONTRASTON){CHECK(info.hbrBack==NULL);}
    else{
        LOGBRUSH brush={0};
        CHECK(GetObjectW(info.hbrBack,sizeof(brush),&brush)==sizeof(brush) && brush.lbColor==RGB(255,255,255));
    }
    CHECK(ui_native_window_set_menu_layout(w,0,0,0)==0);
    CHECK(ui_native_shell_set_active(shell,0)==0);
    HWND second_parent=CreateWindowW(L"STATIC",L"",WS_CHILD,0,0,500,300,w,NULL,NULL,NULL);
    cfg.native_parent=second_parent;ui_host_t *second=ui_host_create(&cfg);if(!second)return 1;
    int second_hits=0;
    ui_menu_contribution_item_t other=item("b","Second application",10,'A',&second_hits);
    CHECK(ui_host_register_command(second,&other.command)==0 && ui_host_register_menu_item(second,&other.menu)==0);
    sc.native_parent=second_parent;sc.host=second;
    ui_native_shell_t *second_shell=ui_native_shell_create(&sc);if(!second_shell)return 1;
    CHECK(ui_native_shell_set_active(second_shell,1)==0);
    HMENU fallback=GetMenu(w);
    label(GetSubMenu(fallback,0),0,L"Second application");
    CHECK(ui_host_dispatch_shortcut(second,'A',1,0) && second_hits==1 && bh==1);
    CHECK(ui_host_replace_menu_contribution(h,"exports",NULL,0)==0);
    CHECK(GetMenu(w)==fallback && ui_native_shell_set_active(second_shell,0)==0);
    CHECK(ui_native_shell_set_active(shell,1)==0);
    menu=GetSubMenu(GetMenu(w),0);
    CHECK(GetMenuItemCount(menu)==3 && !ui_host_invoke(h,"dynamic.x","{}","test"));
    label(menu,2,L"Other");SendMessageW(w,WM_MENUCOMMAND,2,(LPARAM)menu);
    CHECK(xh==1 && yh==1 && ah==1 && bh==1);
    CHECK(ui_host_dispatch_shortcut(h,'A',1,0) && bh==2);
    ui_native_shell_destroy(second_shell);ui_host_destroy(second);
    ui_native_shell_destroy(shell);ui_host_destroy(h);DestroyWindow(w);
    printf("static=%d,%d dynamic=%d,%d failures=%d\n",ah,bh,xh,yh,failures);
    return failures!=0;
}
