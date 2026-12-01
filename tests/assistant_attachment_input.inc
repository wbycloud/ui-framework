/* This case creates a private window station before the host creates any HWND.
 * Clipboard tests may only write to that station. */
static int attachment_private_station(void)
{
    HWINSTA station=CreateWindowStationW(NULL,0,WINSTA_ALL_ACCESS,NULL);
    USEROBJECTFLAGS flags={0};DWORD used=0;
    if(!station||!GetUserObjectInformationW(station,UOI_FLAGS,&flags,sizeof(flags),&used)||
       (flags.dwFlags&WSF_VISIBLE)||!SetProcessWindowStation(station)){
        fprintf(stderr,"Noninteractive window station unavailable: %lu\n",GetLastError());return 0;
    }
    HDESK desktop=CreateDesktopW(L"Input",NULL,NULL,0,DESKTOP_CREATEWINDOW|DESKTOP_READOBJECTS|DESKTOP_WRITEOBJECTS,NULL);
    if(!desktop||!SetThreadDesktop(desktop)){fprintf(stderr,"Private desktop: %lu\n",GetLastError());return 0;}return 1;
}

static void input_test_paste_shortcut(host_window_t *s)
{
    BYTE original[256],keys[256];
    CHECK(GetKeyboardState(original));memcpy(keys,original,sizeof(keys));
    keys[VK_CONTROL]=0x80;CHECK(SetKeyboardState(keys));
    SendMessageW(s->web_hwnd,WM_KEYDOWN,'V',0);
    CHECK(SetKeyboardState(original));pump(s);
}

static int test_clipboard(host_window_t *s,UINT format,const void *bytes,size_t n)
{
    HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,n);
    if(!data)return 0;
    void *p=GlobalLock(data);if(!p){GlobalFree(data);return 0;}
    memcpy(p,bytes,n);GlobalUnlock(data);
    int ok=OpenClipboard(s->web_hwnd);
    if(ok&&CountClipboardFormats()&&GetClipboardOwner()!=s->web_hwnd){CloseClipboard();GlobalFree(data);return 0;}
    if(ok){ok=EmptyClipboard()&&SetClipboardData(format,data)!=NULL;CloseClipboard();}
    if(!ok)GlobalFree(data);return ok;
}

static void attachment_test_drop(host_window_t *s,const wchar_t *path)
{
    ui_element_presentation_t card={0};card.size=sizeof(card);
    CHECK(!ui_web_view_get_presentation(s->view,"ai-composer-card",&card)&&card.clip.height>0);
    size_t n=(wcslen(path)+1)*sizeof(wchar_t);
    HGLOBAL h=GlobalAlloc(GHND,sizeof(DROPFILES)+n+sizeof(wchar_t));CHECK(h!=NULL);if(!h)return;
    DROPFILES *d=GlobalLock(h);d->pFiles=sizeof(*d);d->fWide=TRUE;
    d->pt.x=MulDiv(card.clip.x+2,(int)s->dpi,96);d->pt.y=MulDiv(card.clip.y+2,(int)s->dpi,96);
    memcpy(d+1,path,n);GlobalUnlock(h);
    SendMessageW(s->web_hwnd,WM_DROPFILES,(WPARAM)h,0);pump(s);
}

