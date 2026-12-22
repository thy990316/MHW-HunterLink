#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include "native_modules.h"
#include "MinHook.h"

#define BUILD_TIMESTAMP 0x66D13CB6u
#define POP_RVA 0x500CDA0
#define POP_ENTRY_BASE 0x40
#define POP_ENTRY_SIZE 0xA0
#define POP_COUNT_OFF 0x3A9C0
#define POP_MAX 0x5DC
#define USERDATA_ITEM_OFF 0x38080
#define USERDATA_AMMO_OFF 0x38200
#define USERDATA_ITEM_SLOTS 24
#define USERDATA_AMMO_SLOTS 16
#define BOX_ITEM_OFF 0x38A08
#define BOX_AMMO_OFF 0x39688
#define BOX_SLOTS 200
#define RQ2_VT 0x322C010
#define RQ_SET_PICK 0x179F920
#define RQ_BEGIN_PICK 0x179F650
#define RQ_END_PICK 0x179FBB0
#define RQ_CANCEL_PICK 0x179F400
#define RQ_FILL 0xA983B0
#define RQ_ITEM_CAN 0x1897D00
#define RQ_ITEM_COUNT 0x1896EC0
#define RQ_ITEM_KIND 0x1897610
#define USERDATA_GLOBAL 0x5013950
#define ITEM_DATA_GLOBAL 0x5012000
#define AREA_STAGE_OFF 0xD328
#define AREA_PENDING_OFF 0xD330
#define FIELD_STAGE_MIN 101

static unsigned char *g_image; static SIZE_T g_image_size;
static HunterLinkSingletonFn g_singleton; static HunterLinkPlayerFn g_player_fn; static HunterLinkNoticeFn g_notice; static HunterLinkLogFn g_log;
static int g_ready, g_was_one, g_was_auto, g_was_pouch;
static unsigned char *g_req; static ULONGLONG g_next_scan; static int g_snapshot_stage=-1, g_snapshot_valid;
static unsigned char g_item_snapshot[USERDATA_ITEM_SLOTS*16],g_ammo_snapshot[USERDATA_AMMO_SLOTS*16]; static ULONGLONG g_next_diag,g_next_heartbeat;
static ULONGLONG g_recent_expiry[128]; static uint32_t g_recent_id[128];
static void module_log_line(const char *s){if(g_log)g_log(s);}
static int readm(const void *a,void *o,SIZE_T n){SIZE_T got=0;return a&&ReadProcessMemory(GetCurrentProcess(),a,o,n,&got)&&got==n;}
static int in_image(uintptr_t p,SIZE_T n){return p>=(uintptr_t)g_image&&p-(uintptr_t)g_image<=g_image_size&&n<=g_image_size-(p-(uintptr_t)g_image);}
static uintptr_t ptr_at(uintptr_t a){uintptr_t p=0;return readm((void*)a,&p,8)&&p>0x10000&&p<0x7fff00000000ULL?p:0;}
static int i32(uintptr_t a,int fallback){int v;return readm((void*)a,&v,4)?v:fallback;}
static uint32_t u32(uintptr_t a,uint32_t fallback){uint32_t v;return readm((void*)a,&v,4)?v:fallback;}
static unsigned char u8(uintptr_t a,unsigned char fallback){unsigned char v;return readm((void*)a,&v,1)?v:fallback;}
static float f32(uintptr_t a,float fallback){float v;return readm((void*)a,&v,4)?v:fallback;}
static int bytes_at(uintptr_t rva,const unsigned char *expected,size_t n){unsigned char got[64];if(n>sizeof(got)||!readm(g_image+rva,got,n))return 0;return memcmp(got,expected,n)==0;}
static int function_signatures_ok(void){
    static const unsigned char set_pick[]={0x48,0x83,0xEC,0x28,0x83,0xB9,0x34,0x02,0x00,0x00,0x02,0x0F,0x84,0x83,0x00,0x00,0x00,0x48,0x8B,0x42,0x08,0x48,0x89,0x81,0xE8,0x00,0x00,0x00};
    static const unsigned char begin_pick[]={0x40,0x53,0x48,0x83,0xEC,0x40,0x83,0xB9,0x34,0x02,0x00,0x00,0x00,0x48,0x8B,0xD9,0x0F,0x84,0x89,0x00,0x00,0x00,0x48,0x8B,0x89,0x70,0x01,0x00,0x00};
    static const unsigned char end_pick[]={0x40,0x53,0x48,0x83,0xEC,0x40,0x83,0xB9,0x34,0x02,0x00,0x00,0x00,0x48,0x8B,0xD9,0x74,0x69,0x48,0x8B,0x89,0x70,0x01,0x00,0x00};
    static const unsigned char cancel_pick[]={0x40,0x53,0x48,0x83,0xEC,0x30,0x83,0xB9,0x34,0x02,0x00,0x00,0x02,0x48,0x8B,0xD9,0x75,0x4B};
    static const unsigned char fill[]={0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20,0x48,0x8B,0x02,0x48,0x8B,0xF9,0x48,0x8B,0xCA,0x48,0x8B,0xDA,0xFF,0x50,0x08,0x83,0xF8,0x03};
    static const unsigned char can[]={0x40,0x56,0x48,0x83,0xEC,0x30,0x8B,0xF1,0x81,0xF9,0xCC,0x00,0x00,0x00};
    static const unsigned char room[]={0x89,0x4C,0x24,0x08,0x53,0x55,0x57,0x41,0x56,0x48,0x83,0xEC,0x38};
    return bytes_at(RQ_ITEM_CAN,can,sizeof(can))&&bytes_at(0x1897090,room,sizeof(room))&&bytes_at(RQ_SET_PICK,set_pick,sizeof(set_pick))&&bytes_at(RQ_BEGIN_PICK,begin_pick,sizeof(begin_pick))&&bytes_at(RQ_END_PICK,end_pick,sizeof(end_pick))&&bytes_at(RQ_CANCEL_PICK,cancel_pick,sizeof(cancel_pick))&&bytes_at(RQ_FILL,fill,sizeof(fill));
}
static int timestamp_ok(void){IMAGE_DOS_HEADER dos;IMAGE_NT_HEADERS64 nt;if(!readm(g_image,&dos,sizeof(dos))||dos.e_magic!=IMAGE_DOS_SIGNATURE||!readm(g_image+dos.e_lfanew,&nt,sizeof(nt)))return 0;return nt.FileHeader.TimeDateStamp==BUILD_TIMESTAMP;}
static int key_down(int key){return key&&((GetAsyncKeyState(key)&0x8000)!=0);}
static int recent(uint32_t id,ULONGLONG now){for(int i=0;i<128;i++)if(g_recent_id[i]==id&&g_recent_expiry[i]>now)return 1;return 0;}
static void mark_recent(uint32_t id,ULONGLONG now){static unsigned next;g_recent_id[next]=id;g_recent_expiry[next]=now+1200;next=(next+1)%128;}
static void notice(const wchar_t *text){if(g_notice&&text&&*text)g_notice(text);}
static int game_stage(void){void *area=g_singleton?g_singleton(4):NULL;return area?i32((uintptr_t)area+AREA_STAGE_OFF,-1):-1;}
static int field_ready(void){void *area=g_singleton?g_singleton(4):NULL;if(!area)return 0;int st=game_stage();return st>=FIELD_STAGE_MIN&&u8((uintptr_t)area+AREA_PENDING_OFF,1)==0;}

