/* Real light rendering: explicit zero padding must leave the whole icon visible. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "ui_framework/ui.h"
#include "ui_framework/light_web.h"
static unsigned text_pixels(const ui_pixel_buffer_t *pixels,const ui_rect_t *rect,uint32_t dpi)
{
 unsigned count=0;int x0=MulDiv(rect->x+9,(int)dpi,96),x1=MulDiv(rect->x+rect->width-9,(int)dpi,96);
 int y0=MulDiv(rect->y+5,(int)dpi,96),y1=MulDiv(rect->y+rect->height-5,(int)dpi,96);
 for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){const unsigned char *s=pixels->pixels+(size_t)y*pixels->stride+(size_t)x*4;if(s[0]<180&&s[1]<180&&s[2]<180)++count;}
 return count;
}
/* Compare a repeatedly updated node with a newly created node. This catches
 * stale text/font metrics without inspecting any private cache flag. */
static int changed_text_widths(ui_web_view_t *view)
{
 const char *html="<style>body{margin:0}button{position:absolute;left:0px;height:40px}</style>"
  "<button id='cached'>Seed</button><input id='draft' value='untouched'>"
  "<script>var cached=document.getElementById('cached');"
  "ui.onmessage=function(d){if(d.rebuild){cached.remove();cached=document.createElement('button');cached.id='cached';document.body.appendChild(cached);}"
  "cached.textContent=d.text;cached.style.cssText=d.style;"
  "var old=document.getElementById('fresh');if(old)old.remove();var fresh=document.createElement('button');fresh.id='fresh';"
  "fresh.textContent=d.text;fresh.style.cssText=d.style;document.body.appendChild(fresh);};</script>";
 const char *cases[]={
  "{\"text\":\"Submit\",\"style\":\"font-family:Segoe UI;font-size:13px;padding:4px 8px;border:1px solid #000000;\"}",
  "{\"text\":\"Submit\",\"style\":\"font-family:Segoe UI;font-size:13px;padding:4px 8px;border:1px solid #000000;\"}",
  "{\"text\":\"Wider text 0123456789\",\"style\":\"font-family:Segoe UI;font-size:13px;padding:4px 8px;border:1px solid #000000;\"}",
  "{\"text\":\"I\",\"style\":\"font-family:Segoe UI;font-size:13px;padding:4px 8px;border:1px solid #000000;\"}",
  "{\"text\":\"中文与Latin\",\"style\":\"font-family:Microsoft YaHei UI;font-size:18px;font-weight:bold;padding:0;border:0;\"}",
  "{\"text\":\"中文与Latin\",\"style\":\"font-family:Consolas;font-size:27px;font-style:italic;padding:0;border:0;\"}",
  "{\"text\":\"中文与Latin\",\"style\":\"font-family:Consolas;font-size:27px;font-style:italic;padding:3px 17px;border:2px solid #000000;\"}",
  "{\"text\":\"Hidden changed text\",\"style\":\"display:none;font-size:22px;padding:0;\"}",
  "{\"text\":\"Hidden changed text\",\"style\":\"display:block;font-size:22px;padding:0;\"}",
  "{\"text\":\"\",\"style\":\"font-size:13px;padding:0;\"}",
  "{\"text\":\"Reused node\",\"style\":\"font-size:19px;padding:0;\",\"rebuild\":true}"
 };
 int ok=1,count=0;
 for(unsigned document=0;document<2;++document){
  if(ui_web_view_load_html(view,html)!=UI_STATUS_OK)return 0;
  for(uint32_t dpi=96;dpi<=192;dpi+=24){
   if(ui_web_view_resize(view,480,180,dpi)!=UI_STATUS_OK)return 0;
   for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i){
    ui_element_presentation_t a={0},b={0},draft={0};a.size=sizeof(a);b.size=sizeof(b);draft.size=sizeof(draft);
    if(ui_web_view_post_json(view,cases[i])!=UI_STATUS_OK)return 0;
    int equal=ui_web_view_get_presentation(view,"cached",&a)==UI_STATUS_OK&&ui_web_view_get_presentation(view,"fresh",&b)==UI_STATUS_OK;
    equal=equal&&a.visible==(i!=7)&&a.visible==b.visible&&a.rect.width==b.rect.width&&a.rect.height==b.rect.height&&!strcmp(a.text_utf8,b.text_utf8);
    equal=equal&&ui_web_view_get_presentation(view,"draft",&draft)==UI_STATUS_OK&&draft.text_utf8&&!strcmp(draft.text_utf8,"untouched");
    if(!equal)printf("Text metric mismatch document%u dpi%u case%u cached%d fresh%d\n",document,dpi,i,a.rect.width,b.rect.width);
    ok=ok&&equal;++count;
   }
  }
 }
 printf("Changed text/font/DPI, fresh node and reload comparisons: %d %s\n",count,ok?"PASS":"FAIL");return ok;
}
static int form_icon_controls(ui_web_view_t *v,int dpi,int dark,int chevron)
{
 char html[2048];
 const char *fg=dark?"#e49965":"#2475a6",*bg=dark?"#202020":"#ffffff";
 snprintf(html,sizeof(html),"<style>body{margin:0;background:%s}div{color:%s;font-size:12px}"
     "button,input{height:26px;width:104px;padding:0;border:0;background:%s}</style>"
     "<div><button id='pick' onclick='p.value=String(++hits)'><span id='icon' class='%s' style='width:%dpx;height:%dpx'></span></button>"
     "<button id='label'>Browse</button><input id='path' style='font-size:13px' placeholder='Folder'></div>"
     "<script>var hits=0,p=document.getElementById('path'),b=document.getElementById('label');"
     "ui.onmessage=function(d){if(d.reference){p.value='Folder';b.style.fontSize='12px';b.style.color='%s'}"
     "else if(d.disable){document.getElementById('pick').disabled=true;}"
     "else{p.value='';p.placeholder=d.hint||'';}};</script>",bg,fg,bg,
     chevron?"ui-chevron-down":"ui-folder-open",chevron?12:16,chevron?17:16,fg);
 if(ui_web_view_resize(v,160,120,dpi)!=UI_STATUS_OK || ui_web_view_load_html(v,html)!=UI_STATUS_OK)return 0;
 ui_pixel_buffer_t p={0};p.size=sizeof(p);
 if(ui_web_view_capture_rgba(v,160,120,dpi,&p)!=UI_STATUS_OK)return 0;
 p.capacity=p.stride*p.height;p.pixels=malloc(p.capacity);
 unsigned char *first=malloc(p.capacity);
 int ok=p.pixels && first && ui_web_view_capture_rgba(v,160,120,dpi,&p)==UI_STATUS_OK;
 ui_rect_t r={0};ok=ok && ui_web_view_get_element_rect(v,"icon",&r)==UI_STATUS_OK;
 int ink=0,edge=0,paper=0;
 if(ok){
  int x0=MulDiv(r.x,dpi,96),y0=MulDiv(r.y,dpi,96);
  int w=MulDiv(r.width,dpi,96),h=MulDiv(r.height,dpi,96);
  int left=w,right=-1,top=h,bottom=-1,upper=0,lower=0;
  ok=r.width==(chevron?12:16) && r.height==(chevron?17:16) && x0>=0 && y0>=0 && x0+w<=p.width && y0+h<=p.height;
  for(int y=y0;ok && y<y0+h;++y)for(int x=x0;x<x0+w;++x){
   const unsigned char *s=p.pixels+y*p.stride+4*x;
   if(s[0]==(dark?0xe4:0x24) && s[1]==(dark?0x99:0x75) && s[2]==(dark?0x65:0xa6))++ink;
   else if(s[0]==(dark?32:255) && s[0]==s[1] && s[1]==s[2])++paper;
   else ++edge;
   if(chevron && (dark?s[0]>=(32+0xe4)/2:s[0]<=(255+0x24)/2)){
    int ix=x-x0,iy=y-y0;
    left=min(left,ix);right=max(right,ix);top=min(top,iy);bottom=max(bottom,iy);
    if(2*abs(2*ix+1-w)>=w){if(2*iy+1<h)++upper;else ++lower;}
   }
  }
  memcpy(first,p.pixels,p.capacity);ok=ok && ink>2 && edge>6 && paper>w*h/3;
  if(chevron){
   printf("Chevron 50%% coverage bounds (%d,%d)-(%d,%d) in %dx%d\n",left,top,right,bottom,w,h);
   ok=ok && abs(right-left+1-MulDiv(9,dpi,96))<=1 && abs(bottom-top+1-MulDiv(6,dpi,96))<=1 &&
      abs(left+right+1-w)<=1 && abs(top+bottom+1-h)<=1 && upper>0 && lower==0;
  }
 }
 ok=ok && ui_web_view_post_json(v,"{\"reference\":true}")==UI_STATUS_OK &&
    ui_web_view_capture_rgba(v,160,120,dpi,&p)==UI_STATUS_OK && !memcmp(first,p.pixels,p.capacity);
 ok=ok && ui_web_view_post_json(v,"{}")==UI_STATUS_OK &&
    ui_web_view_capture_rgba(v,160,120,dpi,&p)==UI_STATUS_OK && memcmp(first,p.pixels,p.capacity)!=0;
 ok=ok && ui_web_view_post_json(v,"{\"hint\":\"Folder\"}")==UI_STATUS_OK &&
    ui_web_view_capture_rgba(v,160,120,dpi,&p)==UI_STATUS_OK && !memcmp(first,p.pixels,p.capacity);
 ui_input_event_t event={0};event.size=sizeof(event);event.kind=UI_INPUT_KEY_DOWN;event.key_code=VK_TAB;
 ui_element_presentation_t state={0};state.size=sizeof(state);
 ok=ok && ui_web_view_dispatch_input(v,&event)==UI_STATUS_OK &&
    ui_web_view_get_presentation(v,"pick",&state)==UI_STATUS_OK && state.focused;
 event.key_code=VK_RETURN;ok=ok && ui_web_view_dispatch_input(v,&event)==UI_STATUS_OK;
 event.x=r.x+6;event.y=r.y+6;event.pointer_button=1;
 for(int disabled=0;disabled<=1;++disabled){
  if(disabled)ok=ok && ui_web_view_post_json(v,"{\"disable\":true}")==UI_STATUS_OK;
  event.kind=UI_INPUT_POINTER_DOWN;ok=ok && ui_web_view_dispatch_input(v,&event)==UI_STATUS_OK;
  event.kind=UI_INPUT_POINTER_UP;ok=ok && ui_web_view_dispatch_input(v,&event)==UI_STATUS_OK;
  ok=ok && ui_web_view_get_presentation(v,"path",&state)==UI_STATUS_OK && !strcmp(state.text_utf8,"2");
 }
 printf("%s and form dpi=%d dark=%d solid=%d blended=%d clear=%d %s\n",chevron?"Chevron":"Folder",dpi,dark,ink,edge,paper,ok?"PASS":"FAIL");
 free(first);free(p.pixels);return ok;
}