static int host_attachment_input(host_window_t *s,const wchar_t *folder)
{
    s->ai_unified=1;schedule_refresh(s);pump(s);

    click(s,"ai-input");
    const wchar_t words[]=L"粘贴普通文字";
    CHECK(test_clipboard(s,CF_UNICODETEXT,words,sizeof(words)));if(failures)goto finish;
    input_test_paste_shortcut(s);
    ui_element_presentation_t input={0};input.size=sizeof(input);
    CHECK(!ui_web_view_get_presentation(s->view,"ai-input",&input)&&!strcmp(input.text_utf8,"粘贴普通文字")&&!s->ai_attachment_count);

    struct { BITMAPINFOHEADER header;BYTE pixels[16]; } dib={0};
    dib.header.biSize=sizeof(dib.header);dib.header.biWidth=2;dib.header.biHeight=2;
    dib.header.biPlanes=1;dib.header.biBitCount=32;dib.header.biSizeImage=sizeof(dib.pixels);
    dib.pixels[2]=255;dib.pixels[5]=255;
    CHECK(test_clipboard(s,CF_DIB,&dib,sizeof(dib)));if(failures)goto finish;
    input_test_paste_shortcut(s);
    CHECK(s->ai_attachment_count==1&&s->ai_attachments[0].image);
    BYTE sample[1024];DWORD n=sizeof(sample);
    CHECK(CryptStringToBinaryA(visual_reference_png,0,CRYPT_STRING_BASE64,sample,&n,NULL,NULL));
    CHECK(test_clipboard(s,RegisterClipboardFormatW(L"PNG"),sample,n));if(failures)goto finish;
    SendMessageW(s->web_hwnd,WM_PASTE,0,0);pump(s);
    CHECK(s->ai_attachment_count==2&&s->ai_attachments[1].length==n&&!memcmp(s->ai_attachments[1].bytes,sample,n));
    static const char jpeg[]="/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAgGBgcGBQgHBwcJCQgKDBQNDAsLDBkSEw8UHRofHh0aHBwgJC4nICIsIxwcKDcpLDAxNDQ0Hyc5PTgyPC4zNDL/2wBDAQgJCQwLDBgNDRgyIRwhMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjL/wAARCAADAAIDASIAAhEBAxEB/8QAFQABAQAAAAAAAAAAAAAAAAAAAAb/xAAUEAEAAAAAAAAAAAAAAAAAAAAA/8QAFQEBAQAAAAAAAAAAAAAAAAAABgf/xAAUEQEAAAAAAAAAAAAAAAAAAAAA/9oADAMBAAIRAxEAPwCuAS86f//Z";
    n=sizeof(sample);CHECK(CryptStringToBinaryA(jpeg,0,CRYPT_STRING_BASE64,sample,&n,NULL,NULL));
    wchar_t path[4096];swprintf_s(path,4096,L"%ls/picture.data",folder);
    FILE *f=_wfopen(path,L"wb");CHECK(f!=NULL);if(!f)goto finish;
    CHECK(fwrite(sample,1,n,f)==n);fclose(f);
    attachment_test_drop(s,path);
    CHECK(s->ai_attachment_count==3&&s->ai_attachments[2].image&&!strcmp(s->ai_attachments[2].name,"picture.data")&&!strcmp(s->ai_attachments[2].media,"image/png"));
    attachment_test_drop(s,path);
    CHECK(s->ai_attachment_count==3&&s->ai_attachment_notice&&strstr(s->ai_attachment_notice,"超限"));
    f=_wfopen(path,L"wb");CHECK(f!=NULL);if(!f)goto finish;
    static const BYTE invalid[]={0xff,0,1};CHECK(fwrite(invalid,1,sizeof(invalid),f)==sizeof(invalid));fclose(f);
    attachment_test_drop(s,path);
    CHECK(s->ai_attachment_count==3&&s->ai_attachment_notice&&strstr(s->ai_attachment_notice,"无法识别"));
    CHECK(_wremove(path)==0);
    CHECK(!s->ai->model_config->requests);
    if(failures)goto finish;

    char hashes[3][65];for(unsigned i=0;i<3;++i)strcpy_s(hashes[i],65,s->ai_attachments[i].hash);
    const char *reply[]={"{\"reply\":\"收到三张图片。\"}"};
    CHECK(visual_fixture_responses(s,reply,1,0)&&visual_fixture_send(s,"看看这三张图。")&&model_wait(s,"\"outcome\":\"completed\""));
    yyjson_doc *d=host_daily_json(s->ai->model_config->fixture_body);
    yyjson_val *items=yyjson_obj_get(yyjson_doc_get_root(d),"input");
    yyjson_val *parts=yyjson_obj_get(yyjson_arr_get(items,yyjson_arr_size(items)-1),"content");
    unsigned seen=0;size_t idx,len;yyjson_val *part;
    yyjson_arr_foreach(parts,idx,len,part){
        if(!yyjson_equals_str(yyjson_obj_get(part,"type"),"input_image"))continue;
        const char *url=yyjson_get_str(yyjson_obj_get(part,"image_url"));
        n=sizeof(sample);
        CHECK(url&&!strncmp(url,"data:image/png;base64,",22)&&CryptStringToBinaryA(url+22,0,CRYPT_STRING_BASE64,sample,&n,NULL,NULL));
        ui_ai_assistant_attachment_t a={0};a.size=sizeof(a);a.version=1;a.media_type="image/png";a.name_utf8="test.png";a.bytes=sample;a.byte_count=n;
        char hash[65];CHECK(seen<3&&!ui_ai_assistant_attachment_hash(&a,hash)&&!strcmp(hash,hashes[seen]));++seen;
    }
    CHECK(seen==3&&!s->ai_attachment_count);yyjson_doc_free(d);
finish:
    if(OpenClipboard(s->web_hwnd)){if(GetClipboardOwner()==s->web_hwnd)EmptyClipboard();CloseClipboard();}
    CHECK(close_host(s));printf("Composer attachment input: %u checks, %u failures.\n",checks,failures);return failures?1:0;
}
