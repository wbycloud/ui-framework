/* All attachment ingress ends in the same owned draft snapshot. */
static const char *attachment_notice(ui_status_t status)
{
    switch(status){
    case UI_STATUS_OK: case UI_STATUS_CANCELLED: return NULL;
    case UI_STATUS_LIMIT_EXCEEDED: return "附件超限。每条消息最多 4 个附件，其中图片最多 3 张，每张发送图片最多 48 KiB，文本最多 16 KiB。";
    case UI_STATUS_UNSUPPORTED: return "当前模型无法接收图片。请在设置中选择支持图片的模型。";
    case UI_STATUS_VALIDATION_FAILED: return "无法识别附件内容。请选择图片或 UTF-8 文本。";
    default: return "未能读取附件，请重新选择或粘贴。";
    }
}

static ui_status_t attachment_store(host_window_t *s,const wchar_t *name,const BYTE *bytes,size_t length,int image)
{
    if(s->ai_attachment_count>=4)return UI_STATUS_LIMIT_EXCEEDED;
    if(!length)return UI_STATUS_VALIDATION_FAILED;
    if(image&&s->ai_unified){
        int capable=0;unsigned images=0;
        for(unsigned i=0;i<s->ai_attachment_count;++i)images+=s->ai_attachments[i].image!=0;
        if(length>UI_AI_PREVIEW_PNG_BYTES||images>=3)return UI_STATUS_LIMIT_EXCEEDED;
        if(ui_ai_assistant_vision_supported(s->ai,&capable)||!capable)return UI_STATUS_UNSUPPORTED;
    }else if(length>(image?256u*1024u:16384u))return UI_STATUS_LIMIT_EXCEEDED;
    if(!image&&(memchr(bytes,0,length)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(const char *)bytes,(int)length,NULL,0)))
        return UI_STATUS_VALIDATION_FAILED;
    assistant_attachment_t file={0};
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,name,-1,file.name,sizeof(file.name),NULL,NULL))return UI_STATUS_INVALID_ARGUMENT;
    strcpy_s(file.media,sizeof(file.media),image?"image/png":"text/plain");
    ui_ai_assistant_attachment_t snapshot={0};snapshot.size=sizeof(snapshot);snapshot.version=1;
    snapshot.name_utf8=file.name;snapshot.media_type=file.media;snapshot.bytes=bytes;snapshot.byte_count=length;
    ui_status_t status=ui_ai_assistant_attachment_hash(&snapshot,file.hash);
    if(status)return status;
    file.bytes=malloc(length);if(!file.bytes)return UI_STATUS_OUT_OF_MEMORY;
    memcpy(file.bytes,bytes,length);file.length=length;
    if(image&&(status=ui_image_load_png(s->chrome_host,bytes,length,&file.image))!=UI_STATUS_OK){free(file.bytes);return status;}
    s->ai_attachments[s->ai_attachment_count++]=file;return UI_STATUS_OK;
}

/* WIC decodes JPEG and clipboard bitmaps to the PNG format of the existing
 * model contract. Limit the decoded working set before encoding. */
