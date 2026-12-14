#include "../../src/ai_assistant_price.h"

static const char *ai_release_string(yyjson_val *o,const char *key,size_t capacity)
{
    yyjson_val *v=yyjson_obj_get(o,key);const char *text=yyjson_get_str(v);
    size_t length=yyjson_get_len(v);
    return text&&length&&length<capacity&&strlen(text)==length?text:NULL;
}

static int ai_release_unique(yyjson_val *o)
{
    size_t i,n;yyjson_val *key,*value;
    yyjson_obj_foreach(o,i,n,key,value){
        const char *name=yyjson_get_str(key);
        if(!name||strlen(name)!=yyjson_get_len(key)||yyjson_obj_get(o,name)!=value)return 0;
    }
    return yyjson_is_obj(o);
}

static int ai_release_verified(yyjson_val *price)
{
    const char *day=ai_release_string(price,"verified_utc",11);
    if(!day||strlen(day)!=10||day[4]!='-'||day[7]!='-')return 0;
    unsigned y=0,m=0,d=0;
    for(int i=0;i<10;++i){
        if(i==4||i==7)continue;
        if(day[i]<'0'||day[i]>'9')return 0;
        unsigned *part=i<4?&y:i<7?&m:&d;
        *part=*part*10+(unsigned)(day[i]-'0');
    }
    SYSTEMTIME checked={0};FILETIME verified,now;
    checked.wYear=(WORD)y;checked.wMonth=(WORD)m;checked.wDay=(WORD)d;
    if(!SystemTimeToFileTime(&checked,&verified))return 0;
    GetSystemTimeAsFileTime(&now);
    return CompareFileTime(&verified,&now)<=0;
}

/* Read only the release descriptor beside the actual host executable. It is
 * deployment input for this Service, independent of the profile and its key. */
static yyjson_doc *ai_assistant_release(char evidence[65])
{
    wchar_t path[4096];DWORD n=GetModuleFileNameW(NULL,path,4096);
    wchar_t *name=n&&n<4096?wcsrchr(path,L'\\'):NULL;
    if(!name||wcscpy_s(name+1,4096-(size_t)(name+1-path),L"assistant-release.json"))return NULL;
    FILE *f=_wfopen(path,L"rb");if(!f)return NULL;
    char raw[8193];size_t length=fread(raw,1,sizeof(raw),f);
    int complete=feof(f)&&!ferror(f);fclose(f);
    if(!complete||length>8192||!length)return NULL;
    yyjson_doc *d=yyjson_read(raw,length,0);yyjson_val *root=yyjson_doc_get_root(d);
    if(!ai_release_unique(root)||!yyjson_is_uint(yyjson_obj_get(root,"version"))||yyjson_get_uint(yyjson_obj_get(root,"version"))!=1){yyjson_doc_free(d);return NULL;}
    ui_ai_assistant_attachment_t blob={0};blob.size=sizeof(blob);blob.version=1;
    blob.name_utf8="assistant-release.json";blob.media_type="text/plain";blob.bytes=raw;blob.byte_count=length;
    if(ui_ai_assistant_attachment_hash(&blob,evidence)){yyjson_doc_free(d);return NULL;}
    return d;
}

static void ai_assistant_release_price(yyjson_doc *d,const char *evidence,ui_ai_assistant_policy_t *p)
{
    yyjson_val *price=yyjson_obj_get(yyjson_doc_get_root(d),"price");
    const char *model=ai_release_string(price,"model",128),*protocol=ai_release_string(price,"protocol",64);
    const char *version=ai_release_string(price,"version",65),*profile=ai_release_string(price,"meter_profile",65);
    yyjson_val *input=yyjson_obj_get(price,"input_nano_usd_per_token"),*output=yyjson_obj_get(price,"output_nano_usd_per_token");
    if(!ai_release_unique(price)||!ai_release_verified(price)||
       !model||strcmp(model,"deepseek-flash")||!protocol||strcmp(protocol,"deepseek-responses-v1")||
       !yyjson_equals_str(yyjson_obj_get(price,"model_version"),"DeepSeek-V4.1-Flash-1017")||
       !profile||strcmp(profile,p->meter_profile)||!version||strncmp(version,AI_RELEASE_PRICE_PREFIX,sizeof(AI_RELEASE_PRICE_PREFIX)-1)||
       !ai_assistant_price_current(version)||
       !yyjson_equals_str(yyjson_obj_get(price,"pricing_source"),"https://api-docs.deepseek.com/quick_start/pricing/")||
       !yyjson_equals_str(yyjson_obj_get(price,"protocol_source"),"https://api-docs.deepseek.com/api/create-response/")||
       !yyjson_is_uint(input)||!yyjson_is_uint(output)||!yyjson_get_uint(input)||yyjson_get_uint(input)>1000000||
       !yyjson_get_uint(output)||yyjson_get_uint(output)>1000000)return;
    p->price_version=version;p->price_evidence_sha256=evidence;
    p->input_rate_nano_usd=yyjson_get_uint(input);p->output_rate_nano_usd=yyjson_get_uint(output);
}
