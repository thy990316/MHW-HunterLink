#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "core.h"
#include "ui_d3d11.h"
#include "camera_facing.h"
#include "settings_io.h"
#include "MinHook.h"
#include "native_modules.h"
#include "../third_party/minhook-1.3.4/src/trampoline.h"

#define CROSSHAIR_VERSION "0.5.9-dev"
#define MAX_IMAGE_SIZE (64u*1024u*1024u)

typedef void (__fastcall *GameUpdateFn)(void *);
typedef void (__fastcall *AnimLayerUpdateFn)(void *,int,uint32_t,void *,void *,void *,void *,void *);
typedef void *(__fastcall *FindPlayerFn)(void *);
typedef void (__fastcall *DisplayMessageFn)(void *,const char *,float,uint32_t,unsigned char);
typedef void (__fastcall *CameraTargetFn)(void *,void *);
typedef struct { unsigned char *base; SIZE_T length; unsigned flags; } ImageSection;
typedef struct { const char *name; void *volatile slot; } Singleton;

static unsigned char *g_image;
static SIZE_T g_image_size;
static ImageSection g_sections[32];
static size_t g_section_count;
static Singleton g_singletons[]={{"sPlayer",NULL},{"sMhCamera",NULL},{"sChat",NULL},{"sUserData",NULL},{"sMhArea",NULL}};
static GameUpdateFn g_update_original;
static AnimLayerUpdateFn g_anim_layer_update_original;
static void *g_anim_layer_update_target;
static volatile LONG g_anim_layer_hooked;
static void *g_update_target;
static volatile LONG g_gameplay_hooked;
__attribute__((section(".text$hlink"),used)) static unsigned char g_update_trampoline_storage[128];
__attribute__((section(".text$hlink"),used)) static unsigned char g_anim_layer_trampoline_storage[128];
static FindPlayerFn g_find_player;
static DisplayMessageFn g_display_message;
static CrosshairSettings g_config;
static volatile LONG g_initialized, g_in_update;
static SRWLOCK g_config_lock=SRWLOCK_INIT,g_notice_queue_lock=SRWLOCK_INIT;
static CrosshairSettings g_pending_config;
static int g_config_pending;
static int g_enabled,g_was_toggle_down,g_was_style_down,g_was_image_down,g_was_reload_down,g_was_facing_down,g_facing_startup_delivered;
static ULONGLONG g_next_config_check,g_next_singleton_check,g_player_ready_at;
typedef struct {wchar_t text[CROSSHAIR_TEXT_MAX];ULONGLONG expires;} PendingNotice;
static PendingNotice g_notices[32];
static size_t g_notice_head,g_notice_count;
static FILETIME g_config_stamp;
static wchar_t g_config_path[32768],g_log_path[32768];
static HANDLE g_log=INVALID_HANDLE_VALUE;
static int g_legacy_config_migrated,g_legacy_config_migration_failed;
static SRWLOCK g_log_lock=SRWLOCK_INIT;