/* The kind-2 state is 1 while a prompt is displayed, and 2 during the
 * hunter's own gathering action. These must never be treated as equivalent. */
#define PICK_CONTROLLER 0x7940
#define PICK_OWNER 0x7A28
#define PICK_ACTIVE_OWNER 0x7AB0
#define PICK_STATE 0x7B74
#define TRACE_OWNER 0x7A80
#define TRACE_ACTIVE_OWNER 0x7AE0
#define TRACE_STATE 0x7B7C
#define TRACE_SET 0x179FAC0
#define TRACE_BEGIN 0x179F760
#define TRACE_END 0x2046D70
#define TRACE_CANCEL 0x179F470
#define TRACE_VTABLE 0x34A8C58
#define TRACE_REQUEST_VTABLE 0x324F4F0
#define GM_FILL 0x1CF2C10
#define GM_HANDLER 0x1CF31C0
#define GM_DROP_HANDLER 0x1CF63A0
#define GM_5XX_HANDLER 0x4EC2F0
#define ITEM_ROOM 0x1897090
#define PAD_GLOBAL 0x51C4558
#define MAX_MANUAL_GATHERS 16

typedef void (__fastcall *SetPickFn)(void*, void*);
typedef void (__fastcall *VoidObjFn)(void*);
typedef void (__fastcall *FillFn)(void*, void*);
typedef unsigned char (__fastcall *CanFn)(int);
typedef int (__fastcall *Int2Fn)(int, int);
static SetPickFn f_set;
static VoidObjFn f_begin, f_end, f_cancel, f_trace_begin, f_trace_end, f_trace_cancel;
static FillFn f_fill;
static CanFn f_can;
static Int2Fn f_count, f_kind, f_room;
static int g_trace_ready;

typedef enum { GATHER_NONE, GATHER_POINT, GATHER_DROP, GATHER_INSECT, GATHER_TRACE } GatherKind;
typedef struct {
    uintptr_t owner, filler, component;
    uint32_t id, left;
    GatherKind kind;
    int repeatable, insect_type;
    float distance;
    char name[48];
} GatherPoint;
typedef struct {
    uintptr_t player, owner;
    uint32_t id, before;
    ULONGLONG started;
    int phase; /* 1 = native prompt observed, 2 = native action actually started */
} ManualGather;
typedef struct { uintptr_t layer, player; float base, boosted; int active, applied; } QuickAnimation;
static ManualGather g_manual;
static QuickAnimation g_quick_animation;
static uintptr_t g_gather_player;
static int g_gather_stage = -1;
static const char *g_gather_reason = "waiting for native prompt";

/* Type metadata and vtables are in the checked executable image. No generic
 * button-prompt owner is accepted just because its filler is familiar. */
static int owner_class(uintptr_t owner, char name[48], int *gm) {
    uintptr_t vt = ptr_at(owner), fn = 0;
    unsigned char code[8];
    int32_t disp = 0;
    *gm = 0;
    if (!in_image(vt, 0x200) || !(fn = ptr_at(vt + 0x20)) ||
        !in_image(fn, sizeof(code)) || !readm((void*)fn, code, sizeof(code)) ||
        code[0] != 0x48 || code[1] != 0x8d || code[2] != 0x05 || code[7] != 0xc3) return 0;
    memcpy(&disp, code + 3, sizeof(disp));
    uintptr_t dti = fn + 7 + (intptr_t)disp;
    for (int depth = 0; depth < 24 && in_image(dti, 0x38); ++depth) {
        if (!depth) {
            uintptr_t np = ptr_at(dti + 8);
            if (!in_image(np, 48) || !readm((void*)np, name, 48)) return 0;
            name[47] = 0;
        }
        if (u32(dti + 0x34, 0) == 0x6BB98A66u) *gm = 1;
        dti = ptr_at(dti + 0x20);
        if (!dti) break;
    }
    return 1;
}
static int valid_filler(uintptr_t filler) {
    uintptr_t vt = ptr_at(filler);
    return in_image(vt, 0x18) && ptr_at(vt + 0x10) == (uintptr_t)g_image + RQ_FILL;
}
static int repeat_class(uintptr_t vt, const char *name) {
    static const struct { uintptr_t rva; const char *name; } allowed[] = {
        {0x3454890, "uGm000"}, {0x31F79D8, "uGm000_005"},
        {0x31F7D30, "uGm000_040"}, {0x2F9AB70, "uGm000_211"},
        {0x2F9C420, "uGm000_500"}
    };
    for (size_t i = 0; i < sizeof(allowed)/sizeof(allowed[0]); ++i)
        if (vt == (uintptr_t)g_image + allowed[i].rva && !strcmp(name, allowed[i].name)) return 1;
    return 0;
}
static int itemless(int item) {
    return item == 0x290 || item == 0x291 || item == 0x292 ||
           item == 0x702 || item == 0xcc || item == 0x6f5;
}
/* Re-read the exact entry every frame. Pointers saved by the manual observer
 * only serve as identities until this function validates them again. */