static unsigned sample_rgb(const ui_pixel_buffer_t *p,int x,int y,int dpi)
{
 const unsigned char *s=p->pixels+MulDiv(y,dpi,96)*p->stride+MulDiv(x,dpi,96)*4;
 return ((unsigned)s[0]<<16)|((unsigned)s[1]<<8)|s[2];
}

static int transparent_button(ui_web_view_t *view,int dpi)
{
 const char *html="<style>body{margin:0;background:#fff}#under{position:absolute;left:40px;top:0;width:40px;height:40px;background:#eee}"
    "button{position:absolute;left:4px;top:4px;width:72px;height:32px}.solid{background-color:#345678}"
    ".clear{background-color:transparent}button:focus-visible{outline:2px solid #cc0011;outline-offset:0px}</style>"
    "<div id='under'></div><button id='b' onclick='b.textContent=String(++hits)'>Link</button>"
    "<script>var hits=0,b=document.getElementById('b');ui.onmessage=function(d){b.className=d.cls||'';"
    "b.style.background=d.bg||'';b.style.border=d.border||'';b.style.borderRadius=d.radius||'';b.disabled=!!d.off;};</script>";
 const struct {const char *json;unsigned left,right;} cases[]={
    {"{}",0x3968a8,0x3968a8},
    {"{\"cls\":\"solid\"}",0x345678,0x345678},
    {"{\"cls\":\"solid\",\"bg\":\"transparent\"}",0xffffff,0xeeeeee},
    {"{\"cls\":\"clear\",\"border\":\"2px solid #884422\"}",0xffffff,0xeeeeee},
    {"{\"bg\":\"transparent\",\"border\":\"2px solid #884422\",\"radius\":\"5px\",\"off\":true}",0xffffff,0xeeeeee},
    {"{\"cls\":\"clear\",\"bg\":\"#123456\"}",0x123456,0x123456},
    {"{}",0x3968a8,0x3968a8}
 };
 if(ui_web_view_resize(view,80,40,dpi)!=UI_STATUS_OK || ui_web_view_load_html(view,html)!=UI_STATUS_OK)return 0;
 ui_pixel_buffer_t p={0};p.size=sizeof(p);
 if(ui_web_view_capture_rgba(view,80,40,dpi,&p)!=UI_STATUS_OK)return 0;
 p.capacity=p.stride*p.height;p.pixels=malloc(p.capacity);if(!p.pixels)return 0;
 int ok=1;
 for(size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i){
  if(ui_web_view_post_json(view,cases[i].json)!=UI_STATUS_OK){ok=0;break;}
  if(i==2){
   ui_input_event_t key={0};key.size=sizeof(key);key.kind=UI_INPUT_KEY_DOWN;key.key_code=VK_TAB;
   ui_element_presentation_t button={0};button.size=sizeof(button);
   if(ui_web_view_dispatch_input(view,&key)!=UI_STATUS_OK ||
      ui_web_view_get_presentation(view,"b",&button)!=UI_STATUS_OK || !button.focused)ok=0;
   key.key_code=VK_RETURN;
   if(ui_web_view_dispatch_input(view,&key)!=UI_STATUS_OK ||
      ui_web_view_get_presentation(view,"b",&button)!=UI_STATUS_OK || strcmp(button.text_utf8,"1"))ok=0;
  }
  if(i==4){
   ui_input_event_t click={0};click.size=sizeof(click);click.x=65;click.y=10;click.pointer_button=1;
   click.kind=UI_INPUT_POINTER_DOWN;if(ui_web_view_dispatch_input(view,&click)!=UI_STATUS_OK)ok=0;
   click.kind=UI_INPUT_POINTER_UP;if(ui_web_view_dispatch_input(view,&click)!=UI_STATUS_OK)ok=0;
   ui_element_presentation_t button={0};button.size=sizeof(button);
   if(ui_web_view_get_presentation(view,"b",&button)!=UI_STATUS_OK || button.enabled || strcmp(button.text_utf8,"1"))ok=0;
  }
  if(ui_web_view_capture_rgba(view,80,40,dpi,&p)!=UI_STATUS_OK){ok=0;break;}
  unsigned left=sample_rgb(&p,10,10,dpi),right=sample_rgb(&p,65,10,dpi);
  printf("Button dpi=%d case=%zu left=%06x right=%06x\n",dpi,i,left,right);
  if(left!=cases[i].left || right!=cases[i].right)ok=0;
  if(i==2 && sample_rgb(&p,60,4,dpi)!=0xcc0011)ok=0;
  if(i==4 && sample_rgb(&p,60,4,dpi)!=0x884422)ok=0;
 }
 free(p.pixels);return ok;
}