static ui_status_t attachment_convert(host_window_t *s,const wchar_t *name,HBITMAP bitmap,BYTE *jpeg,DWORD length)
{
    IWICImagingFactory *factory=NULL;IWICStream *stream=NULL;IWICBitmapDecoder *decoder=NULL;
    IWICBitmapFrameDecode *frame=NULL;IWICBitmap *dib=NULL;IWICBitmapSource *source=NULL;
    IWICBitmapScaler *scaler=NULL;IWICBitmapEncoder *encoder=NULL;IWICBitmapFrameEncode *out=NULL;
    IStream *encoded=NULL;UINT w=0,h=0;STATSTG stat={0};ui_status_t status=UI_STATUS_VALIDATION_FAILED;
    HRESULT initialized=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    if(FAILED(initialized)&&initialized!=RPC_E_CHANGED_MODE)return UI_STATUS_PLATFORM_ERROR;
    HRESULT hr=CoCreateInstance(&CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,&IID_IWICImagingFactory,(void **)&factory);
    if(FAILED(hr)){if(SUCCEEDED(initialized))CoUninitialize();return UI_STATUS_PLATFORM_ERROR;}
    if(bitmap){
        hr=factory->lpVtbl->CreateBitmapFromHBITMAP(factory,bitmap,NULL,WICBitmapIgnoreAlpha,&dib);source=(IWICBitmapSource *)dib;
    }else{
        hr=factory->lpVtbl->CreateStream(factory,&stream);
        if(SUCCEEDED(hr))hr=stream->lpVtbl->InitializeFromMemory(stream,jpeg,length);
        if(SUCCEEDED(hr))hr=factory->lpVtbl->CreateDecoderFromStream(factory,(IStream *)stream,NULL,WICDecodeMetadataCacheOnDemand,&decoder);
        if(SUCCEEDED(hr))hr=decoder->lpVtbl->GetFrame(decoder,0,&frame);
        source=(IWICBitmapSource *)frame;
    }
    if(SUCCEEDED(hr))hr=source->lpVtbl->GetSize(source,&w,&h);
    if(SUCCEEDED(hr)&&(!w||!h||w>8192||h>8192||(uint64_t)w*h>16777216u)){status=UI_STATUS_LIMIT_EXCEEDED;hr=E_INVALIDARG;}
    if(SUCCEEDED(hr)&&(w>512||h>512)){
        UINT side=w>h?w:h;w=(UINT)max(1,MulDiv((int)w,512,(int)side));h=(UINT)max(1,MulDiv((int)h,512,(int)side));
        hr=factory->lpVtbl->CreateBitmapScaler(factory,&scaler);
        if(SUCCEEDED(hr))hr=scaler->lpVtbl->Initialize(scaler,source,w,h,WICBitmapInterpolationModeFant);
        source=(IWICBitmapSource *)scaler;
    }
    if(SUCCEEDED(hr))hr=CreateStreamOnHGlobal(NULL,TRUE,&encoded);
    if(SUCCEEDED(hr))hr=factory->lpVtbl->CreateEncoder(factory,&GUID_ContainerFormatPng,NULL,&encoder);
    if(SUCCEEDED(hr))hr=encoder->lpVtbl->Initialize(encoder,encoded,WICBitmapEncoderNoCache);
    if(SUCCEEDED(hr))hr=encoder->lpVtbl->CreateNewFrame(encoder,&out,NULL);
    if(SUCCEEDED(hr))hr=out->lpVtbl->Initialize(out,NULL);
    if(SUCCEEDED(hr))hr=out->lpVtbl->SetSize(out,w,h);
    if(SUCCEEDED(hr))hr=out->lpVtbl->WriteSource(out,source,NULL);
    if(SUCCEEDED(hr))hr=out->lpVtbl->Commit(out);
    if(SUCCEEDED(hr))hr=encoder->lpVtbl->Commit(encoder);
    if(SUCCEEDED(hr))hr=encoded->lpVtbl->Stat(encoded,&stat,STATFLAG_NONAME);
    if(SUCCEEDED(hr)){
        HGLOBAL mem=NULL;
        if(stat.cbSize.QuadPart>UI_AI_PREVIEW_PNG_BYTES)status=UI_STATUS_LIMIT_EXCEEDED;
        else if(SUCCEEDED(GetHGlobalFromStream(encoded,&mem))){
            BYTE *data=GlobalLock(mem);
            if(data){status=attachment_store(s,name,data,(size_t)stat.cbSize.QuadPart,1);GlobalUnlock(mem);}
        }
    }
    if(out)out->lpVtbl->Release(out);
    if(encoder)encoder->lpVtbl->Release(encoder);
    if(encoded)encoded->lpVtbl->Release(encoded);
    if(scaler)scaler->lpVtbl->Release(scaler);
    if(frame)frame->lpVtbl->Release(frame);
    if(decoder)decoder->lpVtbl->Release(decoder);
    if(stream)stream->lpVtbl->Release(stream);
    if(dib)dib->lpVtbl->Release(dib);
    factory->lpVtbl->Release(factory);if(SUCCEEDED(initialized))CoUninitialize();return status;
}

