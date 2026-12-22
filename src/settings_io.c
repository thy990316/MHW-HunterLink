#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <wchar.h>
#include "settings_io.h"

int crosshair_load_settings(const wchar_t *path,CrosshairSettings *out) {
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(f==INVALID_HANDLE_VALUE)return 0;
    LARGE_INTEGER length;DWORD got=0;
    if(!GetFileSizeEx(f,&length)||length.QuadPart<2||length.QuadPart>131072){CloseHandle(f);return 0;}
    DWORD size=(DWORD)length.QuadPart;
    BYTE *data=calloc(size+4,1);wchar_t *text=NULL;
    int ok=data&&ReadFile(f,data,size,&got,NULL)&&got==size;CloseHandle(f);
    if(ok && size>=2 && data[0]==0xff && data[1]==0xfe) {
        if((size-2)%2)ok=0;
        else {size_t count=(size-2)/2;text=calloc(count+1,sizeof(wchar_t));ok=text!=NULL;
            if(ok){memcpy(text,data+2,size-2);for(size_t i=0;i<count;++i)if(!text[i])ok=0;
                if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,(int)count,NULL,0,NULL,NULL))ok=0;}}
    } else if(ok) {
        int skip=size>=3&&data[0]==0xef&&data[1]==0xbb&&data[2]==0xbf?3:0;
        for(DWORD i=(DWORD)skip;i<size;++i)if(!data[i])ok=0;
        int count=ok?MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(char*)data+skip,(int)size-skip,NULL,0):0;
        text=count>0?calloc((size_t)count+1,sizeof(wchar_t)):NULL;
        ok=text&&MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(char*)data+skip,(int)size-skip,text,count)==count;
    }
    wchar_t error[192];
    if(ok)ok=crosshair_parse_config(text,out,error,192);
    free(text);free(data);return ok;
}

int crosshair_save_settings(const wchar_t *path,const CrosshairSettings *settings) {
    wchar_t *text=calloc(16384,sizeof(wchar_t));
    if(!text)return 0;
    int ok=crosshair_format_config(settings,text,16384);
    int size=ok?WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,NULL,0,NULL,NULL):0;
    char *utf8=size>0?malloc((size_t)size):NULL;
    ok=utf8 && WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,utf8,size,NULL,NULL)==size;
    wchar_t *temp=calloc(32768,sizeof(wchar_t));
    if(ok)ok=temp && swprintf(temp,32768,L"%ls.tmp-%lu-%lu",path,GetCurrentProcessId(),GetCurrentThreadId())>0;
    if(ok) {
        HANDLE f=CreateFileW(temp,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
        if(f==INVALID_HANDLE_VALUE)ok=0;
        else {DWORD written=0;ok=WriteFile(f,utf8,(DWORD)(size-1),&written,NULL)&&written==(DWORD)(size-1);
            if(ok)ok=FlushFileBuffers(f);CloseHandle(f);
            if(ok)ok=MoveFileExW(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
            if(!ok)DeleteFileW(temp);
        }
    }
    free(temp);free(utf8);free(text);return ok;
}