static int action_icons(ui_web_view_t *v,int dpi,int dark)
{
 char html[1024];
 sprintf_s(html,sizeof(html),
  "<style>button{position:absolute;top:0;left:0;width:92px;height:32px;padding:0 4px 0 26px;"
  "border:0;color:%s;background:%s}</style>"
  "<button class='ui-attach' id='a' onclick='document.getElementById(\"a\").textContent=\"OK\"'>File</button>"
  "<button class='ui-arrow-up' style='top:32px'>Send</button>"
  "<button class='ui-stop' style='top:64px'>Stop</button>"
  "<button class='ui-copy' style='top:96px'>Copy</button>",
  dark?"#fff":"#000",dark?"#000":"#fff");
 if(ui_web_view_resize(v,92,128,dpi)||ui_web_view_load_html(v,html))return 0;
 ui_pixel_buffer_t p={0};p.size=sizeof(p);
 if(ui_web_view_capture_rgba(v,92,128,dpi,&p))return 0;
 p.capacity=p.stride*p.height;p.pixels=malloc(p.capacity);if(!p.pixels)return 0;
 int ok=ui_web_view_capture_rgba(v,92,128,dpi,&p)==UI_STATUS_OK;
 for(int i=0;ok&&i<4;++i){
  unsigned solid=0,edge=0;
  for(int y=MulDiv(i*32+8,dpi,96);y<MulDiv(i*32+24,dpi,96);++y)
   for(int x=MulDiv(5,dpi,96);x<MulDiv(21,dpi,96);++x){
    unsigned c=p.pixels[y*p.stride+x*4];if(!dark)c=255-c;
    if(c>=200)++solid;else if(c>10)++edge;
   }
  printf("Action icon %d dpi=%d dark=%d solid=%u edge=%u\n",i,dpi,dark,solid,edge);
  ok=solid>=5&&edge>=5&&sample_rgb(&p,23,i*32+16,dpi)==(dark?0u:0xffffffu);
 }
 free(p.pixels);
 ui_input_event_t click={0};click.size=sizeof(click);click.x=13;click.y=16;click.pointer_button=1;
 click.kind=UI_INPUT_POINTER_DOWN;if(ui_web_view_dispatch_input(v,&click))return 0;
 click.kind=UI_INPUT_POINTER_UP;if(ui_web_view_dispatch_input(v,&click))return 0;
 ui_element_presentation_t a={0};a.size=sizeof(a);
 if(ui_web_view_get_presentation(v,"a",&a))return 0;
 printf("Action click dpi=%d dark=%d text=%s pixels=%d\n",dpi,dark,a.text_utf8,ok);
 return ok&&!strcmp(a.text_utf8,"OK");
}