static void log_line(const char *format,...) {
    char text[1800],line[2200];va_list ap;va_start(ap,format);_vsnprintf_s(text,sizeof(text),_TRUNCATE,format,ap);va_end(ap);
    SYSTEMTIME t;GetLocalTime(&t);int n=_snprintf_s(line,sizeof(line),_TRUNCATE,"%04u-%02u-%02u %02u:%02u:%02u [HUNTERLINK] %s\r\n",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,text);
    if(n>0){AcquireSRWLockExclusive(&g_log_lock);if(g_log!=INVALID_HANDLE_VALUE){DWORD wrote;WriteFile(g_log,line,(DWORD)n,&wrote,NULL);FlushFileBuffers(g_log);}ReleaseSRWLockExclusive(&g_log_lock);OutputDebugStringA(line);}
}
static int read_mem(const void *address,void *out,SIZE_T size){SIZE_T got=0;return address&&ReadProcessMemory(GetCurrentProcess(),address,out,size,&got)&&got==size;}
static int in_image(uintptr_t p,SIZE_T length){uintptr_t b=(uintptr_t)g_image;return p>=b&&p-b<=g_image_size&&length<=g_image_size-(p-b);}
static int executable(const void *p){MEMORY_BASIC_INFORMATION m;if(!p||VirtualQuery(p,&m,sizeof(m))!=sizeof(m)||m.State!=MEM_COMMIT||(m.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return 0;return (m.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY))!=0;}
static int inspect_image(void){g_image=(unsigned char*)GetModuleHandleW(NULL);IMAGE_DOS_HEADER dos;IMAGE_NT_HEADERS64 nt;if(!read_mem(g_image,&dos,sizeof(dos))||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<0||dos.e_lfanew>1024*1024||!read_mem(g_image+dos.e_lfanew,&nt,sizeof(nt))||nt.Signature!=IMAGE_NT_SIGNATURE||nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt.FileHeader.NumberOfSections>32)return 0;g_image_size=nt.OptionalHeader.SizeOfImage;uintptr_t tab=(uintptr_t)g_image+dos.e_lfanew+24+nt.FileHeader.SizeOfOptionalHeader;for(unsigned i=0;i<nt.FileHeader.NumberOfSections;++i){IMAGE_SECTION_HEADER s;if(!read_mem((void*)(tab+i*sizeof(s)),&s,sizeof(s))||!in_image((uintptr_t)g_image+s.VirtualAddress,s.Misc.VirtualSize))return 0;g_sections[g_section_count++]=(ImageSection){g_image+s.VirtualAddress,s.Misc.VirtualSize,s.Characteristics};}return 1;}
static void *find_unique(const char *text,intptr_t adjustment,size_t *matches){CrosshairPattern p;uintptr_t result=0;*matches=0;if(!crosshair_parse_pattern(text,&p))return NULL;for(size_t i=0;i<g_section_count;++i){ImageSection *s=&g_sections[i];if(!(s->flags&IMAGE_SCN_MEM_EXECUTE))continue;unsigned char *copy=malloc(s->length);if(!copy)return NULL;if(read_mem(s->base,copy,s->length)){size_t first=0,n=crosshair_scan(copy,s->length,&p,&first);if(n&&!*matches)result=(uintptr_t)s->base+first+adjustment;*matches+=n;}free(copy);}return *matches==1&&in_image(result,16)&&executable((void*)result)?(void*)result:NULL;}
static int object_dti(void *object,char out[48]){uintptr_t vt=0,fn=0,name=0;unsigned char bytes[8];int32_t disp;if(!read_mem(object,&vt,8)||!in_image(vt,0x28)||!read_mem((void*)(vt+0x20),&fn,8)||!in_image(fn,8)||!read_mem((void*)fn,bytes,8)||bytes[0]!=0x48||bytes[1]!=0x8d||bytes[2]!=0x05||bytes[7]!=0xc3)return 0;memcpy(&disp,bytes+3,4);uintptr_t dti=fn+7+(intptr_t)disp;if(!in_image(dti,16)||!read_mem((void*)(dti+8),&name,8)||!in_image(name,48)||!read_mem((void*)name,out,48))return 0;out[47]=0;return 1;}
static int all_singletons_found(void){for(size_t i=0;i<sizeof(g_singletons)/sizeof(g_singletons[0]);++i)if(!InterlockedCompareExchangePointer(&g_singletons[i].slot,NULL,NULL))return 0;return 1;}
static void discover_singletons(void){for(size_t si=0;si<g_section_count&&!all_singletons_found();++si){ImageSection *s=&g_sections[si];if(!(s->flags&IMAGE_SCN_MEM_WRITE)||(s->flags&IMAGE_SCN_MEM_EXECUTE))continue;unsigned char *bytes=malloc(s->length);if(!bytes)return;if(!read_mem(s->base,bytes,s->length)){free(bytes);continue;}for(SIZE_T i=0;i+8<=s->length;i+=8){uintptr_t candidate=0;memcpy(&candidate,bytes+i,8);if(candidate<0x10000||candidate>0x00007ffffffffff0ULL||(candidate&7))continue;char name[48];if(!object_dti((void*)candidate,name))continue;for(size_t k=0;k<sizeof(g_singletons)/sizeof(g_singletons[0]);++k)if(!strcmp(name,g_singletons[k].name))InterlockedCompareExchangePointer(&g_singletons[k].slot,s->base+i,NULL);if(all_singletons_found())break;}free(bytes);}}
static void *get_singleton(size_t index){if(index>=sizeof(g_singletons)/sizeof(g_singletons[0]))return NULL;void *slot=InterlockedCompareExchangePointer(&g_singletons[index].slot,NULL,NULL),*object=NULL;char name[48];if(!slot||!read_mem(slot,&object,8)||!object_dti(object,name)||strcmp(name,g_singletons[index].name))return NULL;return object;}
static int read_config(void){
    CrosshairSettings next;
    if(!crosshair_load_settings(g_config_path,&next)){log_line("Settings rejected; retaining current settings.");return 0;}
    g_config=next;g_enabled=next.enabled;
    log_line("Settings loaded: enabled=%d style=%d toggle=0x%02X menu=0x%02X one_touch=%d auto_pickup=%d pouch=%d quick=%d.",next.enabled,next.style,next.toggle_vk,next.menu_vk,next.one_touch_enabled,next.auto_pickup_enabled,next.pouch_enabled,next.quick_gathering_enabled);
    return 1;
}
static int foreground(void){HWND w=GetForegroundWindow();DWORD pid=0;if(!w)return 0;GetWindowThreadProcessId(w,&pid);return pid==GetCurrentProcessId();}
static int down(int key){return key&&((GetAsyncKeyState(key)&0x8000)!=0);}
static int key_down(int key){return down(key);}
static void queue_message(const wchar_t *message){
    if(!message||!*message)return;
    AcquireSRWLockExclusive(&g_notice_queue_lock);
    if(g_notice_count==32){g_notice_head=(g_notice_head+1)%32;--g_notice_count;}
    PendingNotice *n=&g_notices[(g_notice_head+g_notice_count++)%32];
    wcsncpy(n->text,message,CROSSHAIR_TEXT_MAX-1);n->text[CROSSHAIR_TEXT_MAX-1]=0;n->expires=GetTickCount64()+30000;
    ReleaseSRWLockExclusive(&g_notice_queue_lock);
}
static void flush_message(int ready,ULONGLONG now){
    PendingNotice current={0};int have=0;
    AcquireSRWLockExclusive(&g_notice_queue_lock);
    while(g_notice_count&&g_notices[g_notice_head].expires<now){g_notice_head=(g_notice_head+1)%32;--g_notice_count;}
    if(ready&&g_notice_count){current=g_notices[g_notice_head];g_notice_head=(g_notice_head+1)%32;--g_notice_count;have=1;}
    ReleaseSRWLockExclusive(&g_notice_queue_lock);
    if(!have)return;void *chat=get_singleton(2);if(!chat||!g_display_message)return;
    char text[CROSSHAIR_TEXT_MAX*4];if(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,current.text,-1,text,sizeof(text),NULL,NULL)>0)g_display_message(chat,text,0.0f,UINT32_MAX,0);
}
static void ui_read(CrosshairSettings *out){AcquireSRWLockShared(&g_config_lock);*out=g_config;out->enabled=g_enabled;ReleaseSRWLockShared(&g_config_lock);}
static void ui_commit(const CrosshairSettings *settings){AcquireSRWLockExclusive(&g_config_lock);g_pending_config=*settings;g_config_pending=1;ReleaseSRWLockExclusive(&g_config_lock);}
static int ui_save(const CrosshairSettings *settings){return crosshair_save_settings(g_config_path,settings);}
static void ui_notify(int event){
    AcquireSRWLockShared(&g_config_lock);
    if(event==1&&g_config.menu_chat)queue_message(g_config.message_menu_open);
    else if(event==2&&g_config.menu_chat)queue_message(g_config.message_menu_closed);
    else if(event==3&&g_config.chat_enabled)queue_message(L"[HUNTERLINK] 配置已保存");
    ReleaseSRWLockShared(&g_config_lock);
}
static void ui_log(const char *text){log_line("%s",text);}
static int facing_cursor_blocked(void){CURSORINFO cursor={sizeof(cursor)};return g_config.facing.ignore_cursor&&GetCursorInfo(&cursor)&&(cursor.flags&CURSOR_SHOWING);}
static void update_facing(void *player){
    CameraFacingSettings *f=&g_config.facing;
    if(!f->enabled||!player||facing_cursor_blocked()||!camera_facing_attack_down(f->attack_keys,f->attack_count,key_down))return;
    void *camera_system=get_singleton(1),*camera=NULL;if(!camera_system||!read_mem((unsigned char*)camera_system+0x58,&camera,sizeof(camera))||!camera)return;
    float pos[3];uintptr_t vtable=0,method=0;
    if(!read_mem((unsigned char*)camera+0x150,pos,sizeof(pos))||!read_mem(camera,&vtable,sizeof(vtable))||!in_image(vtable,34*sizeof(void*))||!read_mem((void*)(vtable+33*sizeof(void*)),&method,sizeof(method))||!executable((void*)method))return;
    _Alignas(16) float target[4]={0};((CameraTargetFn)method)(camera,target);float q[4];float target3[3]={target[0],target[1],target[2]};
    if(!camera_facing_rotation(pos,target3,q))return;SIZE_T written=0;
    if(!WriteProcessMemory(GetCurrentProcess(),(unsigned char*)player+0x170,q,sizeof(q),&written)||written!=sizeof(q)){f->enabled=0;if(f->notifications)queue_message(f->message_off);log_line("Camera facing write failed. Module disabled.");}
}
static void __fastcall on_update(void *self){
    if(InterlockedCompareExchange(&g_in_update,1,0)==0){
        ULONGLONG now=GetTickCount64();if(!all_singletons_found()&&now>=g_next_singleton_check){g_next_singleton_check=now+1000;discover_singletons();}
        AcquireSRWLockExclusive(&g_config_lock);
        if(g_config_pending){int old_cross=g_enabled,old_face=g_config.facing.enabled;g_config=g_pending_config;g_enabled=g_config.enabled;g_config_pending=0;
            if(old_cross!=g_enabled&&g_config.chat_enabled)queue_message(g_enabled?g_config.message_on:g_config.message_off);
            if(old_face!=g_config.facing.enabled&&g_config.facing.notifications)queue_message(g_config.facing.enabled?g_config.facing.message_on:g_config.facing.message_off);
            hunterlink_ui_set_menu_key(g_config.menu_vk);
        }
        if(now>=g_next_config_check){g_next_config_check=now+1200;WIN32_FILE_ATTRIBUTE_DATA stamp;if(GetFileAttributesExW(g_config_path,GetFileExInfoStandard,&stamp)&&CompareFileTime(&stamp.ftLastWriteTime,&g_config_stamp)){g_config_stamp=stamp.ftLastWriteTime;if(read_config()){g_enabled=g_config.enabled;hunterlink_ui_set_menu_key(g_config.menu_vk);}}}
        int focused=foreground()&&!hunterlink_ui_visible();int toggle=down(g_config.toggle_vk),style=down(g_config.next_style_vk),image=down(g_config.next_image_vk),reload=down(g_config.reload_vk);
        if(focused&&toggle&&!g_was_toggle_down){g_enabled=!g_enabled;g_config.enabled=g_enabled;if(g_config.chat_enabled)queue_message(g_enabled?g_config.message_on:g_config.message_off);}
        if(focused&&style&&!g_was_style_down){g_config.style=(g_config.style+1)%CROSSHAIR_STYLE_COUNT;if(g_config.chat_enabled)queue_message(g_config.message_style);}
        if(focused&&image&&!g_was_image_down){g_config.style=CROSSHAIR_IMAGE;if(g_config.chat_enabled)queue_message(g_config.message_image);}
        if(focused&&reload&&!g_was_reload_down&&g_config.reload_images){hunterlink_ui_reload_image();if(g_config.chat_enabled)queue_message(g_config.message_reload);}
        int face_key_down=camera_facing_key_down(g_config.facing.toggle_vk,(unsigned)g_config.facing.toggle_modifiers,key_down);
        if(focused&&face_key_down&&!g_was_facing_down){g_config.facing.enabled=!g_config.facing.enabled;if(g_config.facing.notifications)queue_message(g_config.facing.enabled?g_config.facing.message_on:g_config.facing.message_off);}
        g_was_toggle_down=toggle;g_was_style_down=style;g_was_image_down=image;g_was_reload_down=reload;g_was_facing_down=face_key_down;
        void *system=get_singleton(0),*player=system&&g_find_player?g_find_player(system):NULL;int module_focused=foreground()&&!hunterlink_ui_visible();hunterlink_modules_update(&g_config,player,module_focused);uintptr_t vtable=0;int ready=player&&read_mem(player,&vtable,sizeof(vtable))&&in_image(vtable,0x28);
        if(!ready)g_player_ready_at=0;else if(!g_player_ready_at)g_player_ready_at=now;
        if(ready&&focused&&now-g_player_ready_at>=1500&&!g_facing_startup_delivered){g_facing_startup_delivered=1;if(g_config.facing.notify_on_load&&g_config.facing.notifications)queue_message(g_config.facing.enabled?g_config.facing.message_on:g_config.facing.message_off);}
        if(focused&&ready)update_facing(player);
        flush_message(ready&&foreground()&&now-g_player_ready_at>=1500,now);
        ReleaseSRWLockExclusive(&g_config_lock);InterlockedExchange(&g_in_update,0);
    }
    g_update_original(self);
}
static size_t suspend_other_threads(HANDLE *handles,size_t capacity){DWORD pid=GetCurrentProcessId(),self=GetCurrentThreadId();HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);if(snapshot==INVALID_HANDLE_VALUE)return 0;THREADENTRY32 e={sizeof(e)};size_t count=0;if(Thread32First(snapshot,&e)){do{if(e.th32OwnerProcessID==pid&&e.th32ThreadID!=self&&count<capacity){HANDLE h=OpenThread(THREAD_SUSPEND_RESUME|THREAD_QUERY_INFORMATION,FALSE,e.th32ThreadID);if(h&&SuspendThread(h)!=((DWORD)-1))handles[count++]=h;else if(h)CloseHandle(h);}}while(Thread32Next(snapshot,&e));}CloseHandle(snapshot);return count;}
static void resume_other_threads(HANDLE *handles,size_t count){for(size_t i=0;i<count;i++){ResumeThread(handles[i]);CloseHandle(handles[i]);}}
static int direct_update_hook(void *update){if(!update)return 0;DWORD old_storage=0;if(!VirtualProtect(g_update_trampoline_storage,sizeof(g_update_trampoline_storage),PAGE_EXECUTE_READWRITE,&old_storage))return 0;memset(g_update_trampoline_storage,0xCC,sizeof(g_update_trampoline_storage));TRAMPOLINE ct={0};ct.pTarget=update;ct.pDetour=(void*)on_update;ct.pTrampoline=g_update_trampoline_storage;if(!CreateTrampolineFunctionEx(&ct,14)){DWORD unused;VirtualProtect(g_update_trampoline_storage,sizeof(g_update_trampoline_storage),old_storage,&unused);log_line("Direct update hook trampoline creation failed.");return 0;}SIZE_T patch_size=ct.nIP?ct.oldIPs[ct.nIP-1]:0;if(patch_size<14||patch_size>48){DWORD unused;VirtualProtect(g_update_trampoline_storage,sizeof(g_update_trampoline_storage),old_storage,&unused);log_line("Direct update hook rejected prologue size=%zu.",patch_size);return 0;}HANDLE suspended[256];size_t suspended_count=suspend_other_threads(suspended,256);DWORD old_target=0;int ok=VirtualProtect(update,patch_size,PAGE_EXECUTE_READWRITE,&old_target);if(ok){JMP_ABS jump={0xFF,0x25,0,(UINT64)(uintptr_t)on_update};memcpy(update,&jump,sizeof(jump));for(SIZE_T i=sizeof(jump);i<patch_size;i++)((unsigned char*)update)[i]=0x90;FlushInstructionCache(GetCurrentProcess(),update,patch_size);DWORD unused;VirtualProtect(update,patch_size,old_target,&unused);}resume_other_threads(suspended,suspended_count);if(!ok){DWORD unused;VirtualProtect(g_update_trampoline_storage,sizeof(g_update_trampoline_storage),old_storage,&unused);return 0;}g_update_original=(GameUpdateFn)g_update_trampoline_storage;DWORD unused;VirtualProtect(g_update_trampoline_storage,sizeof(g_update_trampoline_storage),PAGE_EXECUTE_READ,&unused);log_line("Direct update hook active. Target=0x%llX detour=0x%llX prologue=%zu bytes.",(unsigned long long)(uintptr_t)update,(unsigned long long)(uintptr_t)on_update,patch_size);return 1;}
static int attempt_gameplay_hook(void *update){
    if(!update)return 0;
    if(InterlockedCompareExchange(&g_gameplay_hooked,0,0))return 1;
    MH_STATUS status=MH_CreateHook(update,(void*)on_update,(void**)&g_update_original);
    if(status!=MH_OK){log_line("Update hook attempt failed: %d (%s). Trying direct absolute hook.",(int)status,MH_StatusToString(status));if(direct_update_hook(update)){g_update_target=update;InterlockedExchange(&g_gameplay_hooked,1);return 1;}return 0;}
    status=MH_EnableHook(update);
    if(status!=MH_OK){MH_RemoveHook(update);log_line("Update hook activation failed: %d (%s).",(int)status,MH_StatusToString(status));return 0;}
    g_update_target=update;InterlockedExchange(&g_gameplay_hooked,1);log_line("Gameplay update hook active.");return 1;
}
static DWORD WINAPI retry_gameplay_hook(void *unused){(void)unused;for(int attempt=1;attempt<=20&&!InterlockedCompareExchange(&g_gameplay_hooked,0,0);++attempt){Sleep(500);if(attempt_gameplay_hook(g_update_target)){log_line("Gameplay update hook recovered on retry %d.",attempt);return 0;}}if(!InterlockedCompareExchange(&g_gameplay_hooked,0,0))log_line("Gameplay update hook retries exhausted. Gameplay modules remain disabled.");return 0;}
static void __fastcall on_anim_layer_update(void *layer,int a,uint32_t b,void *c,void *d,void *e,void *f,void *g){
    hunterlink_modules_animation_update(layer);
    g_anim_layer_update_original(layer,a,b,c,d,e,f,g);
}
static int direct_anim_layer_hook(void *target){
    if(!target)return 0;
    DWORD old_storage=0;
    if(!VirtualProtect(g_anim_layer_trampoline_storage,sizeof(g_anim_layer_trampoline_storage),PAGE_EXECUTE_READWRITE,&old_storage))return 0;
    memset(g_anim_layer_trampoline_storage,0xCC,sizeof(g_anim_layer_trampoline_storage));
    TRAMPOLINE ct={0};ct.pTarget=target;ct.pDetour=(void*)on_anim_layer_update;ct.pTrampoline=g_anim_layer_trampoline_storage;
    if(!CreateTrampolineFunctionEx(&ct,14)){DWORD unused;VirtualProtect(g_anim_layer_trampoline_storage,sizeof(g_anim_layer_trampoline_storage),old_storage,&unused);log_line("Animation-layer trampoline creation failed.");return 0;}
    SIZE_T patch_size=ct.nIP?ct.oldIPs[ct.nIP-1]:0;
    if(patch_size<14||patch_size>48){DWORD unused;VirtualProtect(g_anim_layer_trampoline_storage,sizeof(g_anim_layer_trampoline_storage),old_storage,&unused);log_line("Animation-layer hook rejected prologue size=%zu.",patch_size);return 0;}
    HANDLE suspended[256];size_t suspended_count=suspend_other_threads(suspended,256);DWORD old_target=0;
    int ok=VirtualProtect(target,patch_size,PAGE_EXECUTE_READWRITE,&old_target);
    if(ok){JMP_ABS jump={0xFF,0x25,0,(UINT64)(uintptr_t)on_anim_layer_update};memcpy(target,&jump,sizeof(jump));for(SIZE_T i=sizeof(jump);i<patch_size;i++)((unsigned char*)target)[i]=0x90;FlushInstructionCache(GetCurrentProcess(),target,patch_size);DWORD unused;VirtualProtect(target,patch_size,old_target,&unused);}
    resume_other_threads(suspended,suspended_count);
    if(!ok){DWORD unused;VirtualProtect(g_anim_layer_trampoline_storage,sizeof(g_anim_layer_trampoline_storage),old_storage,&unused);return 0;}
    g_anim_layer_update_original=(AnimLayerUpdateFn)g_anim_layer_trampoline_storage;
    DWORD unused;VirtualProtect(g_anim_layer_trampoline_storage,sizeof(g_anim_layer_trampoline_storage),PAGE_EXECUTE_READ,&unused);
    g_anim_layer_update_target=target;InterlockedExchange(&g_anim_layer_hooked,1);
    log_line("Animation-layer update hook active. Target=0x%llX prologue=%zu bytes.",(unsigned long long)(uintptr_t)target,patch_size);
    return 1;
}
static void set_file_paths(HMODULE module){
    DWORD n=GetModuleFileNameW(module,g_config_path,32768);if(!n||n>=32760)return;
    wchar_t *dot=wcsrchr(g_config_path,L'.');if(!dot)return;wcscpy(dot,L".ini");
    wcscpy(g_log_path,g_config_path);dot=wcsrchr(g_log_path,L'.');if(!dot)return;wcscpy(dot,L".log");
    if(GetFileAttributesW(g_config_path)==INVALID_FILE_ATTRIBUTES){
        wchar_t legacy_path[32768];wcscpy(legacy_path,g_config_path);wchar_t *slash=wcsrchr(legacy_path,L'\\');
        const wchar_t legacy_name[]=L"ScreenCrosshair.ini";
        if(slash&&(size_t)(slash+1-legacy_path)+_countof(legacy_name)<=_countof(legacy_path)){
            wcscpy(slash+1,legacy_name);
            if(GetFileAttributesW(legacy_path)!=INVALID_FILE_ATTRIBUTES){
                if(CopyFileW(legacy_path,g_config_path,TRUE))g_legacy_config_migrated=1;
                else g_legacy_config_migration_failed=1;
            }
        }
        if(GetFileAttributesW(g_config_path)==INVALID_FILE_ATTRIBUTES){CrosshairSettings defaults;crosshair_defaults(&defaults);crosshair_save_settings(g_config_path,&defaults);}
    }
    g_log=CreateFileW(g_log_path,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(g_legacy_config_migrated)log_line("Migrated settings from ScreenCrosshair.ini to HunterLink.ini.");
    if(g_legacy_config_migration_failed)log_line("Legacy settings were found but could not be copied. The new config uses defaults.");
}
static void *module_singleton(size_t index){return get_singleton(index);}
static void module_notice(const wchar_t *text){queue_message(text);}
static void module_log(const char *text){log_line("%s",text);}
static LONG try_initialize(HMODULE module){
    LONG prior=InterlockedCompareExchange(&g_initialized,1,0);if(prior)return 0;
    set_file_paths(module);if(!g_log_path[0]){InterlockedExchange(&g_initialized,0);return 0;}
    log_line("HunterLink 0.5.9-dev diagnostic build initialized. Heartbeat logging is enabled.");
    wchar_t host[32768];DWORD n=GetModuleFileNameW(NULL,host,32768);wchar_t *base=n?wcsrchr(host,L'\\'):NULL;
    if(!base||_wcsicmp(base+1,L"MonsterHunterWorld.exe")||!inspect_image()){log_line("Expected the 64-bit MonsterHunterWorld.exe host; plugin not initialized.");InterlockedExchange(&g_initialized,0);return 0;}
    CrosshairSettings d;crosshair_defaults(&d);g_config=d;read_config();g_enabled=g_config.enabled;
    WIN32_FILE_ATTRIBUTE_DATA stamp;if(GetFileAttributesExW(g_config_path,GetFileExInfoStandard,&stamp))g_config_stamp=stamp.ftLastWriteTime;
    size_t uc=0,pc=0,cc=0,ac=0;
    void *update=find_unique("48 8B 8B 88 F8 0A 00 48 8B 01 FF 50 48",-25,&uc);
    void *anim_update=find_unique("55 53 56 57 41 54 41 55 41 56 41 57 48 8D A8 28 FE FF FF",-18,&ac);
    void *player=find_unique("49 8B 40 F8 48 39 81 40 AE 00 00 74 ? 41 FF C1 49 81 C0 40 07 00 00 41 83 F9 18 72 ? 33 C0 C3 49 8B 40 08 48 85 C0 74 06 F6 40 0C 0E 75 02 33 C0",-39,&pc);
    void *chat=find_unique("0F 29 B4 24 B0 01 00 00 48 8B DA 0F 28 F2 48 8B F9 75 09",-25,&cc);
    int gameplay_ready=update&&player&&chat,gameplay_hooked=0,retry_scheduled=0;
    if(gameplay_ready){
        g_find_player=(FindPlayerFn)player;g_display_message=(DisplayMessageFn)chat;g_update_target=update;
        hunterlink_modules_init(g_image,g_image_size,module_singleton,(HunterLinkPlayerFn)g_find_player,module_notice,module_log);
        HMODULE pinned=NULL;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,(LPCWSTR)(uintptr_t)module,&pinned);
        if(anim_update){if(!direct_anim_layer_hook(anim_update))log_line("Animation-layer update hook unavailable. Quick E speed path may be overwritten by the game.");}
        else log_line("Animation-layer update signature unavailable (matches=%zu). Quick E speed path may be overwritten by the game.",ac);
        MH_STATUS status=MH_Initialize();
        if(status!=MH_OK&&status!=MH_ERROR_ALREADY_INITIALIZED)log_line("MinHook init failed: %d (%s). Gameplay hook disabled; UI will continue.",(int)status,MH_StatusToString(status));
        else{
            gameplay_hooked=attempt_gameplay_hook(update);
            if(!gameplay_hooked){HANDLE retry=CreateThread(NULL,0,retry_gameplay_hook,NULL,0,NULL);if(retry){CloseHandle(retry);retry_scheduled=1;log_line("Gameplay update hook retry scheduled for up to 10 seconds.");}else log_line("Gameplay update hook retry thread could not be created.");}
        }
    }else log_line("Gameplay signatures unavailable (update=%zu player=%zu chat=%zu). UI will continue with gameplay modules disabled.",uc,pc,cc);
    HunterLinkUiApi ui={ui_read,ui_commit,ui_save,ui_notify,ui_log};hunterlink_ui_set_menu_key(g_config.menu_vk);
    int ui_ok=hunterlink_ui_start(module,&ui);
    const char *gameplay_state=gameplay_hooked?"active":(retry_scheduled?"pending":"disabled");
    if(ui_ok)log_line("HUNTERLINK UI initialized. Gameplay hook %s.",gameplay_state);else log_line("DX11 UI hook failed. Gameplay hook %s.",gameplay_state);
    return ui_ok||gameplay_hooked||retry_scheduled;
}
extern IMAGE_DOS_HEADER __ImageBase;
__declspec(dllexport) void Initialize(void){try_initialize((HMODULE)&__ImageBase);}
static DWORD WINAPI bootstrap(void *module){try_initialize((HMODULE)module);return 0;}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID reserved){(void)reserved;if(reason==DLL_PROCESS_ATTACH){DisableThreadLibraryCalls(module);HANDLE t=CreateThread(NULL,0,bootstrap,module,0,NULL);if(t)CloseHandle(t);}return TRUE;}
