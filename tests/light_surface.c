#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_framework/light_web.h"

static int failures;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static unsigned capture(ui_web_view_t *view, ui_pixel_buffer_t *p, unsigned dpi)
{
    CHECK(ui_web_view_capture_rgba(view,112,72,dpi,p)==UI_STATUS_OK);
    size_t at=(size_t)MulDiv(32,(int)dpi,96)*p->stride+4*MulDiv(35,(int)dpi,96);
    return p->pixels[at];
}

int main(void)
{
    const char *html="<style>body{margin:0;background:#ffffff}"
        "button{position:absolute;left:12px;top:12px;width:60px;height:40px;padding:0;border:0;border-radius:16px;background:#202020}"
        "button:hover{background:#c0c0c0}.dark{background:#101010}.dark button{color:#ffffff;background:#303030}.still{transition:none}"
        "@media (prefers-reduced-motion: no-preference){button{transition:background-color 120ms ease-out}}"
        ".still.hot{background:#404040}.still.hot:disabled{background:#505050}"
        "@media (min-width:110px){#alternate.hot{background:#606060}}"
        "#ring{position:absolute;left:74px;top:12px;width:32px;height:40px;border:2px solid #202020;border-radius:12px}"
        "</style><button id='button'></button><div id='ring'></div>"
        "<span id='proof' style='display:none;position:absolute;top:52px;width:90px;height:20px'></span>"
        "<script>ui.onmessage=function(m){"
        "if(m.proof){var p=document.getElementById('proof');p.textContent=m.proof;"
        "if(m.show)p.style.display='flex';if(m.hide)p.style.display='none';return}"
        "if(m.key){var b=document.getElementById('button')||document.getElementById('alternate');"
        "b.className=m.hot?'still hot':'still';b.id=m.key;b.disabled=!!m.off;return}"
        "if(m.mode)document.body.className=m.mode==='dark'?'dark':'';else document.getElementById('button').className='still'}</script>";
    CHECK(ui_framework_initialize()==UI_STATUS_OK);
    HWND root=CreateWindowW(L"STATIC",L"Surface test",WS_POPUP,-16000,-16000,320,200,NULL,NULL,GetModuleHandleW(NULL),NULL);
    ui_host_config_t hc={0}; hc.size=sizeof(hc); hc.api_version=UI_FRAMEWORK_API_VERSION; hc.native_parent=root;
    ui_host_t *host=ui_host_create(&hc);
    ui_light_web_config_t bc={0}; bc.size=sizeof(bc); bc.parent_hwnd=root;
    ui_web_backend_t *backend=ui_light_web_backend_create(&bc);
    ui_web_view_t *view=ui_web_view_create(host,backend);
    if (!view) return 1;
    CHECK(ui_web_view_load_html(view,html)==UI_STATUS_OK);
    HWND child=(HWND)ui_web_view_native_handle(view);
    CHECK(child&&ui_web_view_resize(view,112,72,96)==UI_STATUS_OK);
    if(child){
        ui_element_presentation_t proof={0};proof.size=sizeof(proof);
        ShowWindow(root,SW_SHOWNOACTIVATE);
        CHECK(ValidateRect(child,NULL)&&!GetUpdateRect(child,NULL,FALSE));
        CHECK(ui_web_view_post_json(view,"{\"proof\":\"first\"}")==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"proof",&proof)==UI_STATUS_OK&&!proof.visible&&!strcmp(proof.text_utf8,"first"));
        CHECK(!GetUpdateRect(child,NULL,FALSE));
        CHECK(ui_web_view_post_json(view,"{\"proof\":\"second\",\"show\":true}")==UI_STATUS_OK);
        CHECK(GetUpdateRect(child,NULL,FALSE));
        CHECK(ui_web_view_get_presentation(view,"proof",&proof)==UI_STATUS_OK&&proof.visible&&!strcmp(proof.text_utf8,"second"));
        CHECK(ui_web_view_post_json(view,"{\"proof\":\"third\",\"hide\":true}")==UI_STATUS_OK);
        CHECK(ui_web_view_get_presentation(view,"proof",&proof)==UI_STATUS_OK&&!proof.visible&&!strcmp(proof.text_utf8,"third"));
        ShowWindow(root,SW_HIDE);
    }
    BOOL motion=FALSE;
    HIGHCONTRASTW hc_mode={0}; hc_mode.cbSize=sizeof(hc_mode);
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0);
    if(!SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc_mode),&hc_mode,0)||
        (hc_mode.dwFlags&HCF_HIGHCONTRASTON))motion=FALSE;
    for (unsigned dpi=96;dpi<=192;dpi+=48) {
        ui_pixel_buffer_t p={0}; p.size=sizeof(p);
        CHECK(ui_web_view_capture_rgba(view,112,72,dpi,&p)==UI_STATUS_OK);
        p.capacity=p.stride*p.height; p.pixels=malloc(p.capacity);
        if (!p.pixels) return 2;
        CHECK(capture(view,&p,dpi)==32);
        CHECK(p.pixels[(p.height/2)*p.stride+4*(p.width-1)]==255);
        CHECK(p.pixels[(p.height-1)*p.stride+4*(p.width-1)]==255);
        unsigned shades[256]={0},levels=0;
        int start=MulDiv(12,dpi,96),end=MulDiv(28,dpi,96);
        for (int y=start;y<end;++y) for(int x=start;x<end;++x) {
            unsigned v=p.pixels[(size_t)y*p.stride+4*x];
            if(v>32 && v<255 && !shades[v]++) ++levels;
        }
        CHECK(levels>=4);
        CHECK(p.pixels[(size_t)MulDiv(32,dpi,96)*p.stride+4*MulDiv(90,dpi,96)]==255);
        CHECK(p.pixels[(size_t)MulDiv(32,dpi,96)*p.stride+4*MulDiv(75,dpi,96)]==32);
        printf("dpi=%u intermediate corner shades=%u\n",dpi,levels);
        if (dpi==96) {
            ui_input_event_t e={0}; e.size=sizeof(e); e.kind=UI_INPUT_POINTER_MOVE; e.x=35; e.y=32;
            CHECK(ui_web_view_dispatch_input(view,&e)==UI_STATUS_OK);
            unsigned middle=0,value=capture(view,&p,dpi),previous=value;
            ULONGLONG deadline=GetTickCount64()+500;
            while(value<192 && GetTickCount64()<deadline){
                if(value>32) middle=1;
                Sleep(3); value=capture(view,&p,dpi); CHECK(value>=previous); previous=value;
            }
            CHECK(value==192); CHECK(motion ? middle : !middle);
            CHECK(ui_web_view_post_json(view,"{\"mode\":\"dark\"}")==UI_STATUS_OK);
            CHECK(capture(view,&p,dpi)==48);
            CHECK(p.pixels[(p.height-1)*p.stride+4*(p.width-1)]==16);
            CHECK(ui_web_view_post_json(view,"{\"mode\":\"light\"}")==UI_STATUS_OK);
            CHECK(capture(view,&p,dpi)==192);
            CHECK(ui_web_view_post_json(view,"{}")==UI_STATUS_OK);
            e.x=2; e.y=2; CHECK(ui_web_view_dispatch_input(view,&e)==UI_STATUS_OK);
            CHECK(capture(view,&p,dpi)==32);
            /* CSS filtering must track identifier, class, pseudo state and viewport separately. */
            CHECK(ui_web_view_post_json(view,"{\"key\":\"button\",\"hot\":1}")==UI_STATUS_OK);
            CHECK(capture(view,&p,dpi)==64);
            CHECK(ui_web_view_post_json(view,"{\"key\":\"button\",\"hot\":1,\"off\":true}")==UI_STATUS_OK);
            CHECK(capture(view,&p,dpi)==80);
            CHECK(ui_web_view_post_json(view,"{\"key\":\"alternate\",\"hot\":1}")==UI_STATUS_OK);
            CHECK(capture(view,&p,dpi)==96);
            CHECK(ui_web_view_capture_rgba(view,100,72,dpi,&p)==UI_STATUS_OK);
            CHECK(p.pixels[32*p.stride+4*35]==64);
            CHECK(capture(view,&p,dpi)==96);
            CHECK(ui_web_view_post_json(view,"{\"key\":\"button\"}")==UI_STATUS_OK);
            CHECK(capture(view,&p,dpi)==32);
            printf("hover intermediate=%u final=%u system motion=%d\n",middle,value,(int)motion);
        }
        free(p.pixels);
    }
    ui_web_view_destroy(view); ui_light_web_backend_destroy(backend); ui_host_destroy(host);
    DestroyWindow(root);
    return failures?1:0;
}