int main(void)
{
 ui_host_config_t hc={0};ui_light_web_config_t bc={0};ui_pixel_buffer_t p={0};unsigned count=0;int left=20,right=-1;
 if(ui_framework_initialize()!=UI_STATUS_OK)return 1;
 hc.size=sizeof(hc);hc.api_version=UI_FRAMEWORK_API_VERSION;bc.size=sizeof(bc);p.size=sizeof(p);
 ui_host_t *h=ui_host_create(&hc);ui_web_backend_t *b=ui_light_web_backend_create(&bc);ui_web_view_t *v=ui_web_view_create(h,b);
 if(v)(void)ui_web_view_resize(v,40,40,96);
 ui_status_t load=v?ui_web_view_load_html(v,"<!doctype html><html><head><style>body{margin:0;width:40px;height:40px;background:#ffffff}button{width:20px;height:20px;flex:0;padding:0;border:0;background:#ffffff;color:#000000;font-family:Segoe MDL2 Assets;font-size:12px;text-align:center}</style></head><body><button id='icon'>&#xE70D;</button><div style='height:1px'></div></body></html>"):UI_STATUS_PLATFORM_ERROR;int ok=load==UI_STATUS_OK;printf("load=%d host=%p view=%p\n",load,(void*)h,(void*)v);
 if(ok){ui_status_t s=ui_web_view_capture_rgba(v,40,40,96,&p);printf("capture=%d dimensions=%dx%d\n",s,p.width,p.height);ok=s==UI_STATUS_OK;}
 if(ok){p.capacity=p.stride*p.height;p.pixels=malloc(p.capacity);ok=p.pixels&&ui_web_view_capture_rgba(v,40,40,96,&p)==UI_STATUS_OK;}
 ui_element_presentation_t box={0};box.size=sizeof(box);ui_status_t ps=ui_web_view_get_presentation(v,"icon",&box);printf("presentation=%d visible=%d rect=%d,%d,%d,%d text=%s\n",ps,box.visible,box.rect.x,box.rect.y,box.rect.width,box.rect.height,box.text_utf8);
 if(ok)for(int y=2;y<38;++y)for(int x=2;x<18;++x){unsigned char *s=p.pixels+y*p.stride+x*4;if((299u*s[0]+587u*s[1]+114u*s[2])<210000u){++count;if(x<left)left=x;if(x>right)right=x;}}
 ok=ok&&right-left>=6&&count>=10;printf("Explicit zero-padding icon: dark=%u extent=%d..%d %s\n",count,left,right,ok?"PASS":"FAIL");
 free(p.pixels);p.pixels=NULL;
 for(uint32_t dpi=96;dpi<=192;dpi+=48){
  int previous_ok=ok;ok=1;
  ui_rect_t automatic={0},reference={0};unsigned actual=0,complete=0;
  ok=ok&&ui_web_view_resize(v,160,80,dpi)==UI_STATUS_OK;
  ok=ok&&ui_web_view_load_html(v,"<style>body{margin:0;background:#ffffff}button{position:absolute;left:0px;height:28px;padding:4px 8px;border:1px solid #000000;background:#ffffff;color:#000000;font-family:Segoe UI;font-size:13px;text-align:center}#auto{top:0px}#reference{top:40px;width:120px}</style><button id='auto'>Submit</button><button id='reference'>Submit</button>")==UI_STATUS_OK;
  p.stride=0;p.capacity=0;ok=ok&&ui_web_view_capture_rgba(v,160,80,dpi,&p)==UI_STATUS_OK;p.capacity=p.stride*p.height;p.pixels=malloc(p.capacity);
  ok=ok&&p.pixels&&ui_web_view_capture_rgba(v,160,80,dpi,&p)==UI_STATUS_OK;
  ok=ok&&ui_web_view_get_element_rect(v,"auto",&automatic)==UI_STATUS_OK&&ui_web_view_get_element_rect(v,"reference",&reference)==UI_STATUS_OK;
  if(p.pixels){actual=text_pixels(&p,&automatic,dpi);complete=text_pixels(&p,&reference,dpi);}
  printf("Auto text dpi%u logicalWidth%d dark%u reference%u\n",dpi,automatic.width,actual,complete);ok=ok&&complete>20&&actual*10>=complete*9;
  free(p.pixels);p.pixels=NULL;
  ok=ok&&previous_ok;
 }
 ok=changed_text_widths(v)&&ok;
 const int scales[]={96,120,144,192};
 for(size_t i=0;i<4;++i)for(int dark=0;dark<=1;++dark)ok=action_icons(v,scales[i],dark)&&ok;
 for(int dpi=96;dpi<=144;dpi+=48)for(int dark=0;dark<=1;++dark)
  for(int chevron=0;chevron<=1;++chevron)ok=form_icon_controls(v,dpi,dark,chevron)&&ok;
 for(int dpi=96;dpi<=144;dpi+=48)ok=transparent_button(v,dpi)&&ok;
 ui_web_view_destroy(v);ui_light_web_backend_destroy(b);ui_host_destroy(h);return ok?0:1;
}