static int read_gather_point(uintptr_t entry, void *player, GatherPoint *p) {
    memset(p, 0, sizeof(*p));
    p->owner = ptr_at(entry + 0x40);
    p->filler = ptr_at(entry + 0x38);
    p->id = u32(entry + 0x8c, 0);
    if (!p->owner || (u8(p->owner + 0xc, 0) & 0xe) == 0) return 0;
    uintptr_t vt = ptr_at(p->owner);
    int gm = 0, kind = i32(entry + 0x88, -1), category = i32(entry + 0x80, -1);
    if (!owner_class(p->owner, p->name, &gm)) return 0;
    uintptr_t fill = ptr_at(vt + 0x1f8), handler = ptr_at(vt + 0xa0);
    if (kind == 4 && vt == (uintptr_t)g_image + TRACE_VTABLE &&
        !strcmp(p->name, "uReactTrace") && !p->filler) {
        p->kind = GATHER_TRACE;
        p->component = p->owner + 0x290;
    } else if (kind == 2 && gm && fill == (uintptr_t)g_image + GM_FILL &&
               (handler == (uintptr_t)g_image + GM_HANDLER ||
                handler == (uintptr_t)g_image + GM_DROP_HANDLER ||
                handler == (uintptr_t)g_image + GM_5XX_HANDLER)) {
        p->kind = !strcmp(p->name, "uGm000_014") ? GATHER_DROP : GATHER_POINT;
        p->component = p->owner + 0x480;
        p->repeatable = handler == (uintptr_t)g_image + GM_HANDLER && repeat_class(vt, p->name);
    } else if (kind == 2 && category == 7 &&
               ((!strcmp(p->name, "uAnimal032") && fill == (uintptr_t)g_image + 0x1BF1AE0 && handler == (uintptr_t)g_image + 0x1BF1C70) ||
                (!strcmp(p->name, "uAnimal041") && fill == (uintptr_t)g_image + 0xFC5A00 && handler == (uintptr_t)g_image + 0xFC5E10))) {
        p->kind = GATHER_INSECT;
        p->component = p->owner + 0x480;
        p->insect_type = !strcmp(p->name, "uAnimal032") ? 32 : 41;
    } else return 0;
    if (ptr_at(p->component + 8) != p->owner || u32(p->component + 0x70, UINT32_MAX) != p->id) return 0;
    float xyz[3], pos[3];
    if (!readm((void*)(p->component + 0x50), xyz, sizeof(xyz)) ||
        !readm((unsigned char*)player + 0x160, pos, sizeof(pos))) return 0;
    float square = 0;
    for (int i = 0; i < 3; ++i) {
        if (!isfinite(xyz[i]) || !isfinite(pos[i])) return 0;
        float d = xyz[i] - pos[i];
        square += d*d;
    }
    if (!isfinite(square)) return 0;
    p->distance = sqrtf(square) / 100.0f; /* diagnostic only, never extends native reach */
    p->left = p->kind == GATHER_POINT || p->kind == GATHER_DROP ? u32(p->owner + 0xd9c, UINT32_MAX) : 0;
    return p->kind == GATHER_TRACE || valid_filler(p->filler);
}
static int find_gather_point(void *player, uintptr_t owner, GatherPoint *p) {
    uintptr_t mgr = ptr_at((uintptr_t)g_image + POP_RVA);
    uint32_t count = mgr ? u32(mgr + POP_COUNT_OFF, 0) : 0;
    if (!owner || count > POP_MAX) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        uintptr_t entry = mgr + POP_ENTRY_BASE + (uintptr_t)i * POP_ENTRY_SIZE;
        if (ptr_at(entry + 0x40) == owner && read_gather_point(entry, player, p)) return 1;
    }
    return 0;
}
static int point_available(const GatherPoint *p, int completing_manual) {
    if (!u8(p->component + 0x78, 0)) return 0;
    if (p->kind == GATHER_TRACE) {
        uintptr_t info = ptr_at(p->owner + 0x260);
        return info && ptr_at(info + 8) == p->owner && (u32(info + 0xa8, 0) & 3) == 3;
    }
    if (p->kind == GATHER_INSECT) {
        if (p->insect_type == 32) {
            int variant = i32(p->owner + 0x1af4, -1), state = i32(p->owner + 0x1b18, -1);
            return i32(p->owner + 0x1af0, -1) == 32 && variant >= 1 && variant <= 5 &&
                   i32(p->owner + 0xbfc, -1) == 0 && u8(p->owner + 0x11b6, 1) == 0 && state != 4 && state != 5;
        }
        return u8(p->owner + 0x263c, 0) != 0;
    }
    uint32_t flags = u32(p->owner + 0x92c, UINT32_MAX), e14 = u32(p->owner + 0xe14, UINT32_MAX);
    if (u32(p->owner + 0xc, 0) != 8 || (flags & (0x800 | 0x2000)) ||
        i32(p->owner + 0xbfc, -1) != 0 || u8(p->owner + 0xda0, 1) != 0 ||
        !p->left || p->left == UINT32_MAX || (e14 & (0x2000 | 0x10)) ||
        u8(p->owner + 0x281, 1) == 1 || itemless(i32(p->owner + 0xdd0, 0)) ||
        u32(p->owner + 0x8d8, 0) == 0x84) return 0;
    /* Multi-gathering is restricted to the known finite gathering classes. */
    if (completing_manual && (!p->repeatable || !(e14 & 4) || (e14 & 0x400))) return 0;
    if (p->kind == GATHER_DROP && (u8(p->owner + 0x10f4, 1) || i32(p->owner + 0x10c8, 3) == 3)) return 0;
    return 1;
}
static int player_can_pick(void *player) {
    uintptr_t pl = (uintptr_t)player, system = g_singleton ? (uintptr_t)g_singleton(0) : 0;
    uintptr_t pad = ptr_at((uintptr_t)g_image + PAD_GLOBAL), hp = ptr_at(pl + 0x7630);
    if (!system || !pad || !hp || !ptr_at(pl + 0x14f8) || ptr_at(pl + PICK_CONTROLLER + 8) != pl ||
        !(f32(system + 0xb008, 1) <= 0) || !(f32(hp + 0x64, 0) > 0) ||
        (u32(pad + 0xe68, UINT32_MAX) & 2) || (u32(pad + 0xe88, UINT32_MAX) & 2) ||
        (u32(pl + 0x8954, UINT32_MAX) & 0x7000)) return 0;
    for (int i = 0; i < 5; ++i) if (i32(pl + 0x7b70 + i*4, 2) == 2) return 0;
    return 1;
}
static int category_enabled(const CrosshairSettings *s, GatherKind kind) {
    switch (kind) {
    case GATHER_POINT: return s->auto_pickup_gathering;
    case GATHER_DROP: return s->auto_pickup_drops;
    case GATHER_TRACE: return s->auto_pickup_tracks && g_trace_ready;
    case GATHER_INSECT: return s->auto_pickup_insects;
    default: return 0;
    }
}
static int find_userdata(uintptr_t *out);
static int item_free_slots(void) {
    uintptr_t u = 0;
    if (!find_userdata(&u)) return -1;
    int free_slots = 0;
    for (int i = 0; i < USERDATA_ITEM_SLOTS; ++i)
        if (i32(u + USERDATA_ITEM_OFF + (uintptr_t)i * 16 + 8, -1) == 0) ++free_slots;
    return free_slots;
}
static void set_request_reason(char *reason, size_t capacity, const char *format, ...) {
    if (!reason || capacity == 0) return;
    va_list ap;
    va_start(ap, format);
    _vsnprintf_s(reason, capacity, _TRUNCATE, format, ap);
    va_end(ap);
}
static int make_request(const GatherPoint *p, char *reason, size_t reason_size) {
    if (reason && reason_size) reason[0] = 0;
    if (!g_req || !valid_filler(p->filler)) {
        set_request_reason(reason, reason_size, "missing request buffer or invalid filler");
        return 0;
    }
    memset(g_req, 0, 0x28);
    *(uintptr_t*)(g_req + 0) = (uintptr_t)g_image + RQ2_VT;
    *(uintptr_t*)(g_req + 8) = p->owner;
    *(int*)(g_req + 0x10) = 0x21;
    *(int*)(g_req + 0x14) = 0x1f;
    *(int*)(g_req + 0x18) = 8;
    f_fill((void*)p->filler, g_req);
    int req_item = *(int*)(g_req + 0x1c), req_count = *(int*)(g_req + 0x20), req_kind = *(int*)(g_req + 0x18);
    unsigned char cannot = g_req[0x24];
    uintptr_t item_data = ptr_at((uintptr_t)g_image + ITEM_DATA_GLOBAL);
    if (*(uintptr_t*)(g_req + 8) != p->owner) {
        set_request_reason(reason, reason_size, "filler changed target item=%d count=%d", req_item, req_count);
        return 0;
    }
    if (cannot) {
        set_request_reason(reason, reason_size, "native cannot flag item=%d count=%d kind=%d", req_item, req_count, req_kind);
        return 0;
    }
    uint64_t head_index = (uint64_t)u32(p->owner + 0xd88, UINT32_MAX);
    uint64_t head_count = (uint64_t)u32(p->owner + 0xd90, 0);
    uint32_t lot_item = 0, lot_count = 0;
    if (head_index <= 15) {
        uintptr_t lot = p->owner + 0xcc8 + (uintptr_t)head_index * 12;
        lot_item = u32(lot, 0);
        lot_count = u32(lot + 4, 0);
    }
    int dynamic_item = u8(p->owner + 0xda0, 0) != 0 && ptr_at(p->owner + 0xda8) != 0;
    int item = dynamic_item ? -1 :
        (head_count && head_index <= 15 && lot_item && lot_count) ? (int)lot_item : i32(p->owner + 0xdd0, 0);
    if (item <= 0) item = req_item;
    int need = (u8(p->owner + 0xda0, 0) == 0 && head_count && head_index <= 15 && lot_item && lot_count)
        ? (int)lot_count : i32(p->owner + 0xdd8, 0);
    if (need <= 0) need = req_count;
    if (item <= 0 || itemless(item) || !item_data || (uint32_t)item >= u32(item_data + 0xb8, 0)) {
        set_request_reason(reason, reason_size, "invalid item=%d reqItem=%d reqCount=%d ownerCount=%d kind=%d",
            item, req_item, req_count, i32(p->owner + 0xdd8, -1), req_kind);
        return 0;
    }
    if (!f_can || !f_room || !f_count || !f_kind || !f_can(item)) {
        set_request_reason(reason, reason_size, "item not obtainable item=%d reqItem=%d reqCount=%d kind=%d",
            item, req_item, req_count, req_kind);
        return 0;
    }
    int have = f_count(item, 0), kind = f_kind(item, 0), room = f_room(item, 0);
    if (have > 0 && need > 0 && room < need) {
        set_request_reason(reason, reason_size, "partial stack item=%d pouch=%d need=%d room=%d kind=%d",
            item, have, need, room, kind);
        return 0;
    }
    uintptr_t item_array = ptr_at(item_data + 0xc8);
    uintptr_t item_entry = item_array ? ptr_at(item_array + (uintptr_t)item * 8) : 0;
    int item_type = item_entry ? i32(item_entry + 0xc, -1) : -1;
    if (have == 0 && room == 0 && kind >= 0 && kind <= 3 && item_type != 2 && item_type != 5) {
        int free_slots = item_free_slots();
        if (free_slots == 0) {
            set_request_reason(reason, reason_size, "pouch has no slot item=%d need=%d kind=%d type=%d",
                item, need, kind, item_type);
            return 0;
        }
    }
    if (have == 0 && kind == 0 && item_type != 2 && item_type != 5) {
        int free_slots = item_free_slots();
        if (free_slots >= 0 && free_slots < 2) {
            set_request_reason(reason, reason_size, "new item needs two pouch slots item=%d free=%d need=%d",
                item, free_slots, need);
            return 0;
        }
    }
    if (p->kind == GATHER_INSECT) {
        int right_item = p->insect_type == 32 ? (req_item >= 49 && req_item <= 53) : (req_item == 952 || req_item == 953);
        if (*(int*)(g_req + 0x10) != 7 || req_kind != 1 || !right_item) {
            set_request_reason(reason, reason_size, "unexpected insect request button=%d item=%d kind=%d",
                *(int*)(g_req + 0x10), req_item, req_kind);
            return 0;
        }
    }
    return 1;
}
/* A single request for a validated target. Automatic pickup never repeats this
 * over the prompt table. Only the manual-completion path can loop this call. */
