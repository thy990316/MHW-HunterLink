/* Executes the production gathering paths with an in-memory fake game world.
 * No real game process, simulated key input or inventory writes are involved. */
#include "../src/native_modules.c"
#include <stdlib.h>

static int failures, calls_set, calls_begin, calls_end, calls_fill, calls_trace;
static int refuse_request, room_left, no_progress, delay_native_clear, fill_item_override, fill_count_override;
static unsigned char *pl, *gm, *other, *manager, *system_obj, *area_obj, *pad_obj, *hp_obj, *item_data, *anim_layer;
static uintptr_t dti_next;
static CrosshairSettings settings;
#define CHECK(n,e) do { if(e) printf("PASS %s\n",n); else { printf("FAIL %s\n",n); ++failures; } } while(0)
static void putptr(uintptr_t dst, uintptr_t value) { memcpy((void*)dst, &value, 8); }
static void put32(uintptr_t dst, uint32_t value) { memcpy((void*)dst, &value, 4); }
static void putfloat(uintptr_t dst, float value) { memcpy((void*)dst, &value, 4); }
static void *fake_singleton(size_t index) { return index == 0 ? system_obj : index == 4 ? area_obj : NULL; }
static unsigned char __fastcall fake_can(int item) { (void)item; return room_left > 0; }
static int __fastcall fake_room(int item,int mode) { (void)item; (void)mode; return room_left; }
static int __fastcall fake_count(int item,int mode) { (void)item; (void)mode; return 0; }
static int __fastcall fake_kind(int item,int mode) { (void)item; (void)mode; return 2; }
static void __fastcall fake_fill(void *filler, void *request) {
    (void)filler; ++calls_fill;
    unsigned char *r = request;
    uintptr_t owner = *(uintptr_t*)(r + 8);
    *(int*)(r + 0x1c) = fill_item_override >= 0 ? fill_item_override : i32(owner + 0xdd0, 0);
    *(int*)(r + 0x20) = fill_count_override >= 0 ? fill_count_override : 1;
    r[0x24] = (unsigned char)refuse_request;
    if (i32(owner + 0x1af0, 0) == 32) { *(int*)(r + 0x10) = 7; *(int*)(r + 0x18) = 1; }
}
static void __fastcall fake_set(void *controller, void *request) {
    (void)controller; ++calls_set;
    uintptr_t owner = *(uintptr_t*)((unsigned char*)request + 8);
    putptr((uintptr_t)pl + PICK_OWNER, owner);
    putptr((uintptr_t)pl + PICK_ACTIVE_OWNER, owner);
    put32((uintptr_t)pl + PICK_STATE, 1);
}
static void __fastcall fake_begin(void *controller) {
    (void)controller; ++calls_begin;
    uintptr_t owner = ptr_at((uintptr_t)pl + PICK_ACTIVE_OWNER);
    put32((uintptr_t)pl + PICK_STATE, 2);
    put32(owner + 0xe14, u32(owner + 0xe14, 0) | 0x10);
}
static void __fastcall fake_end(void *controller) {
    (void)controller; ++calls_end;
    uintptr_t owner = ptr_at((uintptr_t)pl + PICK_ACTIVE_OWNER);
    if (!no_progress) {
        uint32_t left = u32(owner + 0xd9c, 0);
        if (left) put32(owner + 0xd9c, left - 1);
        if (left == 1) *(unsigned char*)(owner + 0x4f8) = 0;
        if (i32(owner + 0x1af0, 0) == 32) *(unsigned char*)(owner + 0x11b6) = 1;
    }
    if (!delay_native_clear) put32(owner + 0xe14, u32(owner + 0xe14, 0) & ~0x10u);
    put32((uintptr_t)pl + PICK_STATE, 0);
}
static void __fastcall fake_cancel(void *controller) { (void)controller; put32((uintptr_t)pl + PICK_STATE, 0); }
static void __fastcall fake_trace_begin(void *controller) { (void)controller; put32((uintptr_t)pl + TRACE_STATE, 2); }
static void __fastcall fake_trace_end(void *player) {
    (void)player; ++calls_trace;
    uintptr_t owner = ptr_at((uintptr_t)pl + TRACE_ACTIVE_OWNER), info = ptr_at(owner + 0x260);
    put32(info + 0xa8, 1);
    put32((uintptr_t)pl + TRACE_STATE, 0);
}
static void __fastcall fake_trace_cancel(void *controller) { (void)controller; put32((uintptr_t)pl + TRACE_STATE, 0); }
static void typeinfo(uintptr_t vt, const char *name, int is_gm, uintptr_t handler, uintptr_t fill) {
    uintptr_t dti = (uintptr_t)g_image + dti_next, fn = dti + 0x80, text = dti + 0x100;
    dti_next += 0x200;
    int32_t disp = (int32_t)(dti - (fn + 7));
    unsigned char code[8] = {0x48,0x8d,0x05,0,0,0,0,0xc3};
    memcpy(code + 3, &disp, 4); memcpy((void*)fn, code, 8);
    strcpy((char*)text, name);
    putptr(dti + 8, text); putptr(dti + 0x20, 0); put32(dti + 0x34, is_gm ? 0x6BB98A66 : 0x11223344);
    putptr(vt + 0x20, fn); putptr(vt + 0xa0, handler); putptr(vt + 0x1f8, fill);
}
static void entry(int index, unsigned char *owner, uint32_t id, const char *name, GatherKind kind) {
    uintptr_t point_vt = !strcmp(name,"uGm000_005") ? 0x31F79D8 : !strcmp(name,"uGm000_040") ? 0x31F7D30 : !strcmp(name,"uGm000_211") ? 0x2F9AB70 : !strcmp(name,"uGm000_500") ? 0x2F9C420 : 0x3454890;
    uintptr_t vt = (uintptr_t)g_image + (kind == GATHER_TRACE ? TRACE_VTABLE : kind == GATHER_POINT ? point_vt : kind == GATHER_INSECT ? 0x3040000 : 0x3050000);
    uintptr_t handler = (uintptr_t)g_image + (kind == GATHER_INSECT ? 0x1BF1C70 : kind == GATHER_DROP ? GM_DROP_HANDLER : GM_HANDLER);
    uintptr_t fill = (uintptr_t)g_image + (kind == GATHER_INSECT ? 0x1BF1AE0 : GM_FILL);
    typeinfo(vt, name, kind == GATHER_POINT || kind == GATHER_DROP, handler, fill);
    putptr((uintptr_t)owner, vt); put32((uintptr_t)owner + 0xc, 8);
    uintptr_t comp = (uintptr_t)owner + (kind == GATHER_TRACE ? 0x290 : 0x480);
    putptr(comp + 8, (uintptr_t)owner); put32(comp + 0x70, id); *(unsigned char*)(comp + 0x78) = 1; *(unsigned char*)(comp + 0x79) = 1;
    putfloat(comp + 0x50, 100);
    put32((uintptr_t)owner + 0xdd0, kind == GATHER_INSECT ? 49 : 100);
    put32((uintptr_t)owner + 0xd9c, 4); put32((uintptr_t)owner + 0xe14, 4);
    uintptr_t e = (uintptr_t)manager + POP_ENTRY_BASE + (uintptr_t)index * POP_ENTRY_SIZE;
    putptr(e + 0x40, (uintptr_t)owner); putptr(e + 0x38, kind == GATHER_TRACE ? 0 : (uintptr_t)owner + 0x600);
    uintptr_t fv = (uintptr_t)g_image + 0x3080000;
    putptr((uintptr_t)owner + 0x600, fv); putptr(fv + 0x10, (uintptr_t)g_image + RQ_FILL);
    put32(e + 0x80, kind == GATHER_INSECT ? 7 : 8); put32(e + 0x88, kind == GATHER_TRACE ? 4 : 2); put32(e + 0x8c, id);
    if (u32((uintptr_t)manager + POP_COUNT_OFF, 0) <= (uint32_t)index) put32((uintptr_t)manager + POP_COUNT_OFF, (uint32_t)index + 1);
    if (kind == GATHER_INSECT) { put32((uintptr_t)owner + 0x1af0, 32); put32((uintptr_t)owner + 0x1af4, 1); }
    if (kind == GATHER_TRACE) {
        putptr((uintptr_t)owner + 0x260, (uintptr_t)owner + 0x1000);
        putptr((uintptr_t)owner + 0x1008, (uintptr_t)owner); put32((uintptr_t)owner + 0x10a8, 3);
    }
}
static void setup(void) {
    memset(pl, 0, 0xa000); memset(gm, 0, 0x3000); memset(other, 0, 0x3000);
    memset(manager, 0, 0x3aa00); memset(system_obj, 0, 0xb100); memset(area_obj, 0, 0xd400);
    memset(pad_obj, 0, 0xf00); memset(anim_layer,0,0x200); memset(&g_manual, 0, sizeof(g_manual)); memset(&g_quick_animation,0,sizeof(g_quick_animation));
    memset(g_recent_expiry, 0, sizeof(g_recent_expiry));
    memset(&settings, 0, sizeof(settings));
    settings.one_touch_gather_all = settings.one_touch_mine_all = 1;
    settings.auto_pickup_gathering = settings.auto_pickup_drops = settings.auto_pickup_tracks = settings.auto_pickup_insects = 1;
    g_gather_player = (uintptr_t)pl; g_gather_stage = 103; g_next_scan = 0; g_next_diag = 1000000;
    calls_set = calls_begin = calls_end = calls_fill = calls_trace = 0;
    refuse_request = no_progress = delay_native_clear = 0; fill_item_override = fill_count_override = -1; room_left = 100;
    dti_next = 0x20000;
    putptr((uintptr_t)g_image + POP_RVA, (uintptr_t)manager);
    putptr((uintptr_t)g_image + PAD_GLOBAL, (uintptr_t)pad_obj);
    putptr((uintptr_t)g_image + ITEM_DATA_GLOBAL, (uintptr_t)item_data); put32((uintptr_t)item_data + 0xb8, 10000);
    putptr((uintptr_t)pl + PICK_CONTROLLER + 8, (uintptr_t)pl);
    putptr((uintptr_t)pl + 0x14f8, (uintptr_t)pl + 0x9000);
    putptr((uintptr_t)pl + 0x7630, (uintptr_t)hp_obj); putfloat((uintptr_t)hp_obj + 0x64, 100); putptr((uintptr_t)pl+0x468,(uintptr_t)anim_layer); putfloat((uintptr_t)anim_layer+0x11c,1.0f);
    put32((uintptr_t)area_obj + AREA_STAGE_OFF, 103);
    g_singleton = fake_singleton; g_ready = g_trace_ready = 1;
    f_set = fake_set; f_begin = fake_begin; f_end = fake_end; f_cancel = fake_cancel;
    f_fill = fake_fill; f_can = fake_can; f_room = fake_room; f_count = fake_count; f_kind = fake_kind;
    f_trace_begin = fake_trace_begin; f_trace_end = fake_trace_end; f_trace_cancel = fake_trace_cancel;
    entry(0, gm, 101, "uGm000", GATHER_POINT);
}
static void prompt(unsigned char *owner, int state) {
    putptr((uintptr_t)pl + PICK_OWNER, (uintptr_t)owner);
    putptr((uintptr_t)pl + PICK_ACTIVE_OWNER, (uintptr_t)owner);
    put32((uintptr_t)pl + PICK_STATE, (uint32_t)state);
}
static void tick(ULONGLONG now) { update_gathering(&settings, pl, 1, now); }
static void first_harvest(void) { fake_end(pl + PICK_CONTROLLER); calls_end = 0; }
int main(void) {
    g_image_size = 0x5600000;
    g_image = VirtualAlloc(NULL, g_image_size, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE);
    pl = calloc(1,0xa000); gm = calloc(1,0x3000); other = calloc(1,0x3000); manager = calloc(1,0x3aa00);
    system_obj = calloc(1,0xb100); area_obj = calloc(1,0xd400); pad_obj = calloc(1,0xf00);
    hp_obj = calloc(1,0x100); item_data = calloc(1,0x200); g_req = calloc(1,0x28); anim_layer=calloc(1,0x200);
    if (!g_image || !pl || !gm || !other || !manager || !system_obj || !area_obj || !pad_obj || !hp_obj || !item_data || !g_req || !anim_layer) return 2;

    setup(); settings.one_touch_enabled=1; prompt(gm,1); tick(1000);
    CHECK("one-touch never gathers from a displayed prompt alone", !calls_set && !calls_begin && !calls_end && g_manual.phase==1);
    prompt(gm,0); tick(1200);
    CHECK("one-touch never gathers while walking near an idle target", !calls_set && !calls_end);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000);
    CHECK("native first animation is left untouched", !calls_set && !calls_begin && !calls_end && g_manual.owner==(uintptr_t)gm);
    first_harvest(); tick(1100);
    CHECK("one native harvest completes only the same target remaining three gathers", calls_set==3 && calls_end==3 && u32((uintptr_t)gm+0xd9c,99)==0);
    tick(1300);
    CHECK("manual completion cannot retrigger without a new native action", calls_set==3);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); prompt(gm,0); tick(1100);
    CHECK("cancelled animation with no awarded item cannot collect anything", !calls_set && u32((uintptr_t)gm+0xd9c,0)==4);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); prompt(other,1); tick(1100);
    CHECK("manual target switch cancels completion", !calls_set);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); put32((uintptr_t)manager+POP_ENTRY_BASE+0x8c,102); tick(1100);
    CHECK("recycled entry identity cancels manual completion", !calls_set);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); put32((uintptr_t)area_obj+AREA_STAGE_OFF,104); tick(1100);
    CHECK("stage change clears pending manual completion", !calls_set && !g_manual.owner);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); update_gathering(&settings,pl,0,1100); tick(1300);
    CHECK("opening panel or losing focus clears pending manual action", !calls_set && !g_manual.owner);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); tick(17000);
    CHECK("expired manual action cannot run later", !calls_set);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); settings.one_touch_enabled=0; tick(1100);
    CHECK("disabling one-touch cancels its pending action", !calls_set);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); no_progress=1; tick(1100); tick(2300);
    CHECK("zero-progress completion attempt never removes additional loot", calls_set==1 && calls_end==1 && u32((uintptr_t)gm+0xd9c,0)==3);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); put32((uintptr_t)gm+0xe14,u32((uintptr_t)gm+0xe14,0)|0x10); delay_native_clear=1; first_harvest(); tick(1100);
    CHECK("one-touch waits while the native point is still committing", calls_set==0 && g_manual.phase==2);
    delay_native_clear=0;put32((uintptr_t)gm+0xe14,u32((uintptr_t)gm+0xe14,0)&~0x10u);tick(1200);
    CHECK("one-touch retries after the native commit flag clears", calls_set==3 && u32((uintptr_t)gm+0xd9c,0)==0);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); refuse_request=1; tick(1100);
    CHECK("native cannot-take flag stops remaining gathers", !calls_set);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); first_harvest(); room_left=0; tick(1100);
    CHECK("full pouch does not consume remaining gathers", !calls_set && u32((uintptr_t)gm+0xd9c,0)==3);
    setup(); settings.one_touch_enabled=1; entry(1,other,102,"uGm000",GATHER_POINT); prompt(gm,2); tick(1000); first_harvest(); tick(1100);
    CHECK("one-touch leaves a second nearby plant completely untouched", calls_set==3 && u32((uintptr_t)other+0xd9c,0)==4);
    setup(); settings.quick_gathering_enabled=1; prompt(gm,2); quick_gather_animation(&settings,pl,1,1);
    CHECK("E arms speed only during the current validated gather animation", g_quick_animation.active && fabsf(f32((uintptr_t)anim_layer+0x11c,0)-1.0f)<0.001f && calls_set==0 && calls_end==0);
    hunterlink_modules_animation_update(anim_layer);
    CHECK("animation-layer update applies E acceleration", fabsf(f32((uintptr_t)anim_layer+0x11c,0)-2.5f)<0.001f && g_quick_animation.applied);
    quick_gather_animation(&settings,pl,1,0);
    CHECK("releasing E restores the native animation speed", fabsf(f32((uintptr_t)anim_layer+0x11c,0)-1.0f)<0.001f && calls_set==0 && calls_end==0);
    setup(); settings.quick_gathering_enabled=1; prompt(gm,1); quick_gather_animation(&settings,pl,1,1);
    CHECK("E near a prompt does not start gathering or change its animation", !calls_set && !calls_end && fabsf(f32((uintptr_t)anim_layer+0x11c,0)-1.0f)<0.001f);
    setup(); settings.quick_gathering_enabled=1; prompt(gm,2); entry(0,gm,101,"uGm000_014",GATHER_DROP); prompt(gm,2); quick_gather_animation(&settings,pl,1,1);
    CHECK("E acceleration only targets a validated gathering point", !g_quick_animation.active && calls_set==0);
    setup(); settings.quick_gathering_enabled=1; settings.one_touch_enabled=0; prompt(gm,2); quick_gather_animation(&settings,pl,1,1); tick(1000);
    CHECK("E acceleration never consumes additional gathers", calls_set==0 && calls_end==0 && u32((uintptr_t)gm+0xd9c,0)==4);
    setup(); settings.one_touch_enabled=1; prompt(gm,1); tick(900); prompt(gm,2); tick(1000); first_harvest(); tick(1100);
    CHECK("one-touch uses the last native prompt count as its baseline", calls_set==3 && calls_end==3 && u32((uintptr_t)gm+0xd9c,0)==0);
    const char *multi_classes[]={"uGm000","uGm000_005","uGm000_040","uGm000_211","uGm000_500"};
    for(size_t ci=0;ci<sizeof(multi_classes)/sizeof(multi_classes[0]);++ci){
        setup();settings.one_touch_enabled=1;entry(0,gm,101,multi_classes[ci],GATHER_POINT);prompt(gm,1);tick(900);prompt(gm,2);tick(1000);first_harvest();tick(1100);
        const char *label = !strcmp(multi_classes[ci],"uGm000_005") ? "bone-pile class uGm000_005" : multi_classes[ci];
        CHECK(label,calls_set==3&&calls_end==3&&u32((uintptr_t)gm+0xd9c,0)==0);
    }
    setup(); settings.one_touch_enabled=1; *(gm+0x281)=1; prompt(gm,1); tick(900); prompt(gm,2); tick(1000); first_harvest(); tick(1100);
    CHECK("one-touch does not reject a finite native request based on the ammo byte alone", calls_set==3 && calls_end==3 && u32((uintptr_t)gm+0xd9c,0)==0);
    setup(); settings.one_touch_enabled=1; fill_count_override=0; put32((uintptr_t)gm+0xdd8,1);
    prompt(gm,1);tick(900);prompt(gm,2);tick(1000);first_harvest();tick(1100);
    CHECK("zero filler count falls back to the native point item count",calls_set==3&&calls_end==3&&u32((uintptr_t)gm+0xd9c,0)==0);

    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); tick(1000);
    CHECK("auto pickup processes the current native prompt once", calls_set==1 && calls_end==1 && u32((uintptr_t)gm+0xd9c,0)==3);
    setup(); settings.auto_pickup_enabled=1; entry(1,other,102,"uGm000",GATHER_POINT); putfloat((uintptr_t)other+0x4d0,15000); prompt(gm,1); tick(1000);
    CHECK("far table entries are never selected by auto pickup", calls_set==1 && u32((uintptr_t)other+0xd9c,0)==4);
    setup(); settings.auto_pickup_enabled=1; putfloat((uintptr_t)gm+0x4d0,15000); tick(1000);
    CHECK("distance alone never authorizes pickup without native prompt", !calls_set && !calls_fill);
    setup(); settings.auto_pickup_enabled=1; settings.auto_pickup_gathering=0; prompt(gm,1); tick(1000);
    CHECK("gathering category switch is enforced", !calls_set && !calls_fill);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); putptr((uintptr_t)pl+PICK_ACTIVE_OWNER,(uintptr_t)other); tick(1000);
    CHECK("mismatched native prompt owners are rejected", !calls_set);
    setup(); settings.auto_pickup_enabled=1; entry(0,gm,101,"uCampTent",GATHER_NONE); prompt(gm,1); tick(1000);
    CHECK("camp tent prompt is rejected before any filler or native pickup call", !calls_fill && !calls_set);
    setup(); settings.auto_pickup_enabled=1; entry(0,gm,101,"uPlayer",GATHER_NONE); prompt(gm,1); tick(1000);
    CHECK("unknown interaction class is left entirely to the game", !calls_fill && !calls_set);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); put32((uintptr_t)gm+0xdd0,0); tick(1000);
    CHECK("non-loot request with no item cannot be activated", !calls_set);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); *(gm+0xda0)=1; tick(1000);
    CHECK("infinite interactions cannot be auto activated", !calls_set && !calls_fill);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); *(gm+0x4f8)=0; tick(1000);
    CHECK("disabled or depleted prompt cannot be activated", !calls_set);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); put32((uintptr_t)pad_obj+0xe68,2); tick(1000);
    CHECK("game menu input lock blocks automatic gathering", !calls_set);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,2); tick(1000);
    CHECK("auto pickup does not overwrite a native running animation", !calls_set);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); refuse_request=1; tick(1000); tick(1200);
    CHECK("refused target is cooled down instead of hammered every frame", !calls_set && calls_fill==1);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); putfloat((uintptr_t)gm+0x4d0,NAN); tick(1000);
    CHECK("invalid target coordinates cannot authorize pickup", !calls_set);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); put32((uintptr_t)gm+0x4f0,999); tick(1000);
    CHECK("mismatched component identity is rejected", !calls_set);
    setup(); settings.auto_pickup_enabled=1; entry(0,gm,101,"uGm000_014",GATHER_DROP); prompt(gm,1); settings.auto_pickup_drops=0; tick(1000);
    CHECK("monster drop category switch is enforced", !calls_set);
    settings.auto_pickup_drops=1; tick(1200);
    CHECK("recognized monster drop is picked only from its native prompt", calls_set==1);
    setup(); settings.auto_pickup_enabled=1; entry(0,gm,101,"uAnimal032",GATHER_INSECT); prompt(gm,1); tick(1000);
    CHECK("known insect spot uses its validated native item request", calls_set==1);
    setup(); settings.auto_pickup_enabled=1; entry(0,gm,101,"uAnimal032",GATHER_INSECT); prompt(gm,1); settings.auto_pickup_insects=0; tick(1000);
    CHECK("insect category switch is enforced", !calls_set);
    setup(); settings.auto_pickup_enabled=1; entry(0,gm,101,"uReactTrace",GATHER_TRACE); put32((uintptr_t)pl+TRACE_STATE,1); putptr((uintptr_t)pl+TRACE_OWNER,(uintptr_t)gm); putptr((uintptr_t)pl+TRACE_ACTIVE_OWNER,(uintptr_t)gm); tick(1000);
    CHECK("track pickup acts only on the native chosen track", calls_trace==1 && !calls_set);
    setup(); settings.auto_pickup_enabled=1; settings.auto_pickup_tracks=0; entry(0,gm,101,"uReactTrace",GATHER_TRACE); put32((uintptr_t)pl+TRACE_STATE,1); putptr((uintptr_t)pl+TRACE_OWNER,(uintptr_t)gm); putptr((uintptr_t)pl+TRACE_ACTIVE_OWNER,(uintptr_t)gm); tick(1000);
    CHECK("track category switch is enforced", !calls_trace);
    setup(); settings.auto_pickup_enabled=1; settings.one_touch_enabled=1; prompt(gm,1); tick(1000);
    CHECK("one-touch takes priority for gathering points when both modules are enabled", !calls_set && !calls_end && g_manual.phase==1);
    prompt(gm,2); tick(1100); first_harvest(); tick(1200);
    CHECK("both modules enabled still preserve the manual first animation", calls_set==3 && calls_end==3);
    setup(); settings.auto_pickup_enabled=1; settings.one_touch_enabled=1; entry(0,gm,101,"uGm000_014",GATHER_DROP); prompt(gm,1); tick(1000);
    CHECK("manual priority does not suppress automatic monster drops", calls_set==1);
    setup(); settings.auto_pickup_enabled=1; prompt(gm,1); *(gm+0x4f9)=0; tick(1000);
    CHECK("stale native prompt outside native proximity is rejected", !calls_fill && !calls_set);
    setup(); settings.one_touch_enabled=1; prompt(gm,2); tick(1000); put32((uintptr_t)gm+0xd9c,2); prompt(gm,0); tick(1100);
    CHECK("unexpected multi-consume progress cancels manual completion", !calls_set);

    printf("Gathering regression failures: %d\n",failures);
    return failures ? 1 : 0;
}