static ui_status_t attachment_file(host_window_t *s,const wchar_t *path)
{
    const wchar_t *name=path;
    for(const wchar_t *c=path;*c;++c)if(*c==L'/'||*c==L'\\')name=c+1;
    if(s->ai_attachment_count>=4)return UI_STATUS_LIMIT_EXCEEDED;
    FILE *f=_wfopen(path,L"rb");if(!f)return UI_STATUS_PLATFORM_ERROR;
    size_t cap=256u*1024u;
    BYTE *data=malloc(cap+1);if(!data){fclose(f);return UI_STATUS_OUT_OF_MEMORY;}
    size_t n=fread(data,1,cap+1,f);int error=ferror(f);fclose(f);
    ui_status_t status;
    if(error)status=UI_STATUS_PLATFORM_ERROR;
    else if(n>cap)status=UI_STATUS_LIMIT_EXCEEDED;
    else if(n>=3&&data[0]==0xff&&data[1]==0xd8&&data[2]==0xff){
        status=attachment_convert(s,name,NULL,data,(DWORD)n);
    }else status=attachment_store(s,name,data,n,n>=8&&!memcmp(data,"\x89PNG\r\n\x1a\n",8));
    free(data);return status;
}

static ui_status_t ai_assistant_attach(host_window_t *s)
{
    wchar_t path[4096]={0};OPENFILENAMEW dialog={0};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=s->hwnd;
    dialog.lpstrFilter=L"图片和文本\0*.png;*.jpg;*.jpeg;*.txt;*.md;*.json\0所有文件\0*.*\0\0";
    dialog.lpstrFile=path;dialog.nMaxFile=4096;dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if(!GetOpenFileNameW(&dialog))return CommDlgExtendedError()?UI_STATUS_PLATFORM_ERROR:UI_STATUS_CANCELLED;
    ui_status_t status=attachment_file(s,path);s->ai_attachment_notice=attachment_notice(status);return status;
}

static ui_status_t attachment_drop_files(host_window_t *s,HDROP drop)
{
    UINT count=DragQueryFileW(drop,0xffffffff,NULL,0);
    unsigned first=s->ai_attachment_count;
    if(!count)return UI_STATUS_VALIDATION_FAILED;
    if(count>4-first)return UI_STATUS_LIMIT_EXCEEDED;
    ui_status_t status=UI_STATUS_OK;
    for(UINT i=0;i<count&&!status;++i){
        wchar_t path[4096];UINT n=DragQueryFileW(drop,i,NULL,0);
        if(!n||n>=4096||DragQueryFileW(drop,i,path,4096)!=n)status=UI_STATUS_INVALID_ARGUMENT;
        else status=attachment_file(s,path);
    }
    while(status&&s->ai_attachment_count>first){
        assistant_attachment_t *f=&s->ai_attachments[--s->ai_attachment_count];
        if(f->image)ui_image_release(s->chrome_host,f->image);
        free(f->bytes);memset(f,0,sizeof(*f));
    }
    return status;
}