static int pick_once(void *player, GatherPoint *p, char *reason, size_t reason_size) {
    uintptr_t pl = (uintptr_t)player, pop = pl + PICK_CONTROLLER;
    if (i32(pl + PICK_STATE, 2) == 2) {
        set_request_reason(reason, reason_size, "native pick state is already 2");
        return 0;
    }
    if (!make_request(p, reason, reason_size)) return 0;
    uint32_t before = u32(p->owner + 0xd9c, 0);
    f_set((void*)pop, g_req);
    int state = i32(pl + PICK_STATE, -1);
    uintptr_t target = ptr_at(pl + PICK_OWNER), active = ptr_at(pl + PICK_ACTIVE_OWNER);
    if (state != 1 || target != p->owner || active != p->owner) {
        set_request_reason(reason, reason_size,
            "set target rejected state=%d target=0x%llX active=0x%llX owner=0x%llX",
            state, (unsigned long long)target, (unsigned long long)active, (unsigned long long)p->owner);
        if (state == 1) f_cancel((void*)pop);
        return 0;
    }
    f_begin((void*)pop);
    state = i32(pl + PICK_STATE, -1);
    if (state != 2) {
        set_request_reason(reason, reason_size, "native begin rejected state=%d", state);
        f_cancel((void*)pop);
        return 0;
    }
    f_end((void*)pop);
    state = i32(pl + PICK_STATE, -1);
    if (state != 0) {
        set_request_reason(reason, reason_size, "native end rejected state=%d", state);
        f_cancel((void*)pop);
        return 0;
    }
    if (p->kind == GATHER_INSECT) {
        if (!point_available(p, 0)) return 1;
        set_request_reason(reason, reason_size, "insect request ended but point remains available");
        return 0;
    }
    uint32_t after = u32(p->owner + 0xd9c, UINT32_MAX);
    p->left = after;
    if (before > 0 && after == before - 1) return 1;
    set_request_reason(reason, reason_size, "native action made no count progress before=%u after=%u state=%d e14=0x%X",
        before, after, state, u32(p->owner + 0xe14, 0));
    return 0;
}
static int pick_trace(void *player, GatherPoint *p) {
    uintptr_t pl = (uintptr_t)player, pop = pl + PICK_CONTROLLER;
    uintptr_t system = g_singleton ? (uintptr_t)g_singleton(0) : 0;
    if (!g_trace_ready || i32(pl + TRACE_STATE, -1) != 1 ||
        ptr_at(pl + TRACE_OWNER) != p->owner || ptr_at(pl + TRACE_ACTIVE_OWNER) != p->owner ||
        !system || f32(system + 0xb00c, 1) > 0) return 0;
    uintptr_t info = ptr_at(p->owner + 0x260);
    if (!info || i32(info + 0x88, -1) == 1) return 0;
    f_trace_begin((void*)pop);
    if (i32(pl + TRACE_STATE, -1) != 2) return 0;
    f_trace_end(player);
    if (i32(pl + TRACE_STATE, -1) != 0) { f_trace_cancel((void*)pop); return 0; }
    info = ptr_at(p->owner + 0x260);
    return !info || (u32(info + 0xa8, 0) & 2) == 0;
}
static const char *point_block_reason(const GatherPoint *p) {
    uint32_t flags = u32(p->owner + 0x92c, UINT32_MAX), e14 = u32(p->owner + 0xe14, UINT32_MAX);
    uint8_t enabled = u8(p->component + 0x78, 0);
    int state = i32(p->owner + 0xc, -1), bfc = i32(p->owner + 0xbfc, -1);
    if (!p->left || p->left == UINT32_MAX) return "no finite gathers remain";
    if (enabled != 1) return "gather component disabled";
    if (state != 8) return "gather owner state is not 8";
    if ((flags & 0x800) || (flags & 0x2000)) return "native prompt flags block pickup";
    if (bfc != 0) return "gather point already taken";
    if (u8(p->owner + 0xda0, 1)) return "infinite gathering point";
    if (!(e14 & 4)) return "native gather-ready flag is off";
    if (e14 & 0x10) return "native first gather is still committing";
    if (e14 & 0x2000) return "native no-consume flag is set";
    if (e14 & 0x400) return "treasure hint point";
    if (itemless(i32(p->owner + 0xdd0, 0)) || u32(p->owner + 0x8d8, 0) == 0x84) return "point gives no item";
    return NULL;
}
static int manual_gather(CrosshairSettings *s, void *player, ULONGLONG now) {
    uintptr_t pl = (uintptr_t)player;
    int state = i32(pl + PICK_STATE, -1);
    int enabled = s->one_touch_enabled && (s->one_touch_gather_all || s->one_touch_mine_all);
    if (!enabled) { memset(&g_manual, 0, sizeof(g_manual)); return 0; }
    if (state == 1) {
        uintptr_t owner = ptr_at(pl + PICK_OWNER);
        GatherPoint p;
        if (owner && owner == ptr_at(pl + PICK_ACTIVE_OWNER) && find_gather_point(player, owner, &p) &&
            p.kind == GATHER_POINT && p.repeatable) {
            if (g_manual.phase != 2 || g_manual.owner != owner || g_manual.id != p.id) {
                g_manual = (ManualGather){pl, owner, p.id, p.left, now, 1};
            }
        } else if (g_manual.phase != 2) memset(&g_manual, 0, sizeof(g_manual));
    }
    if (state == 2) {
        uintptr_t owner = ptr_at(pl + PICK_ACTIVE_OWNER);
        GatherPoint p;
        if (!owner || owner != ptr_at(pl + PICK_OWNER) || !find_gather_point(player, owner, &p) ||
            p.kind != GATHER_POINT || !p.repeatable) {
            if (g_manual.phase != 2) memset(&g_manual, 0, sizeof(g_manual));
            return 0;
        }
        if (g_manual.phase != 2 || g_manual.owner != owner || g_manual.id != p.id || g_manual.player != pl) {
            uint32_t baseline = p.left;
            if (g_manual.phase == 1 && g_manual.owner == owner && g_manual.id == p.id &&
                g_manual.player == pl && now - g_manual.started < 3000) baseline = g_manual.before;
            g_manual = (ManualGather){pl, owner, p.id, baseline, now, 2};
            module_log_line("One-touch observed an actual native gathering action.");
        }
        return 1;
    }
    if (g_manual.phase != 2) return 0;
    ManualGather pending = g_manual;
    if (state == 1 && ptr_at(pl + PICK_OWNER) != pending.owner) {
        memset(&g_manual, 0, sizeof(g_manual));
        module_log_line("One-touch cancelled: the native prompt moved to a different target.");
        return 1;
    }
    if (pending.player != pl || now - pending.started > 15000) {
        memset(&g_manual, 0, sizeof(g_manual));
        module_log_line("One-touch cancelled: player changed or the native action expired.");
        return 1;
    }
    GatherPoint p;
    if (!find_gather_point(player, pending.owner, &p) || p.id != pending.id || p.kind != GATHER_POINT || !p.repeatable) {
        memset(&g_manual, 0, sizeof(g_manual));
        module_log_line("One-touch cancelled: the original target or entry id changed.");
        return 1;
    }
    if (p.left == pending.before) {
        /* The native action can release its player state before the point clears
         * its in-progress bit. Keep the same action pending briefly. */
        if (now - pending.started < 1200) return 1;
        memset(&g_manual, 0, sizeof(g_manual));
        module_log_line("One-touch cancelled: the native action did not consume a gather.");
        return 1;
    }
    if (p.left == UINT32_MAX || p.left + 1 != pending.before) {
        memset(&g_manual, 0, sizeof(g_manual));
        module_log_line("One-touch cancelled: gather count changed by more than one.");
        return 1;
    }
    const char *why = point_block_reason(&p);
    if (why && !strcmp(why, "native first gather is still committing") && now - pending.started < 2500) return 1;
    memset(&g_manual, 0, sizeof(g_manual));
    if (why || !player_can_pick(player)) {
        char msg[220];
        _snprintf_s(msg, sizeof(msg), _TRUNCATE, "One-touch stopped: class=%s id=%u left=%u reason=%s",
            p.name, p.id, p.left, why ? why : "player action currently blocks pickup");
        module_log_line(msg);
        return 1;
    }
    int extra = 0;
    while (extra < MAX_MANUAL_GATHERS - 1) {
        GatherPoint fresh;
        if (!find_gather_point(player, pending.owner, &fresh) || fresh.id != pending.id ||
            fresh.kind != GATHER_POINT || !fresh.repeatable) { why = "target changed during completion"; break; }
        why = point_block_reason(&fresh);
        if (why) break;
        char attempt_reason[180] = {0};
        if (!pick_once(player, &fresh, attempt_reason, sizeof(attempt_reason))) {
            why = attempt_reason[0] ? attempt_reason : "native request refused";
            break;
        }
        ++extra;
        p = fresh;
        p.left = u32(p.owner + 0xd9c, UINT32_MAX);
    }
    char msg[250];
    _snprintf_s(msg, sizeof(msg), _TRUNCATE,
        "One-touch completion: class=%s id=%u native_first=1 extra=%d left=%u stop=%s",
        p.name, p.id, extra, p.left, why ? why : "gather limit reached");
    module_log_line(msg);
    return 1;
}
static void restore_quick_animation(void) {
    if (!g_quick_animation.active) return;
    float current = f32(g_quick_animation.layer + 0x11c, NAN);
    if (isfinite(current) && isfinite(g_quick_animation.boosted) && fabsf(current - g_quick_animation.boosted) < 0.05f) {
        SIZE_T written = 0;
        WriteProcessMemory(GetCurrentProcess(), (void*)(g_quick_animation.layer + 0x11c),
            &g_quick_animation.base, sizeof(g_quick_animation.base), &written);
    }
    if (g_quick_animation.applied) module_log_line("Quick gathering animation restored.");
    g_quick_animation.active = 0;
    g_quick_animation.applied = 0;
    g_quick_animation.layer = 0;
    g_quick_animation.player = 0;
}
static void quick_gather_animation(CrosshairSettings *s, void *player, int focused, int quick_down) {
    if (!s->quick_gathering_enabled || !quick_down || !focused || !player ||
        i32((uintptr_t)player + PICK_STATE, -1) != 2) { restore_quick_animation(); return; }
    uintptr_t owner = ptr_at((uintptr_t)player + PICK_ACTIVE_OWNER);
    GatherPoint p;
    if (!owner || !find_gather_point(player, owner, &p) || p.kind != GATHER_POINT) {
        restore_quick_animation();
        return;
    }
    uintptr_t layer = ptr_at((uintptr_t)player + 0x468);
    MEMORY_BASIC_INFORMATION memory;
    if (!layer || VirtualQuery((void*)(layer + 0x11c), &memory, sizeof(memory)) != sizeof(memory) ||
        memory.State != MEM_COMMIT || (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
        restore_quick_animation(); return;
    }
    if (!g_quick_animation.active || g_quick_animation.layer != layer) {
        restore_quick_animation();
        float base = f32(layer + 0x11c, NAN);
        if (!isfinite(base) || base <= 0.0f || base > 16.0f) return;
        g_quick_animation = (QuickAnimation){layer, (uintptr_t)player, base, base * 2.5f, 1, 0};
        char msg[160];
        _snprintf_s(msg, sizeof(msg), _TRUNCATE, "Quick gathering animation armed: class=%s id=%u multiplier=2.5x", p.name, p.id);
        module_log_line(msg);
    }
}
void hunterlink_modules_animation_update(void *layer_ptr) {
    uintptr_t layer = (uintptr_t)layer_ptr;
    if (!layer || !g_quick_animation.active || layer != g_quick_animation.layer ||
        !g_quick_animation.player || i32(g_quick_animation.player + PICK_STATE, -1) != 2) return;
    SIZE_T written = 0;
    if (WriteProcessMemory(GetCurrentProcess(), (void*)(layer + 0x11c),
        &g_quick_animation.boosted, sizeof(g_quick_animation.boosted), &written) &&
        written == sizeof(g_quick_animation.boosted) && !g_quick_animation.applied) {
        g_quick_animation.applied = 1;
        module_log_line("Quick gathering animation applied at the native animation-layer update.");
    }
}
static void automatic_gather(CrosshairSettings *s, void *player, ULONGLONG now) {
    uintptr_t pl = (uintptr_t)player;
    if (!s->auto_pickup_enabled || now < g_next_scan) return;
    g_next_scan = now + 120;
    g_gather_reason = "waiting for native prompt";
    if (!player_can_pick(player)) { g_gather_reason = "gameplay or input busy"; return; }
    /* State 1 and its owner are written by the game's own prompt selector.
     * The selector applies its reach, height and action conditions first.
     * There is no radius search or fabricated target selection here. */
    uintptr_t selected = 0;
    int trace = 0;
    if (i32(pl + PICK_STATE, -1) == 1) selected = ptr_at(pl + PICK_OWNER);
    if (!selected && i32(pl + TRACE_STATE, -1) == 1) { selected = ptr_at(pl + TRACE_OWNER); trace = 1; }
    if (!selected) return;
    GatherPoint p;
    if (!find_gather_point(player, selected, &p) || ((p.kind == GATHER_TRACE) != trace)) {
        g_gather_reason = "native prompt is not an allowed pickup"; return;
    }
    if (!trace && ptr_at(pl + PICK_ACTIVE_OWNER) != selected) { g_gather_reason = "native prompt target changed"; return; }
    if (!u8(p.component + 0x79, 0)) { g_gather_reason = "native proximity flag is off"; return; }
    if (p.kind == GATHER_POINT && s->one_touch_enabled && (s->one_touch_gather_all || s->one_touch_mine_all)) {
        g_gather_reason = "manual gathering takes priority"; return;
    }
    if (!category_enabled(s, p.kind)) { g_gather_reason = "pickup category disabled"; return; }
    if (!point_available(&p, 0)) { g_gather_reason = "target unavailable or not finite loot"; return; }
    if (recent(p.id, now)) { g_gather_reason = "target cooldown"; return; }
    /* Reserve the cooldown even on refusal. A permanently unconsumable prompt
     * is never hammered every frame. All progress is checked after native calls. */
    mark_recent(p.id, now);
    char attempt_reason[180] = {0};
    int picked = trace ? pick_trace(player, &p) : pick_once(player, &p, attempt_reason, sizeof(attempt_reason));
    g_gather_reason = picked ? "picked current native prompt" : "native request refused or no progress";
    char msg[420];
    _snprintf_s(msg, sizeof(msg), _TRUNCATE,
        "Auto pickup: route=native_prompt class=%s id=%u distance=%.2fm picked=%d left=%u detail=%s",
        p.name, p.id, (double)p.distance, picked, p.left, attempt_reason[0] ? attempt_reason : (picked ? "ok" : "trace request failed"));
    module_log_line(msg);
}
static void update_gathering(CrosshairSettings *s, void *player, int focused, ULONGLONG now) {
    int stage = game_stage();
    if (!player || g_gather_player != (uintptr_t)player || g_gather_stage != stage || !focused || !field_ready()) {
        memset(&g_manual, 0, sizeof(g_manual));
        restore_quick_animation();
        memset(g_recent_expiry, 0, sizeof(g_recent_expiry));
        g_gather_player = (uintptr_t)player;
        g_gather_stage = stage;
        if (!player || !focused || !field_ready()) { g_gather_reason = "player, focus or field unavailable"; return; }
    }
    quick_gather_animation(s, player, focused, key_down(s->quick_gathering_vk));
    if (!manual_gather(s, player, now)) automatic_gather(s, player, now);
    if (now >= g_next_diag && (s->one_touch_enabled || s->auto_pickup_enabled)) {
        g_next_diag = now + 5000;
        char msg[280];
        _snprintf_s(msg, sizeof(msg), _TRUNCATE,
            "Gather status: mode=manual_then_same_target/auto_native_prompt pickState=%d traceState=%d manual=%d auto=%d reason=%s",
            i32((uintptr_t)player + PICK_STATE, -1), i32((uintptr_t)player + TRACE_STATE, -1),
            g_manual.owner != 0, s->auto_pickup_enabled, g_gather_reason);
        module_log_line(msg);
    }
}
static int find_userdata(uintptr_t *out){void *obj=g_singleton?g_singleton(3):NULL;if(!obj)return 0;int slot=i32((uintptr_t)obj+0xa0,-1);uintptr_t base=ptr_at((uintptr_t)obj+0xa8);if(slot<0||slot>2||!base)return 0;/* cUserData is large and stable. Find a candidate by validating 24 item slots. */for(uintptr_t size=0x40000;size<=0x60000;size+=0x10){uintptr_t u=base+(uintptr_t)slot*size;uintptr_t vt=0;int good=1;for(int i=0;i<USERDATA_ITEM_SLOTS;i++){uintptr_t p=u+USERDATA_ITEM_OFF+i*16, v=ptr_at(p);int id=i32(p+8,-1),cnt=i32(p+12,-1);if(!v||(vt&&v!=vt)||id<0||id>10000||cnt<0||cnt>9999){good=0;break;}vt=v;}if(good){*out=u;return 1;}}return 0;}
static int box_find(uintptr_t u,uintptr_t off,int id){for(int i=0;i<BOX_SLOTS;i++){uintptr_t p=u+off+i*16;if(i32(p+8,0)==id)return i;}return -1;}
static int box_add(uintptr_t u,uintptr_t off,int id,int count){if(id<=0||count<=0)return 0;int i=box_find(u,off,id);if(i<0)i=box_find(u,off,0);if(i<0)return 0;uintptr_t p=u+off+i*16;int have=i32(p+12,0),m=count>9999-have?9999-have:count;if(m<=0)return 0;if(i32(p+8,0)==0)memcpy((void*)(p+8),&id,4);have+=m;memcpy((void*)(p+12),&have,4);return m;}
static int box_take(uintptr_t u,uintptr_t off,int id,int count){if(id<=0||count<=0)return 0;int i=box_find(u,off,id);if(i<0)return 0;uintptr_t p=u+off+i*16;int have=i32(p+12,0),m=count<have?count:have;if(m<=0)return 0;have-=m;memcpy((void*)(p+12),&have,4);if(!have){int z=0;memcpy((void*)(p+8),&z,4);}return m;}
static int pouch_capture(uintptr_t u){if(i32(u+0x1F8D0,1)!=0||u8(u+0x2691A0,0)!=0)return 0;memcpy(g_item_snapshot,(void*)(u+USERDATA_ITEM_OFF),sizeof(g_item_snapshot));memcpy(g_ammo_snapshot,(void*)(u+USERDATA_AMMO_OFF),sizeof(g_ammo_snapshot));g_snapshot_valid=1;notice(L"[HunterLink] 已记录当前物品袋和弹药袋状态");return 1;}
static int reset_pouch(CrosshairSettings *s,uintptr_t u){if(!g_snapshot_valid||i32(u+0x1F8D0,1)!=0||u8(u+0x2691A0,0)!=0)return 0;int moved=0;for(int i=0;i<USERDATA_ITEM_SLOTS;i++){uintptr_t p=u+USERDATA_ITEM_OFF+i*16;int id=i32(p+8,0),cnt=i32(p+12,0),start=*(int*)(g_item_snapshot+i*16+12),sid=*(int*)(g_item_snapshot+i*16+8);if(id<=0||cnt<=0)continue;int keep=(id==sid&&start>0&&cnt<start)?cnt:start;if(!s->pouch_send_extras&&id==sid)keep=cnt;int extra=cnt-keep;if(extra>0){int m=box_add(u,BOX_ITEM_OFF,id,extra);if(m){int left=cnt-m;memcpy((void*)(p+12),&left,4);if(!left){int z=0;memcpy((void*)(p+8),&z,4);}moved+=m;}}if(s->pouch_refill&&sid==id&&cnt<start){int got=box_take(u,BOX_ITEM_OFF,id,start-cnt);int now=cnt+got;memcpy((void*)(p+12),&now,4);moved+=got;}}if(s->pouch_ammo)for(int i=0;i<USERDATA_AMMO_SLOTS;i++){uintptr_t p=u+USERDATA_AMMO_OFF+i*16;int id=i32(p+8,0),cnt=i32(p+12,0),sid=*(int*)(g_ammo_snapshot+i*16+8),start=*(int*)(g_ammo_snapshot+i*16+12);if(id==sid&&cnt<start){int got=box_take(u,BOX_AMMO_OFF,id,start-cnt);int now=cnt+got;memcpy((void*)(p+12),&now,4);moved+=got;}}return moved;}
void hunterlink_modules_init(unsigned char *image, SIZE_T image_size, HunterLinkSingletonFn singleton,
    HunterLinkPlayerFn player, HunterLinkNoticeFn notice_fn, HunterLinkLogFn log_fn) {
    g_image = image;
    g_image_size = image_size;
    g_singleton = singleton;
    g_player_fn = player;
    g_notice = notice_fn;
    g_log = log_fn;
    int stamp_ok = timestamp_ok(), rva_ok = in_image((uintptr_t)image + RQ_SET_PICK, 32);
    int sig_ok = rva_ok && function_signatures_ok();
    g_ready = stamp_ok && rva_ok && sig_ok;
    if (!g_ready) {
        char msg[180];
        _snprintf_s(msg, sizeof(msg), _TRUNCATE, "Native modules disabled: timestamp=%d rva=%d signatures=%d.", stamp_ok, rva_ok, sig_ok);
        module_log_line(msg);
        return;
    }
    f_set = (SetPickFn)(image + RQ_SET_PICK);
    f_begin = (VoidObjFn)(image + RQ_BEGIN_PICK);
    f_end = (VoidObjFn)(image + RQ_END_PICK);
    f_cancel = (VoidObjFn)(image + RQ_CANCEL_PICK);
    f_fill = (FillFn)(image + RQ_FILL);
    f_can = (CanFn)(image + RQ_ITEM_CAN);
    f_count = (Int2Fn)(image + RQ_ITEM_COUNT);
    f_kind = (Int2Fn)(image + RQ_ITEM_KIND);
    f_room = (Int2Fn)(image + ITEM_ROOM);
    static const unsigned char trace_begin[] = {0x40,0x53,0x48,0x83,0xEC,0x40,0x83,0xB9,0x3C,0x02,0x00,0x00,0x00,0x48,0x8B,0xD9};
    static const unsigned char trace_end[] = {0x40,0x57,0x48,0x83,0xEC,0x50,0x48,0x8B,0xF9,0x48,0x8B,0x89,0xE0,0x7A,0x00,0x00};
    static const unsigned char trace_cancel[] = {0x40,0x53,0x48,0x83,0xEC,0x20,0x83,0xB9,0x3C,0x02,0x00,0x00,0x02,0x48,0x8B,0xD9};
    g_trace_ready = bytes_at(TRACE_BEGIN, trace_begin, sizeof(trace_begin)) &&
        bytes_at(TRACE_END, trace_end, sizeof(trace_end)) && bytes_at(TRACE_CANCEL, trace_cancel, sizeof(trace_cancel));
    if (g_trace_ready) {
        f_trace_begin = (VoidObjFn)(image + TRACE_BEGIN);
        f_trace_end = (VoidObjFn)(image + TRACE_END);
        f_trace_cancel = (VoidObjFn)(image + TRACE_CANCEL);
    } else module_log_line("Track pickup disabled: native trace function signatures differ.");
    g_req = VirtualAlloc(NULL, 0x28, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_req) {
        g_ready = 0;
        module_log_line("Native modules disabled: request buffer allocation failed.");
        return;
    }
    if (GetModuleHandleW(L"quick_gathering.dll"))
        module_log_line("External quick_gathering.dll detected. Its input handling may affect gathering independently of HunterLink.");
    module_log_line("Gathering policy v5: bones and validated multi-use nodes use the native completion path; E speed applies at animation update; every refusal records its exact native reason.");
    module_log_line("Native gathering, pickup and pouch modules initialized for build 421810.");
}
int hunterlink_modules_ready(void) { return g_ready && g_req != NULL; }
void hunterlink_modules_update(CrosshairSettings *s, void *player, int focused) {
    if (!hunterlink_modules_ready() || !s) return;
    ULONGLONG now = GetTickCount64();
    int one = key_down(s->one_touch_vk), auto_key = key_down(s->auto_pickup_vk), pouch = key_down(s->pouch_vk);
    if (focused && one && !g_was_one) {
        s->one_touch_enabled = !s->one_touch_enabled;
        notice(s->one_touch_enabled ? s->message_one_touch : L"[HunterLink] 一触采集已关闭");
        module_log_line(s->one_touch_enabled ? "Runtime toggle: one_touch=1" : "Runtime toggle: one_touch=0");
    }
    if (focused && auto_key && !g_was_auto) {
        s->auto_pickup_enabled = !s->auto_pickup_enabled;
        notice(s->auto_pickup_enabled ? s->message_auto_pickup : L"[HunterLink] 自动拾取已关闭");
        module_log_line(s->auto_pickup_enabled ? "Runtime toggle: auto_pickup=1" : "Runtime toggle: auto_pickup=0");
    }
    g_was_one = one;
    g_was_auto = auto_key;
    if (now >= g_next_heartbeat) {
        g_next_heartbeat = now + 5000;
        char hb[240];
        _snprintf_s(hb, sizeof(hb), _TRUNCATE,
            "Native module heartbeat: policy=2 stage=%d focused=%d player=%p ready=%d one_touch=%d auto_pickup=%d playerState=%d",
            game_stage(), focused, player, hunterlink_modules_ready(), s->one_touch_enabled,
            s->auto_pickup_enabled, player ? i32((uintptr_t)player + PICK_STATE, -1) : -1);
        module_log_line(hb);
    }
    update_gathering(s, player, focused, now);
    int pouch_pressed = pouch && !g_was_pouch;
    g_was_pouch = pouch;
    if (!player || !focused || !field_ready()) return;
    if (s->pouch_enabled) {
        uintptr_t u;
        if (find_userdata(&u)) {
            int stage = game_stage();
            if (stage != g_snapshot_stage) { g_snapshot_stage = stage; g_snapshot_valid = 0; }
            if (!g_snapshot_valid) pouch_capture(u);
            if (pouch_pressed) {
                if (key_down(VK_CONTROL)) pouch_capture(u);
                else {
                    int moved = reset_pouch(s, u);
                    wchar_t msg[180];
                    if (moved) swprintf(msg, 180, L"[HunterLink] 已恢复出发时物品袋和弹药袋，移动 %d 个物品", moved);
                    else swprintf(msg, 180, L"[HunterLink] 物品袋已恢复，或没有可移动的物品");
                    notice(msg);
                }
            }
        }
    }
}
