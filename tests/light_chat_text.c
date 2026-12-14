#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "ui_framework/light_web.h"

static unsigned failures;
#define CHECK(x) do { if (!(x)) { ++failures; printf("chat text line%d: %s\n",__LINE__,#x); } } while (0)

static int text_height(const char *text,int width,uint32_t dpi)
{
    wchar_t wide[2048];RECT rect={0,0,MulDiv(width,(int)dpi,96),0};
    HDC dc=CreateCompatibleDC(NULL);HFONT font=CreateFontW(-MulDiv(15,(int)dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    CHECK(MultiByteToWideChar(CP_UTF8,0,text,-1,wide,2048)>0);
    HGDIOBJ old=SelectObject(dc,font);
    CHECK(DrawTextW(dc,wide,-1,&rect,DT_CALCRECT|DT_NOPREFIX|DT_WORDBREAK)>0);
    SelectObject(dc,old);DeleteObject(font);DeleteDC(dc);
    return (rect.bottom*96+(int)dpi-1)/(int)dpi;
}

int main(void)
{
    const char *words="当前值为 10，版本为 r1。This is a wrapped reply with a long English sentence.\n第二行仍需完整显示，正文不能被固定高度截断。";
    char page[4096];ui_host_config_t hc={0};ui_light_web_config_t bc={0};
    CHECK(ui_framework_initialize()==UI_STATUS_OK);
    HWND root=CreateWindowW(L"STATIC",L"Wrapped chat text",WS_OVERLAPPEDWINDOW,-16000,-16000,800,600,NULL,NULL,NULL,NULL);
    hc.size=sizeof(hc);hc.api_version=UI_FRAMEWORK_API_VERSION;hc.native_parent=root;
    ui_host_t *host=ui_host_create(&hc);bc.size=sizeof(bc);bc.parent_hwnd=root;
    ui_web_backend_t *backend=ui_light_web_backend_create(&bc);ui_web_view_t *view=ui_web_view_create(host,backend);
    CHECK(view);if(!view)return 1;
    snprintf(page,sizeof(page),"<style>body,div{display:flex;flex-direction:column;gap:12px}"
        "body{margin:0;width:100%%;height:100%%}span{font-family:'Microsoft YaHei UI';font-size:15px;line-height:25px;white-space:pre-wrap}"
        "#scroll{flex:1;overflow-y:auto;padding:12px}#fixed{height:24px}</style><body><div id='scroll'><div><span id='text'>%s</span>"
        "<span id='following'>following</span></div><span id='fixed'>fixed height</span></div><input id='draft' value='unchanged draft'></body><script>ui.onmessage=function(m){document.getElementById('text').textContent=m.text;}</script>",words);
    CHECK(ui_web_view_load_html(view,page)==UI_STATUS_OK);
    for(unsigned dpi=96;dpi<=192;dpi+=48)for(int pass=0;pass<3;++pass){
        int width=pass==1?200:680;ui_element_presentation_t text={0},following={0},fixed={0},draft={0};
        text.size=following.size=fixed.size=draft.size=sizeof(text);
        CHECK(ui_web_view_resize(view,width,500,dpi)==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"text",&text)==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"following",&following)==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"fixed",&fixed)==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"draft",&draft)==UI_STATUS_OK);
        CHECK(!strcmp(text.text_utf8,words));
        CHECK(text.rect.height>=text_height(words,text.rect.width,dpi));
        CHECK(following.rect.y>=text.rect.y+text.rect.height+12);
        CHECK(fixed.rect.height==24);
        CHECK(!strcmp(draft.text_utf8,"unchanged draft"));
        printf("width=%d dpi=%u text=%dx%d next=%d\n",width,dpi,text.rect.width,text.rect.height,following.rect.y);
    }
    {
        ui_element_presentation_t before={0},after={0},stable={0};ui_input_event_t wheel={0};
        before.size=after.size=stable.size=sizeof(before);
        CHECK(ui_web_view_resize(view,200,220,96)==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"following",&before)==UI_STATUS_OK);
        wheel.size=sizeof(wheel);wheel.kind=UI_INPUT_WHEEL;wheel.x=190;wheel.y=40;wheel.wheel_delta=-120;
        CHECK(ui_web_view_dispatch_input(view,&wheel)==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"following",&after)==UI_STATUS_OK);
        CHECK(after.rect.y<before.rect.y);
        CHECK(ui_web_view_resize(view,200,220,96)==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"following",&stable)==UI_STATUS_OK);
        CHECK(stable.rect.y==after.rect.y);
    }
    {
        ui_element_presentation_t changed={0};changed.size=sizeof(changed);
        CHECK(ui_web_view_post_json(view,"{\"text\":\"short replacement\"}")==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"text",&changed)==UI_STATUS_OK);
        CHECK(!strcmp(changed.text_utf8,"short replacement"));
        CHECK(changed.rect.height==text_height("short replacement",changed.rect.width,96));
    }
    ui_web_view_destroy(view);ui_light_web_backend_destroy(backend);ui_host_destroy(host);DestroyWindow(root);
    printf("wrapped chat text failures=%u\n",failures);return failures?1:0;
}