static int composer_attachment_message(host_window_t *s,UINT msg,WPARAM wp,LPARAM lp)
{
    int drop=msg==WM_DROPFILES;
    int paste=msg==WM_PASTE||(msg==WM_KEYDOWN&&!(GetKeyState(VK_MENU)&0x8000)&&((wp=='V'&&(GetKeyState(VK_CONTROL)&0x8000))||
        (wp==VK_INSERT&&(GetKeyState(VK_SHIFT)&0x8000))));
    if(!drop&&!paste)return 0;
    ui_element_presentation_t p={0};p.size=sizeof(p);
    if(!s->ai_unified||!s->ai||!assistant_visible(s)||!s->view||
       ui_web_view_get_presentation(s->view,"ai-attachment-add",&p)||!p.visible||!p.enabled||
       ui_web_view_get_presentation(s->view,drop?"ai-composer-card":"ai-input",&p)||!p.visible)goto outside;
    ui_status_t status;
    if(drop){
        POINT pt;if(!DragQueryPoint((HDROP)wp,&pt))goto outside;
        pt.x=MulDiv(pt.x,96,(int)s->dpi);pt.y=MulDiv(pt.y,96,(int)s->dpi);
        if(pt.x<p.clip.x||pt.y<p.clip.y||pt.x>=p.clip.x+p.clip.width||pt.y>=p.clip.y+p.clip.height)goto outside;
        status=attachment_drop_files(s,(HDROP)wp);DragFinish((HDROP)wp);
    }else{
        if(!p.focused)return 0;
        UINT png=RegisterClipboardFormatW(L"PNG");
        if(!(png&&IsClipboardFormatAvailable(png))&&!IsClipboardFormatAvailable(CF_BITMAP)&&!IsClipboardFormatAvailable(CF_HDROP)){
            if(!IsClipboardFormatAvailable(CF_UNICODETEXT)&&CountClipboardFormats()>0){
                s->ai_attachment_notice="剪贴板内容无法作为附件。可以粘贴图片或普通文字。";schedule_refresh(s);return 1;
            }
            if(msg==WM_PASTE||wp==VK_INSERT){
                ui_input_event_t e={0};e.size=sizeof(e);e.kind=UI_INPUT_KEY_DOWN;e.key_code='V';e.modifiers=UI_INPUT_MODIFIER_CONTROL;
                (void)ui_web_view_dispatch_input(s->view,&e);return 1;
            }
            return 0;
        }
        if(msg==WM_KEYDOWN&&(lp&(1L<<30)))return 1;
        status=UI_STATUS_PLATFORM_ERROR;
        if(OpenClipboard(s->web_hwnd)){
            if(png&&IsClipboardFormatAvailable(png)){
                HGLOBAL mem=GetClipboardData(png);SIZE_T n=mem?GlobalSize(mem):0;
                BYTE *data=mem?GlobalLock(mem):NULL;
                /* Clipboard allocations may be rounded up. Use the encoded end of the PNG. */
                if(data&&n>=8&&!memcmp(data,"\x89PNG\r\n\x1a\n",8)){
                    status=UI_STATUS_VALIDATION_FAILED;size_t pos=8;
                    while(pos<=UI_AI_PREVIEW_PNG_BYTES&&n-pos>=12){
                        size_t chunk=((size_t)data[pos]<<24)|((size_t)data[pos+1]<<16)|((size_t)data[pos+2]<<8)|data[pos+3];
                        if(chunk>n-pos-12)break;
                        int end=!memcmp(data+pos+4,"IEND",4);pos+=12+chunk;
                        if(end){status=attachment_store(s,L"截图.png",data,pos,1);break;}
                    }
                    if(pos>UI_AI_PREVIEW_PNG_BYTES)status=UI_STATUS_LIMIT_EXCEEDED;
                }else status=UI_STATUS_VALIDATION_FAILED;
                if(data)GlobalUnlock(mem);
            }else if(IsClipboardFormatAvailable(CF_BITMAP)){
                HBITMAP bitmap=GetClipboardData(CF_BITMAP);if(bitmap)status=attachment_convert(s,L"截图.png",bitmap,NULL,0);
            }else{
                HDROP files=GetClipboardData(CF_HDROP);if(files)status=attachment_drop_files(s,files);
            }
            CloseClipboard();
        }
    }
    if(!status)++s->ai_attachment_revision;
    s->ai_attachment_notice=attachment_notice(status);schedule_refresh(s);return 1;
outside:
    if(drop){DragFinish((HDROP)wp);return 1;}return 0;
}
