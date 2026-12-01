/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal (the fm1-base template this began as) and monster (the cats) */
/* POCKET CATULATOR: a synth that only makes cat noises. The sound is cat_engine.c (its own -O2 unit); this file is the cats, the
 * four screens (FOOD, SCRATCH, SHELF, ROOM), the controls and the drawing. Nothing on the screen is a synth word:
 * docs/MANUAL.md says what each control really does. Part of the unity build (device/unity.c, host/plat_host.c),
 * after the platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"
#include "cat_engine.h"

/* -------------------------------------------------------------------- cats --- */
#define SET_MAGIC 0x31474F4Du            /* "MOG1" (its first name was MOGGY; kept, or saved cats would be lost): the
                                          * saved cats; another magic loads the eight it comes with */
#define NCATS 8u
typedef struct {                         /* one cat: everything the four screens set */
    uint8_t who, zone, amt[NZONE], tin[2], fill[2], room, far, door;
    int8_t octave;                       /* -2 .. +2: which floor of the house */
    uint8_t breed;                       /* BREED_*; this byte was a spare 0 before there were breeds: a cat saved then
                                          * is a moggy */
} cat_t;
typedef struct {
    uint32_t magic;
    uint8_t cur, rsv[3];
    cat_t cat[NCATS];
} settings_t;
_Static_assert(sizeof(cat_t) == 16 && sizeof(settings_t) == 136, "the saved cats' layout is the one on people's FM-1s");
static settings_t set;
static cat_t ed;                         /* the cat as it is now: set.cat[set.cur] and what changed since */
static uint8_t set_dirty;                /* changed since the last save: SAVE is lit */
static float arena[CE_ARENA] PLAT_POOL;  /* the room's echoes (cat_engine.c) */

enum { PAT_PLAIN, PAT_TABBY, PAT_TUX, PAT_PATCH, PAT_POINTS, PAT_SPOTS };
typedef struct {
    const char *name;
    uint16_t fur, dark, light, eye;
    uint8_t pat;
} coat_t;
#define C_PINK RGB(245, 150, 165)
#define C_SKIN RGB(246, 204, 170)
static const coat_t COAT[NCATS] = {
    {"BISCUIT", RGB(236, 144, 52), RGB(186, 92, 24), RGB(252, 228, 192), RGB(120, 210, 90), PAT_TABBY},
    {"MARMITE", RGB(74, 68, 86), RGB(48, 44, 58), RGB(112, 106, 126), RGB(244, 214, 64), PAT_PLAIN},
    {"DUCHESS", RGB(240, 238, 230), RGB(196, 192, 186), RGB(255, 255, 255), RGB(96, 176, 244), PAT_PLAIN},
    {"SOCKS", RGB(70, 66, 82), RGB(46, 42, 56), RGB(246, 246, 240), RGB(120, 210, 90), PAT_TUX},
    {"GRAVY", RGB(156, 114, 78), RGB(96, 64, 44), RGB(228, 206, 176), RGB(240, 180, 60), PAT_TABBY},
    {"SMOKEY", RGB(140, 146, 162), RGB(98, 104, 120), RGB(206, 210, 220), RGB(244, 160, 60), PAT_PLAIN},
    {"PICKLE", RGB(246, 240, 228), RGB(226, 136, 56), RGB(255, 255, 255), RGB(120, 210, 90), PAT_PATCH},
    {"NIGEL", RGB(236, 222, 198), RGB(104, 78, 66), RGB(246, 238, 224), RGB(96, 176, 244), PAT_POINTS},
};
static const cat_t CAT_DEFAULT[NCATS] = {
    /* who, hand, {chin ears back tail belly}, tins, spoons, room, far, door, floor */
    {WHO_HOUSE, ZONE_BACK, {8, 3, 5, 6, 5}, {0, 1}, {5, 0}, ROOM_LAP, 1, 0, 0, 0},
    {WHO_TOM, ZONE_TAIL, {8, 3, 7, 7, 9}, {3, 4}, {6, 2}, ROOM_HALL, 4, 0, 0, 0},
    {WHO_HOUSE, ZONE_CHIN, {10, 3, 4, 5, 4}, {5, 1}, {6, 0}, ROOM_LAP, 0, 0, 0, 0},
    {WHO_KITTEN, ZONE_EARS, {6, 2, 3, 4, 3}, {1, 0}, {4, 2}, ROOM_BOX, 2, 0, 0, 0},
    {WHO_5AM, ZONE_BACK, {6, 3, 9, 8, 6}, {2, 0}, {7, 0}, ROOM_BATH, 3, 0, 0, 0},
    {WHO_TOM, ZONE_BELLY, {9, 4, 5, 6, 5}, {4, 5}, {4, 3}, ROOM_DUVET, 2, 0, 0, 0},
    {WHO_KITTEN, ZONE_EARS, {6, 8, 4, 4, 3}, {0, 2}, {4, 3}, ROOM_BATH, 2, 0, 0, 0},
    {WHO_HOUSE, ZONE_BELLY, {5, 12, 6, 9, 12}, {3, 0}, {5, 0}, ROOM_HALL, 5, 2, 0, 0},
};

static const char *const BREED_NAME[NBREED] = {"MOGGY", "SIAMESE", "MAINE COON", "PERSIAN", "RAGDOLL", "BENGAL", "SPHYNX"};
/* how a breed is drawn: taller ears (and how far they spread), the head's and the body's width, the tail's thickness */
enum { LK_POINTS = 1, LK_TUFTS = 2, LK_RUFF = 4, LK_FLUFF = 8, LK_FLAT = 16, LK_SPOTS = 32, LK_BALD = 64, LK_BLAZE = 128 };
typedef struct {
    float ear_h, ear_w, head_w, body_w, tail_r;
    uint8_t flags;
} look_t;
static const look_t LOOK[NBREED] = {
    {0.0f, 1.00f, 1.00f, 1.00f, 1.00f, 0},
    {5.0f, 1.20f, 0.88f, 0.84f, 0.70f, LK_POINTS},                    /* tall ears, a narrow face, slim, a dark mask */
    {3.0f, 1.00f, 1.06f, 1.15f, 1.70f, LK_TUFTS | LK_RUFF | LK_FLUFF},   /* tufted ears, a ruff, a brush of a tail */
    {-9.0f, 0.85f, 1.12f, 1.12f, 1.80f, LK_FLAT | LK_FLUFF},          /* small ears, a wide flat face, all fur */
    {0.0f, 1.00f, 1.04f, 1.10f, 1.60f, LK_POINTS | LK_BLAZE | LK_FLUFF},   /* a mask with a white blaze, white mitts */
    {-2.0f, 0.95f, 0.96f, 0.92f, 0.90f, LK_SPOTS},                    /* spotted */
    {9.0f, 1.50f, 0.90f, 0.80f, 0.45f, LK_BALD},                      /* no fur: ears like a bat, wrinkles, a whip of a tail */
};
static const char *const WHO_NAME[NWHO] = {"KITTEN", "HOUSE CAT", "BIG TOM", "5 AM"};
static const char *const ZONE_NAME[NZONE] = {"CHIN", "EARS", "BACK", "TAIL", "BELLY"};
static const char *const CALL_NAME[NCALL] = {"MIAOW", "PURR", "CHIRP", "TRILL", "CHATTER", "YOWL", "ASKING", "GROWL",
                                             "HISS", "SPIT"};
static const char *const TIN_A[NTIN] = {"TUNA", "CHICKEN", "SALMON", "MYSTERY", "CRUNCHY", "TOP OF"};
static const char *const TIN_B[NTIN] = {"CHUNKS", "IN JELLY", "PATE", "MEAT", "BISCUITS", "THE MILK"};
static const uint16_t TIN_COL[NTIN] = {RGB(64, 140, 214), RGB(238, 200, 76), RGB(244, 136, 128), RGB(150, 104, 190),
                                       RGB(206, 140, 66), RGB(232, 234, 226)};
static const uint16_t TIN_FOOD[NTIN] = {RGB(196, 150, 128), RGB(230, 196, 132), RGB(244, 150, 118), RGB(128, 92, 84),
                                        RGB(196, 142, 78), RGB(250, 250, 244)};
static const char *const ROOM_NAME[NROOM] = {"ON YOUR LAP", "CARDBOARD BOX", "BATHROOM", "HALLWAY AT NIGHT",
                                             "UNDER THE DUVET"};
static const char *const THING_NAME[NTHING] = {"MUG", "PLANT", "KEYS", "GLASS", "PHONE"};
static const char *const THING_OFF[NTHING] = {"SPILT TEA", "SOIL EVERYWHERE", "JANGLE", "SHARDS", "CRACKED CALL"};
enum { SCR_FOOD, SCR_SCRATCH, SCR_SHELF, SCR_ROOM, NSCR };
static const char *const SCR_NAME[NSCR] = {"FOOD", "SCRATCH", "SHELF", "ROOM"};
static const uint16_t SCR_COL[NSCR] = {RGB(250, 190, 70), RGB(246, 140, 160), RGB(120, 210, 150), RGB(120, 180, 250)};

/* the shelf: how far each thing has been pushed, and when it comes back */
                                         /* (pushes before a thing goes over the edge: the breed's, ce_temper) */
#define BACK_MS 30000u                   /* someone picks it up after this */
#define FALL_MS 400u
static struct {
    uint8_t nudge[NTHING];
    uint8_t off;                         /* bit THING_*: on the floor */
    uint32_t fell[NTHING], back[NTHING];
} shelf;

/* what MIDI in asked for, taken by the main loop */
static volatile uint8_t midi_wheel, midi_knock, midi_cat = 0xFFu;
static volatile uint32_t midi_count;

static void params_push(void)            /* the cat as it is now, to the voice */
{
    ce_params_t p;
    uint32_t i;
    p.who = ed.who;
    p.zone = ed.zone;
    for (i = 0; i < NZONE; i++)
        p.amt[i] = ed.amt[i];
    p.tin[0] = ed.tin[0];
    p.tin[1] = ed.tin[1];
    p.fill[0] = ed.fill[0];
    p.fill[1] = ed.fill[1];
    p.room = ed.room;
    p.far = ed.far;
    p.door = ed.door;
    p.off = shelf.off;
    p.wheel = midi_wheel;
    p.breed = ed.breed;
    ce_set(&p);
}

static int cat_ok(const cat_t *c)
{
    uint32_t i;
    for (i = 0; i < NZONE; i++)
        if (c->amt[i] > AMT_MAX)
            return 0;
    return c->who < NWHO && c->zone < NZONE && c->tin[0] < NTIN && c->tin[1] < NTIN && c->fill[0] <= FILL_MAX &&
           c->fill[1] <= FILL_MAX && c->room < NROOM && c->far <= FAR_MAX && c->door <= DOOR_MAX && c->octave >= -2 &&
           c->octave <= 2;
}

static void settings_load(void)          /* the saved cats, or the eight it comes with when there are none or they are wrong */
{
    uint32_t i, ok = plat_store_load(OBJ_SETTINGS, &set, sizeof set) == (int)sizeof set && set.magic == SET_MAGIC &&
                     set.cur < NCATS;
    for (i = 0; ok && i < NCATS; i++) {
        if (set.cat[i].breed >= NBREED)  /* (a breed this version does not know: a moggy, and the cat is kept) */
            set.cat[i].breed = BREED_MOGGY;
        ok = (uint32_t)cat_ok(&set.cat[i]);
    }
    if (!ok) {
        set.magic = SET_MAGIC;
        set.cur = 0;
        set.rsv[0] = set.rsv[1] = set.rsv[2] = 0;
        for (i = 0; i < NCATS; i++)
            set.cat[i] = CAT_DEFAULT[i];
    }
    ed = set.cat[set.cur];
    set_dirty = 0;
}

/* ------------------------------------------------------------------- sound --- */
static void midi_in(void)                /* audio interrupt: the packets that came in */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xF0u, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
        if (((pkt >> 8) & 0xFFu) < 0xF0u)
            midi_count++;
        if (st == 0x90u && d2) {
            if (d1 >= 24u && d1 < 24u + NTHING) {    /* C1 .. E1: knock a thing off the shelf */
                ce_irq_knock((int)d1 - 24, (int)d2);
                midi_knock |= (uint8_t)(1u << (d1 - 24u));
            } else {
                ce_irq_note_on((int)d1, (int)d2);
            }
        } else if (st == 0x80u || st == 0x90u) {
            ce_irq_note_off((int)d1);
        } else if (st == 0xE0u) {                    /* pitch bend: two semitones each way */
            ce_bend(((float)(int32_t)(d1 | d2 << 7) - 8192.0f) * (2.0f / 8192.0f));
        } else if (st == 0xB0u && d1 == 1u) {        /* the mod wheel: mood, on top of the hand's zone */
            midi_wheel = (uint8_t)d2;
        } else if (st == 0xB0u && (d1 == 120u || d1 == 123u)) {
            ce_panic();
        } else if (st == 0xC0u) {                    /* a program change: that cat */
            midi_cat = (uint8_t)(d1 % NCATS);
        }
    }
}

#ifdef PLAT_HOST
/* the simulator's ear, for its checks: what came out since "expect fp_new 1", as four numbers (how loud, how bright,
 * how often the wave crosses zero, for how long), to be compared with what was kept by "expect fp_keep 1" */
static struct {
    float e, d, zc, n, x1;
    float ref[4];
} fp;
static void fp_take(const int32_t *lr, uint32_t n)
{
    uint32_t i;
    float e = 0.0f, d = 0.0f, zc = 0.0f, x1 = fp.x1;
    for (i = 0; i < n; i++) {
        float x = (float)lr[2u * i] * (1.0f / 8388608.0f);
        e += x * x;
        d += (x - x1) * (x - x1);
        if ((x < 0.0f) != (x1 < 0.0f))
            zc += 1.0f;
        x1 = x;
    }
    fp.x1 = x1;
    if (e > 1e-6f * (float)n) {          /* a block with sound in it */
        fp.e += e;
        fp.d += d;
        fp.zc += zc;
        fp.n += (float)n;
    }
}
static float fp_get(uint32_t i)
{
    if (fp.n <= 0.0f)
        return 0.0f;
    return i == 0u ? 1000.0f * fm_sqrtf(fp.e / fp.n) : i == 1u ? 1000.0f * fm_sqrtf(fp.d / fp.e) : i == 2u ? 44100.0f * fp.zc / fp.n :
                                                                                                  fp.n * (1000.0f / 44100.0f);
}
#endif

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    midi_in();
    ce_render(lr, n, (float)master_q12 * (8300000.0f / 4096.0f));
#ifdef PLAT_HOST
    fp_take(lr, n);
#endif
}

void app_panic(void) { ce_panic(); }

void app_init(void)
{
    ce_init(arena);
    settings_load();
    params_push();
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][28];                     /* a short message in the foot */
    uint32_t msg_until;
    uint32_t keys, btn, btn_was;         /* held at the last input */
    uint8_t screen;
    uint8_t redraw;                      /* bit 0 the tabs, 1 the picture, 2 the foot */
    uint8_t last_thing;                  /* the thing touched last on the shelf */
    uint8_t playing;                     /* the cat plays by itself (PLAY) */
    uint32_t play_t0, play_i;
    cat_t play_keep;                     /* the cat as it was before PLAY */
    uint8_t play_screen;
    uint32_t told_until;                 /* told off: the cat looks sorry until then */
    uint32_t drawn_at;
    float mouth;                         /* the drawn mouth, following the sound */
    uint32_t touched_at;                 /* the last key, button or knob: the cat gets bored when left alone */
} ui;

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void int_text(int32_t v, char *b)     /* signed, no padding */
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[64];
    for (i = 0; i < 27u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 27u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1500u;
    ui.redraw |= 4u;
    if (ann_on()) {                          /* and to a screen reader (announce.c, fm1-reader) */
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static uint32_t amount_of(uint32_t z)   /* a zone's amount; the hand's has the wheel added */
{
    ce_params_t p;
    p.zone = (uint8_t)z;
    p.wheel = z == ed.zone ? midi_wheel : 0u;
    p.amt[z] = ed.amt[z];
    return ce_amount(&p);
}

static int call_now(void)
{
    ce_params_t p;
    p.zone = ed.zone;
    p.wheel = midi_wheel;
    p.amt[ed.zone] = ed.amt[ed.zone];
    return ce_call_of(ed.zone, ce_amount(&p), ed.breed);
}

static const char *call_name(int call)   /* a Maine Coon does not miaow: it chirrups */
{
    return call == CALL_MIAOW && ed.breed == BREED_COON ? "CHIRRUP" : CALL_NAME[call];
}

static const coat_t *coat_now(void)      /* this cat's coat as its breed wears it */
{
    static coat_t c;
    uint32_t f = LOOK[ed.breed].flags;
    c = COAT[set.cur];
    if (f & LK_POINTS) {
        c.pat = PAT_POINTS;
        c.eye = RGB(96, 176, 244);
    } else if (f & LK_SPOTS) {
        c.pat = PAT_SPOTS;
    } else if (f & LK_BALD) {
        c.pat = PAT_PLAIN;
    }
    return &c;
}

/* a screen reader that has just started listening (or asks) hears the whole screen */
static void speak(void)
{
    char t[112];
    if (ann_on() && ann_where()) {
        t[0] = 0;
        text_cat(t, APP_NAME ". ");
        text_cat(t, SCR_NAME[ui.screen]);
        text_cat(t, ". ");
        text_cat(t, COAT[set.cur].name);
        text_cat(t, ", ");
        if (ed.breed) {
            text_cat(t, BREED_NAME[ed.breed]);
            text_cat(t, ", ");
        }
        text_cat(t, WHO_NAME[ed.who]);
        text_cat(t, ". ");
        text_cat(t, call_name(call_now()));
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void changed(void)                /* the player changed the cat */
{
    set_dirty = 1;
    params_push();
    ui.redraw |= 6u;
}

static void say_num(const char *a, const char *unit, int32_t v)
{
    char t[24];
    int_text(v, t);
    text_cat(t, " ");
    text_cat(t, unit);
    app_say(a, t);
}

static void floor_say(void)
{
    char t[4];
    if (!ed.octave) {
        app_say("GROUND FLOOR", "");
        return;
    }
    int_text(ed.octave < 0 ? -ed.octave : ed.octave, t);
    app_say(ed.octave < 0 ? "DOWNSTAIRS" : "UPSTAIRS", t);
}

static void cat_pick(uint32_t i)         /* another cat: as it was saved */
{
    set.cur = (uint8_t)(i % NCATS);
    ed = set.cat[set.cur];
    set_dirty = 0;
    ce_quiet();
    params_push();
    ui.redraw = 7u;
    app_say(COAT[set.cur].name, ed.breed ? BREED_NAME[ed.breed] : WHO_NAME[ed.who]);
}

static void thing_fall(uint32_t i, uint32_t back_ms, int sound)
{
    uint32_t now = plat_ms();
    if (shelf.off >> i & 1u)
        return;
    shelf.off |= (uint8_t)(1u << i);
    shelf.nudge[i] = 0;
    shelf.fell[i] = now ? now : 1u;
    shelf.back[i] = now + back_ms;
    if (sound)
        ce_knock((int)i, ce_temper(ed.breed)->knock);
    params_push();
    ui.last_thing = (uint8_t)i;
    ui.redraw |= 6u;
}

static void things_back(uint32_t mask)
{
    uint32_t i;
    for (i = 0; i < NTHING; i++)
        if (mask >> i & 1u) {
            shelf.off &= (uint8_t)~(1u << i);
            shelf.nudge[i] = 0;
            shelf.fell[i] = 0;
        }
    params_push();
    ui.redraw |= 6u;
}

/* ------------------------------------------------------ the cat plays alone --- */
enum { PL_SCREEN, PL_HAND, PL_ON, PL_OFF, PL_KNOCK, PL_END };
static const struct {
    uint16_t ms;
    uint8_t what, a, b;
} PLAY[] = {
    {0, PL_SCREEN, SCR_SCRATCH, 0},   {0, PL_HAND, ZONE_BACK, 5},       /* three miaows, a little tune */
    {100, PL_ON, 72, 90},             {560, PL_OFF, 72, 0},
    {700, PL_ON, 76, 100},            {1160, PL_OFF, 76, 0},
    {1300, PL_ON, 79, 118},           {2200, PL_OFF, 79, 0},
    {2700, PL_HAND, ZONE_EARS, 2},                                      /* a bird at the window */
    {2750, PL_ON, 79, 100},           {2800, PL_OFF, 79, 0},
    {2950, PL_ON, 79, 90},            {3000, PL_OFF, 79, 0},
    {3150, PL_ON, 84, 110},           {3200, PL_OFF, 84, 0},
    {3500, PL_HAND, ZONE_EARS, 8},
    {3550, PL_ON, 81, 100},           {4150, PL_OFF, 81, 0},
    {4400, PL_HAND, ZONE_EARS, 13},
    {4450, PL_ON, 84, 100},           {5250, PL_OFF, 84, 0},
    {5500, PL_SCREEN, SCR_SHELF, 0},                                    /* the shelf */
    {5700, PL_KNOCK, THING_KEYS, 0},  {6600, PL_KNOCK, THING_MUG, 0},
    {7900, PL_SCREEN, SCR_SCRATCH, 0}, {7900, PL_HAND, ZONE_CHIN, 9},    /* two cats purring */
    {8000, PL_ON, 60, 90},            {8200, PL_ON, 67, 80},
    {11000, PL_OFF, 60, 0},           {11000, PL_OFF, 67, 0},
    {11300, PL_HAND, ZONE_BELLY, 5},                                    /* the belly: asking, then the red line */
    {11350, PL_ON, 64, 100},
    {13000, PL_HAND, ZONE_BELLY, 9},
    {14200, PL_HAND, ZONE_BELLY, 12},
    {15100, PL_HAND, ZONE_BELLY, 15},
    {15700, PL_OFF, 64, 0},
    {16300, PL_SCREEN, SCR_SHELF, 0}, {16400, PL_KNOCK, THING_GLASS, 0},
    {17600, PL_SCREEN, SCR_FOOD, 0},  {17600, PL_HAND, ZONE_BACK, 9},   /* four cats, fed */
    {17700, PL_ON, 72, 100},          {17760, PL_ON, 76, 100},
    {17820, PL_ON, 79, 100},          {17880, PL_ON, 84, 110},
    {19100, PL_OFF, 72, 0},           {19100, PL_OFF, 76, 0},
    {19100, PL_OFF, 79, 0},           {19100, PL_OFF, 84, 0},
    {20600, PL_END, 0, 0},
};

static void play_stop(void)
{
    if (!ui.playing)
        return;
    ui.playing = 0;
    ed = ui.play_keep;
    ui.screen = ui.play_screen;
    ce_quiet();
    things_back(0x1Fu);
    ui.redraw = 7u;
}

static void play_start(void)
{
    ui.play_keep = ed;
    ui.play_screen = ui.screen;
    ui.playing = 1;
    ui.play_t0 = plat_ms();
    ui.play_i = 0;
    ce_quiet();
    things_back(0x1Fu);
    app_say(COAT[set.cur].name, "HAS THE ZOOMIES");
}

static void play_step(void)
{
    uint32_t t = plat_ms() - ui.play_t0;
    while (ui.playing && PLAY[ui.play_i].ms <= t) {
        uint32_t a = PLAY[ui.play_i].a, b = PLAY[ui.play_i].b;
        switch (PLAY[ui.play_i].what) {
        case PL_SCREEN:
            ui.screen = (uint8_t)a;
            ui.redraw = 7u;
            break;
        case PL_HAND:
            ed.zone = (uint8_t)a;
            ed.amt[a] = (uint8_t)b;
            params_push();
            ui.redraw |= 6u;
            break;
        case PL_ON:
            ce_note_on((int)a + 12 * ed.octave, (int)b);
            break;
        case PL_OFF:
            ce_note_off((int)a + 12 * ed.octave);
            break;
        case PL_KNOCK:
            thing_fall(a, 1500u, 1);
            break;
        default:
            play_stop();
            return;
        }
        ui.play_i++;
    }
}

/* ------------------------------------------------------------------- input --- */
static void step8(uint8_t *v, int32_t d, int32_t max, int wrap)
{
    int32_t n = (int32_t)*v + d;
    if (wrap)
        n = ((n % (max + 1)) + (max + 1)) % (max + 1);
    *v = (uint8_t)clamp(n, 0, max);
}

static void turn_food(uint32_t k, int32_t e)
{
    if (k == EN_ALGO) {
        step8(&ed.who, e, NWHO - 1, 1);
        app_say("WHO IS EATING", WHO_NAME[ed.who]);
    } else if (k == EN_K1 || k == EN_K3) {
        uint32_t b = k == EN_K3;
        char t[28];
        step8(&ed.tin[b], e, NTIN - 1, 1);
        t[0] = 0;
        text_cat(t, TIN_A[ed.tin[b]]);
        text_cat(t, " ");
        text_cat(t, TIN_B[ed.tin[b]]);
        app_say(b ? "RIGHT TIN" : "LEFT TIN", t);
    } else {
        uint32_t b = k == EN_K4;
        step8(&ed.fill[b], e, FILL_MAX, 0);
        say_num(b ? "RIGHT BOWL" : "LEFT BOWL", ed.fill[b] == 1u ? "SPOON" : "SPOONS", ed.fill[b]);
    }
    changed();
}

static void turn_scratch(uint32_t k, int32_t e)
{
    static const uint8_t ZONE_OF[NE] = {0, ZONE_BELLY, 0, ZONE_CHIN, ZONE_EARS, ZONE_BACK, ZONE_TAIL};
    uint32_t z = ZONE_OF[k];
    if (ed.zone != z) {                  /* the first click only moves your hand there */
        ed.zone = (uint8_t)z;
        e -= e > 0 ? 1 : -1;
    }
    step8(&ed.amt[z], e, AMT_MAX, 0);
    app_say(ZONE_NAME[z], call_name(call_now()));
    changed();
}

static void turn_shelf(uint32_t k, int32_t e)
{
    static const uint8_t THING_OF[NE] = {0, THING_PHONE, 0, THING_MUG, THING_PLANT, THING_KEYS, THING_GLASS};
    uint32_t i = THING_OF[k];
    int32_t n, pushes = ce_temper(ed.breed)->nudges;
    ui.last_thing = (uint8_t)i;
    ui.redraw |= 6u;
    if (shelf.off >> i & 1u) {
        app_say(THING_NAME[i], "IS ON THE FLOOR");
        return;
    }
    n = clamp((int32_t)shelf.nudge[i] + e, 0, pushes);
    shelf.nudge[i] = (uint8_t)n;
    if (n >= pushes) {
        thing_fall(i, BACK_MS, 1);
        app_say(THING_NAME[i], THING_OFF[i]);
    } else {
        app_say(THING_NAME[i], n ? n == pushes - 1 ? "NEARLY..." : "A LITTLE PUSH" : "SAFE");
    }
}

static void turn_room(uint32_t k, int32_t e)
{
    if (k == EN_K1) {
        step8(&ed.room, e, NROOM - 1, 1);
        app_say("WHERE", ROOM_NAME[ed.room]);
    } else if (k == EN_K2) {
        step8(&ed.far, e, FAR_MAX, 0);
        app_say("HOW FAR", ed.far == 0u ? "RIGHT HERE" : ed.far < 4u ? "ACROSS THE ROOM" : ed.far < 7u ? "FAR OFF" : "MILES AWAY");
    } else if (k == EN_K3) {
        step8(&ed.door, e, DOOR_MAX, 0);
        app_say("THE DOOR", ed.door == 0u ? "WIDE OPEN" : ed.door < DOOR_MAX ? "AJAR" : "SHUT");
    } else if (k == EN_ALGO) {               /* what kind of cat this is */
        uint32_t i;
        step8(&ed.breed, e, NBREED - 1, 1);
        for (i = 0; i < NTHING; i++)         /* a thing a keener breed would already have pushed off stays on the edge */
            if (shelf.nudge[i] >= ce_temper(ed.breed)->nudges)
                shelf.nudge[i] = (uint8_t)(ce_temper(ed.breed)->nudges - 1u);
        ce_quiet();
        app_say("WHAT KIND", BREED_NAME[ed.breed]);
    } else {
        return;
    }
    changed();
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k, now = plat_ms();
    int32_t e;
    touch_poll();                            /* the sensed keys' presses and velocities */
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {            /* key 0 is F3 (MIDI 53) */
        uint32_t bit = 1u << k, v;
        int32_t note = 53 + (int32_t)k + 12 * ed.octave;
        if ((keys & bit) && !(ui.keys & bit)) {
            v = touch_vel(k);
            if (ui.playing)
                play_stop();
            ce_note_on(note, (int)v);
            plat_midi_send(0x09u | 0x90u << 8 | (uint32_t)note << 16 | v << 24, TO_USB);
        } else if (!(keys & bit) && (ui.keys & bit)) {
            ce_note_off(note);
            plat_midi_send(0x08u | 0x80u << 8 | (uint32_t)note << 16, TO_USB);
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k <= B_LFO) {                    /* the four buttons above: the four screens */
            ui.screen = (uint8_t)k;
            ui.redraw = 7u;
            app_say(SCR_NAME[k], "");
        } else if (k == B_OCTDN || k == B_OCTUP) {
            int32_t o = clamp(ed.octave + (k == B_OCTUP ? 1 : -1), -2, 2);
            if (o != ed.octave) {
                ce_quiet();                  /* a key held across the change would not find its note off */
                ed.octave = (int8_t)o;
                changed();
            }
            floor_say();
        } else if (k == B_SAVE) {
            if (ui.playing)
                play_stop();
            set.cat[set.cur] = ed;
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0;
                app_say(COAT[set.cur].name, "WILL REMEMBER");
            } else {
                app_say(COAT[set.cur].name, "FORGOT");
            }
        } else if (k == B_PLAY) {
            if (ui.playing) {
                play_stop();
                app_say(COAT[set.cur].name, "IS WORN OUT");
            } else {
                play_start();
            }
        } else if (k == B_HOME) {            /* told off: everything back on the shelf, and quiet */
            play_stop();
            ce_quiet();
            things_back(0x1Fu);
            ui.told_until = now + 1600u;
            app_say("NO!", "BAD CAT");
        }
    }
    for (k = 0; k < NE; k++) {
        if ((e = plat_enc((int)k)) == 0)
            continue;
        ui.touched_at = now;
        if (ui.playing) {                    /* a knob stops the zoomies, and that is all it does this time */
            play_stop();
            continue;
        }
        if (k == EN_SELECT) {
            step8(&ui.screen, e, NSCR - 1, 1);
            ui.redraw = 7u;
            app_say(SCR_NAME[ui.screen], "");
        } else if (k == EN_PRESET) {
            cat_pick((uint32_t)((int32_t)set.cur + (int32_t)NCATS * 8 + e));
        } else if (ui.screen == SCR_FOOD) {
            turn_food(k, e);
        } else if (ui.screen == SCR_SCRATCH) {
            turn_scratch(k, e);
        } else if (ui.screen == SCR_SHELF) {
            turn_shelf(k, e);
        } else {
            turn_room(k, e);
        }
    }
    if (midi_knock) {                        /* knocked off over MIDI: the shelf shows it */
        uint32_t m = plat_lock(), bits = midi_knock;
        midi_knock = 0;
        plat_unlock(m);
        for (k = 0; k < NTHING; k++)
            if (bits >> k & 1u)
                thing_fall(k, BACK_MS, 0);
    }
    if (midi_cat != 0xFFu) {
        uint32_t c = midi_cat;
        midi_cat = 0xFFu;
        cat_pick(c);
    }
    for (k = 0; k < NTHING; k++)             /* someone picks a thing up again */
        if ((shelf.off >> k & 1u) && (int32_t)(now - shelf.back[k]) >= 0)
            things_back(1u << k);
    {
        static uint8_t wheel_was;
        if (midi_wheel != wheel_was) {
            wheel_was = midi_wheel;
            params_push();
            ui.redraw |= 6u;
        }
    }
    if (ui.playing)
        play_step();
    if (keys != ui.keys || btn != ui.btn)
        ui.touched_at = now;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);                            /* the unlit buttons glow, readable in the dark */
    plat_leds((1u << ui.screen) | (set_dirty ? 1u << B_SAVE : 0u) | (ui.playing ? 1u << B_PLAY : 0u), keys);
}

void app_input_only(void) { input(); }

/* ----------------------------------------------------------------- drawing --- */
#define C_BG RGB(28, 24, 38)             /* the wall: a dark plum */
#define C_FLOOR RGB(58, 46, 60)
#define C_INK RGB(16, 12, 22)
#define C_TEXT RGB(236, 232, 224)
#define C_MUTE RGB(132, 126, 146)
#define C_FAINT RGB(70, 64, 84)
#define C_RED RGB(240, 70, 70)
#define C_WOOD RGB(170, 118, 70)
#define C_WOOD_D RGB(118, 78, 46)
#define C_TAG RGB(250, 214, 96)

static void ell(float cx, float cy, float rx, float ry, uint16_t c)
{
    int32_t y, y0 = (int32_t)fm_floorf(cy - ry + 0.5f), y1 = (int32_t)fm_floorf(cy + ry + 0.5f);
    if (rx < 0.3f || ry < 0.3f)
        return;
    for (y = y0; y <= y1; y++) {
        float d = ((float)y - cy) / ry, w = 1.0f - d * d;
        int32_t x0, x1;
        if (w <= 0.0f)
            continue;
        w = rx * fm_sqrtf(w);
        x0 = (int32_t)fm_floorf(cx - w + 0.5f);
        x1 = (int32_t)fm_floorf(cx + w + 0.5f);
        cv_rect(x0, y, x1 - x0 + 1, 1, c);
    }
}

static void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c)
{
    float t;
    int32_t y, ya, yb;
    if (y1 < y0) {
        t = y0, y0 = y1, y1 = t;
        t = x0, x0 = x1, x1 = t;
    }
    if (y2 < y0) {
        t = y0, y0 = y2, y2 = t;
        t = x0, x0 = x2, x2 = t;
    }
    if (y2 < y1) {
        t = y1, y1 = y2, y2 = t;
        t = x1, x1 = x2, x2 = t;
    }
    ya = (int32_t)fm_floorf(y0 + 0.5f);
    yb = (int32_t)fm_floorf(y2 + 0.5f);
    for (y = ya; y <= yb; y++) {
        float fy = fm_clampf((float)y, y0, y2), xa, xb;
        xa = y2 - y0 > 0.01f ? x0 + (x2 - x0) * (fy - y0) / (y2 - y0) : x0;
        if (fy < y1)
            xb = y1 - y0 > 0.01f ? x0 + (x1 - x0) * (fy - y0) / (y1 - y0) : x1;
        else
            xb = y2 - y1 > 0.01f ? x1 + (x2 - x1) * (fy - y1) / (y2 - y1) : x1;
        if (xb < xa) {
            t = xa, xa = xb, xb = t;
        }
        cv_rect((int32_t)fm_floorf(xa + 0.5f), y, (int32_t)fm_floorf(xb + 0.5f) - (int32_t)fm_floorf(xa + 0.5f) + 1, 1, c);
    }
}

static void thick(float x0, float y0, float x1, float y1, float r, uint16_t c)
{
    float dx = x1 - x0, dy = y1 - y0, len = fm_maxf(fm_fabsf(dx), fm_fabsf(dy)), step;
    int32_t n, i;
    if (r < 0.75f) {
        cv_line((int32_t)fm_floorf(x0 + 0.5f), (int32_t)fm_floorf(y0 + 0.5f), (int32_t)fm_floorf(x1 + 0.5f),
                (int32_t)fm_floorf(y1 + 0.5f), c);
        return;
    }
    step = fm_maxf(1.0f, r * 0.6f);
    n = (int32_t)(len / step) + 1;
    for (i = 0; i <= n; i++) {
        float f = (float)i / (float)n;
        ell(x0 + dx * f, y0 + dy * f, r, r, c);
    }
}

/* a curve from 0 to 1 pulled towards c (a tail, a smile) */
static void bez(float x0, float y0, float cx, float cy, float x1, float y1, float r, uint16_t c)
{
    float px = x0, py = y0;
    int32_t i;
    for (i = 1; i <= 10; i++) {
        float f = (float)i * 0.1f, g = 1.0f - f;
        float x = g * g * x0 + 2.0f * g * f * cx + f * f * x1, y = g * g * y0 + 2.0f * g * f * cy + f * f * y1;
        thick(px, py, x, y, r, c);
        px = x;
        py = y;
    }
}

static void rrect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c)
{
    int32_t i;
    cv_rect(x, y + r, w, h - 2 * r, c);
    for (i = 0; i < r; i++) {
        float d = (float)(r - i) - 0.5f;
        int32_t in = r - (int32_t)(fm_sqrtf((float)(r * r) - d * d) + 0.5f);
        cv_rect(x + in, y + i, w - 2 * in, 1, c);
        cv_rect(x + in, y + h - 1 - i, w - 2 * in, 1, c);
    }
}

static void heart(float x, float y, float s, uint16_t c)
{
    ell(x - s * 0.5f, y, s * 0.6f, s * 0.6f, c);
    ell(x + s * 0.5f, y, s * 0.6f, s * 0.6f, c);
    tri(x - s * 1.05f, y + s * 0.25f, x + s * 1.05f, y + s * 0.25f, x, y + s * 1.5f, c);
}

static float wave(uint32_t now, uint32_t period)     /* -1 .. 1, once a period (ms) */
{
    return fm_sin_turns((float)(now % period) / (float)period);
}

/* the knob that does it: 1..4 are the four knobs in a row, A is the one beside PRESET */
static void tag(int32_t x, int32_t y, char ch, int on)
{
    char s[2];
    s[0] = ch;
    s[1] = 0;
    rrect(x, y, 13, 13, 3, on ? C_TAG : C_FAINT);
    cv_text(x + (13 - text_w(&FONT_T, s)) / 2, y, &FONT_T, s, on ? C_INK : C_TEXT);
}

static void bar(int32_t x, int32_t y, uint32_t v, uint32_t max, uint32_t line, uint16_t c)
{
    uint32_t i;
    for (i = 0; i < max; i++)
        cv_rect(x + (int32_t)i * 4, y, 3, 5, i < v ? (line && i >= line ? C_RED : c) : C_FAINT);
    if (line)
        cv_rect(x + (int32_t)line * 4 - 1, y - 3, 1, 11, C_RED);
}

/* how the cat is: what the drawing shows */
enum { EYES_OPEN, EYES_HAPPY, EYES_HALF, EYES_ANGRY, EYES_WIDE };
enum { EARS_UP, EARS_FLAT, EARS_PERKED };
typedef struct {
    float mouth;                         /* 0 shut .. 1 wide */
    uint8_t eyes, ears, puff, hearts, fangs;
    float lookx, looky;                  /* where the eyes look, -1 .. 1 */
    float tail;                          /* the tail's sway, -1 .. 1 */
    float breathe;                       /* the chest, 0 .. 1 */
} pose_t;
typedef struct {
    float x, y, s;
} tf_t;
#define TX(u) (t.x + (u) * t.s)
#define TY(v) (t.y + (v) * t.s)
#define TS(r) ((r) * t.s)

/* the head, its centre at t */
static void cat_head(tf_t t, const coat_t *k, const pose_t *p)
{
    int32_t side;
    const look_t *L = &LOOK[ed.breed];
    uint32_t lf = L->flags;
    float hw = L->head_w, eh = L->ear_h, ew = L->ear_w - 1.0f, ny = lf & LK_FLAT ? -2.8f : 0.0f;
    uint16_t ear = k->pat == PAT_POINTS ? k->dark : k->fur;
    for (side = -1; side <= 1; side += 2) {
        float s = (float)side, ax, ay, bx, by, cx, cy, mx, my;
        if (p->ears == EARS_FLAT) {
            ax = -18.5f, ay = -4.0f, bx = -30.0f - 10.0f * ew, by = -15.0f - 0.3f * eh, cx = -7.0f, cy = -14.5f;
        } else {
            ax = -20.5f - 3.0f * ew, ay = -5.0f, bx = -17.0f - 14.0f * ew, by = (p->ears == EARS_PERKED ? -31.0f : -27.0f) - eh;
            cx = eh < -4.0f ? -6.5f : -3.0f, cy = -14.0f;
        }
        tri(TX(s * ax), TY(ay), TX(s * bx), TY(by), TX(s * cx), TY(cy), ear);
        if (lf & LK_TUFTS) {             /* a lynx's tips, and fur out of the ears */
            tri(TX(s * (bx - 1.6f)), TY(by + 3.0f), TX(s * (bx + 1.6f)), TY(by + 3.0f), TX(s * (bx - 1.5f)), TY(by - 4.5f), k->dark);
        }
        if (lf & LK_FLUFF) {             /* cheeks that stick out */
            tri(TX(s * 19.0f * hw), TY(0.0f), TX(s * (21.0f * hw + 7.0f)), TY(6.5f), TX(s * 17.0f * hw), TY(10.0f), k->fur);
            tri(TX(s * 17.0f * hw), TY(6.0f), TX(s * (21.0f * hw + 4.0f)), TY(13.0f), TX(s * 11.0f * hw), TY(15.0f), k->fur);
        }
        mx = (ax + bx + cx) * (1.0f / 3.0f);
        my = (ay + by + cy) * (1.0f / 3.0f) + 1.5f;
        tri(TX(s * (mx + (ax - mx) * 0.5f)), TY(my + (ay - my) * 0.5f), TX(s * (mx + (bx - mx) * 0.55f)),
            TY(my + (by - my) * 0.55f), TX(s * (mx + (cx - mx) * 0.5f)), TY(my + (cy - my) * 0.5f), C_PINK);
    }
    ell(TX(0.0f), TY(1.6f), TS(22.0f * hw), TS(18.0f), k->dark);
    if (hw < 0.89f)                      /* a long chin: the face is a wedge */
        ell(TX(0.0f), TY(8.8f), TS(11.5f), TS(12.0f), k->dark);
    ell(TX(0.0f), TY(0.0f), TS(21.0f * hw), TS(17.0f), k->fur);
    if (hw < 0.89f)
        ell(TX(0.0f), TY(7.2f), TS(11.0f), TS(12.0f), k->fur);
    if (lf & LK_BALD) {                  /* wrinkles */
        bez(TX(-6.5f), TY(-12.0f), TX(0.0f), TY(-14.5f), TX(6.5f), TY(-12.0f), TS(0.55f), k->dark);
        bez(TX(-5.0f), TY(-9.3f), TX(0.0f), TY(-11.3f), TX(5.0f), TY(-9.3f), TS(0.55f), k->dark);
        for (side = -1; side <= 1; side += 2)
            bez(TX((float)side * 15.5f), TY(2.0f), TX((float)side * 17.5f), TY(6.0f), TX((float)side * 14.0f), TY(10.0f), TS(0.55f), k->dark);
    }
    if (k->pat == PAT_TABBY || k->pat == PAT_SPOTS) {   /* the M on the forehead, and the cheeks */
        thick(TX(-5.5f), TY(-16.0f), TX(-4.0f), TY(-9.5f), TS(0.9f), k->dark);
        thick(TX(0.0f), TY(-17.0f), TX(0.0f), TY(-10.0f), TS(0.9f), k->dark);
        thick(TX(5.5f), TY(-16.0f), TX(4.0f), TY(-9.5f), TS(0.9f), k->dark);
        for (side = -1; side <= 1; side += 2) {
            thick(TX((float)side * 20.5f * hw), TY(-1.0f), TX((float)side * 15.0f * hw), TY(0.5f), TS(0.8f), k->dark);
            thick(TX((float)side * 19.5f * hw), TY(4.0f), TX((float)side * 14.5f * hw), TY(4.0f), TS(0.8f), k->dark);
        }
    } else if (k->pat == PAT_POINTS) {
        ell(TX(0.0f), TY(3.0f), TS(13.0f), TS(11.5f), k->dark);
        if (lf & LK_BLAZE)               /* the white blaze up the nose */
            tri(TX(-5.5f), TY(9.0f), TX(5.5f), TY(9.0f), TX(0.0f), TY(-12.0f), k->light);
    } else if (k->pat == PAT_PATCH) {
        ell(TX(-10.0f), TY(-6.0f), TS(9.0f), TS(8.5f), k->dark);
        ell(TX(12.0f), TY(-9.0f), TS(7.0f), TS(6.0f), RGB(78, 70, 84));
    } else if (k->pat == PAT_TUX) {
        ell(TX(0.0f), TY(8.0f), TS(11.0f), TS(8.0f), k->light);
        tri(TX(-3.0f), TY(2.0f), TX(3.0f), TY(2.0f), TX(0.0f), TY(-9.0f), k->light);
    }
    ell(TX(-4.6f), TY(7.2f), TS(5.6f), TS(4.6f), k->light);
    ell(TX(4.6f), TY(7.2f), TS(5.6f), TS(4.6f), k->light);
    for (side = -1; side <= 1; side += 2) {  /* the eyes */
        float s = (float)side, ex = s * 9.0f * fm_minf(hw, 1.1f), ey = -1.5f;
        if (p->eyes == EYES_HAPPY) {
            bez(TX(ex - 4.8f), TY(ey + 1.5f), TX(ex), TY(ey - 4.5f), TX(ex + 4.8f), TY(ey + 1.5f), TS(0.95f), C_INK);
            continue;
        }
        ell(TX(ex), TY(ey), TS(5.4f), TS(5.8f), C_INK);
        ell(TX(ex), TY(ey), TS(4.6f), TS(5.0f), k->eye);
        ell(TX(ex + p->lookx * 1.6f), TY(ey + p->looky * 1.2f), TS(p->eyes == EYES_WIDE ? 3.7f : p->eyes == EYES_ANGRY ? 1.0f : 1.7f),
            TS(p->eyes == EYES_WIDE ? 4.3f : 4.6f), C_INK);
        ell(TX(ex + p->lookx * 1.6f - 1.6f), TY(ey + p->looky * 1.2f - 2.2f), TS(1.1f), TS(1.1f), C_WHITE);
        if (p->eyes == EYES_HALF)
            ell(TX(ex), TY(ey - 5.0f), TS(6.6f), TS(4.4f), k->pat == PAT_POINTS ? k->dark : k->fur);
        if (p->eyes == EYES_ANGRY)       /* the brow comes down towards the nose */
            tri(TX(ex - s * 7.5f), TY(ey - 8.5f), TX(ex + s * 7.0f), TY(ey - 8.5f), TX(ex - s * 6.5f), TY(ey + 0.5f),
                k->pat == PAT_POINTS ? k->dark : k->fur);
    }
    tri(TX(-2.4f), TY(3.2f + ny), TX(2.4f), TY(3.2f + ny), TX(0.0f), TY(6.0f + ny), C_PINK);
    if (p->mouth > 0.07f) {
        float m = fm_minf(p->mouth, 1.0f), ry = 1.2f + 4.8f * m, cy = 8.6f + ry * 0.75f;
        ell(TX(0.0f), TY(cy), TS(2.6f + 2.4f * m), TS(ry), RGB(70, 22, 34));
        ell(TX(0.0f), TY(cy + ry * 0.45f), TS(1.6f + 1.6f * m), TS(ry * 0.5f), C_PINK);
        if (p->fangs) {
            tri(TX(-2.8f), TY(cy - ry * 0.8f), TX(-1.2f), TY(cy - ry * 0.8f), TX(-2.0f), TY(cy - ry * 0.8f + 3.2f), C_WHITE);
            tri(TX(2.8f), TY(cy - ry * 0.8f), TX(1.2f), TY(cy - ry * 0.8f), TX(2.0f), TY(cy - ry * 0.8f + 3.2f), C_WHITE);
        }
    } else if (lf & LK_FLAT) {           /* a flat face: the nose between the eyes, the mouth turned down */
        thick(TX(0.0f), TY(6.0f + ny), TX(0.0f), TY(7.4f), TS(0.6f), C_INK);
        bez(TX(0.0f), TY(7.4f), TX(-2.8f), TY(7.0f), TX(-5.4f), TY(10.4f), TS(0.6f), C_INK);
        bez(TX(0.0f), TY(7.4f), TX(2.8f), TY(7.0f), TX(5.4f), TY(10.4f), TS(0.6f), C_INK);
    } else {
        thick(TX(0.0f), TY(6.0f), TX(0.0f), TY(8.2f), TS(0.6f), C_INK);
        bez(TX(0.0f), TY(8.2f), TX(-2.0f), TY(10.6f), TX(-4.4f), TY(9.0f), TS(0.6f), C_INK);
        bez(TX(0.0f), TY(8.2f), TX(2.0f), TY(10.6f), TX(4.4f), TY(9.0f), TS(0.6f), C_INK);
    }
    for (side = -1; side <= 1 && !(lf & LK_BALD); side += 2) {  /* whiskers (a Sphynx has next to none) */
        float s = (float)side;
        uint16_t wc = k->light == C_WHITE || k->pat == PAT_TUX ? RGB(206, 202, 214) : k->light;
        thick(TX(s * 8.0f), TY(6.5f), TX(s * 27.0f), TY(2.5f), 0.5f, wc);
        thick(TX(s * 8.5f), TY(8.0f), TX(s * 28.0f), TY(8.0f), 0.5f, wc);
        thick(TX(s * 8.0f), TY(9.5f), TX(s * 26.5f), TY(13.0f), 0.5f, wc);
    }
}

/* the cat sitting, seen from the front: t is the floor under its middle */
static void cat_sit(tf_t t, const coat_t *k, const pose_t *p, uint32_t now)
{
    const look_t *L = &LOOK[ed.breed];
    uint32_t lf = L->flags;
    float a = p->tail * 7.0f, br = p->breathe * 1.2f, bw = L->body_w, tr = fm_minf((p->puff ? 6.8f : 3.9f) * L->tail_r, 7.6f);
    uint16_t paw = k->pat == PAT_POINTS && !(lf & LK_BLAZE) ? k->dark : k->light, tip = k->pat == PAT_PLAIN ? k->fur : k->pat == PAT_TUX ? k->light : k->dark;
    int32_t side, i;
    tf_t h;
    bez(TX(15.0f), TY(-6.0f), TX(42.0f + a), TY(-6.0f), TX(34.0f + 1.6f * a), TY(-36.0f), TS(tr), k->pat == PAT_POINTS ? k->dark : k->fur);
    ell(TX(34.0f + 1.6f * a), TY(-36.0f), TS(tr + 0.2f), TS(tr + 0.2f), tip);
    if (p->puff)                         /* the fur stands up */
        for (side = -1; side <= 1; side += 2)
            for (i = 0; i < 5; i++) {
                float y = -38.0f + 8.0f * (float)i, w = 17.0f + 1.2f * (float)i;
                tri(TX((float)side * w), TY(y - 3.5f), TX((float)side * (w + 9.0f)), TY(y - 1.0f), TX((float)side * w), TY(y + 3.5f), k->fur);
            }
    if (lf & LK_FLUFF)                   /* fur that stands out all down its sides */
        for (side = -1; side <= 1; side += 2)
            for (i = 0; i < 5; i++)
                ell(TX((float)side * ((17.5f + br) * bw + (i == 0 || i == 4 ? -2.0f : 1.5f))), TY(-36.0f + 7.5f * (float)i), TS(5.0f), TS(5.0f), k->fur);
    ell(TX(-14.5f * bw), TY(-9.0f), TS(10.5f * bw), TS(9.0f), k->fur);
    ell(TX(14.5f * bw), TY(-9.0f), TS(10.5f * bw), TS(9.0f), k->fur);
    ell(TX(0.0f), TY(-21.0f), TS((19.0f + br) * bw), TS(22.0f), k->fur);
    if (k->pat == PAT_TABBY) {
        for (side = -1; side <= 1; side += 2)
            for (i = 0; i < 3; i++)
                thick(TX((float)side * (18.5f + br) * bw), TY(-29.0f + 7.5f * (float)i), TX((float)side * 12.0f * bw), TY(-27.0f + 7.5f * (float)i),
                      TS(1.0f), k->dark);
    } else if (k->pat == PAT_SPOTS) {
        for (side = -1; side <= 1; side += 2)
            for (i = 0; i < 5; i++) {
                ell(TX((float)side * (i & 1 ? 15.5f : 11.0f) * bw), TY(-35.0f + 6.5f * (float)i), TS(2.9f), TS(2.3f), k->dark);
                ell(TX((float)side * (i & 1 ? 15.5f : 11.0f) * bw), TY(-35.0f + 6.5f * (float)i), TS(1.1f), TS(0.9f), k->light);
            }
    } else if (lf & LK_BALD) {           /* skin, in folds */
        bez(TX(-9.0f), TY(-33.0f), TX(0.0f), TY(-29.5f), TX(9.0f), TY(-33.0f), TS(0.55f), k->dark);
        bez(TX(-8.0f), TY(-28.0f), TX(0.0f), TY(-24.5f), TX(8.0f), TY(-28.0f), TS(0.55f), k->dark);
        for (side = -1; side <= 1; side += 2)
            bez(TX((float)side * 13.0f), TY(-14.0f), TX((float)side * 9.0f), TY(-10.0f), TX((float)side * 11.0f), TY(-5.0f), TS(0.55f), k->dark);
    } else if (k->pat == PAT_PATCH) {
        ell(TX(11.0f), TY(-22.0f), TS(7.0f), TS(9.0f), k->dark);
        ell(TX(-12.0f), TY(-13.0f), TS(6.0f), TS(6.0f), RGB(78, 70, 84));
    }
    if (k->pat != PAT_PLAIN || k->light == C_WHITE)
        ell(TX(0.0f), TY(-21.0f), TS(8.5f), TS(13.0f), k->light);
    thick(TX(-6.0f), TY(-17.0f), TX(-6.0f), TY(-4.0f), TS(4.6f), k->fur);
    thick(TX(6.0f), TY(-17.0f), TX(6.0f), TY(-4.0f), TS(4.6f), k->fur);
    thick(TX(0.0f), TY(-13.0f), TX(0.0f), TY(-2.0f), TS(0.6f), k->dark);
    ell(TX(-6.5f), TY(-2.6f), TS(5.8f), TS(3.6f), paw);
    ell(TX(6.5f), TY(-2.6f), TS(5.8f), TS(3.6f), paw);
    if (lf & LK_RUFF)                    /* a ruff under the chin */
        for (i = -2; i <= 2; i++)
            tri(TX(7.5f * (float)i - 6.5f), TY(-42.0f), TX(7.5f * (float)i + 6.5f), TY(-42.0f), TX(9.5f * (float)i),
                TY(-21.0f - 3.5f * (float)(i < 0 ? -i : i)), k->light);
    h.x = TX(0.0f);
    h.y = TY(-51.0f - 2.0f * fm_minf(p->mouth, 1.0f));
    h.s = t.s;
    cat_head(h, k, p);
    if (p->hearts)
        for (i = 0; i < 2; i++) {
            float f = (float)((now + (uint32_t)i * 900u) % 1800u) * (1.0f / 1800.0f);
            heart(TX(i ? 25.0f : -27.0f) + 3.0f * wave(now + (uint32_t)i * 300u, 1100u), TY(-64.0f - 22.0f * f), TS(3.2f * (1.0f - 0.5f * f)), C_PINK);
        }
}

/* the cat's pose from what sounds (and what just happened) */
static void pose_now(pose_t *p, uint32_t now)
{
    const ce_meter_t *m = ce_meter();
    float target = m->mouth;
    int blink;
    ui.mouth += (target - ui.mouth) * (target > ui.mouth ? 0.7f : 0.35f);
    p->mouth = ui.mouth;
    p->eyes = EYES_OPEN;
    p->ears = EARS_UP;
    p->puff = p->hearts = p->fangs = 0;
    p->lookx = p->looky = 0.0f;
    p->tail = wave(now, 2600u);
    p->breathe = 0.5f + 0.5f * wave(now, 3400u);
    blink = now - ui.touched_at > 4000u && now % 4100u < 150u;   /* it blinks when nobody is bothering it */
    if (blink)
        p->eyes = EYES_HAPPY;
    if (m->hiss > 0.06f) {
        p->eyes = EYES_ANGRY;
        p->ears = EARS_FLAT;
        p->puff = 1;
        p->fangs = 1;
        p->mouth = fm_maxf(p->mouth, 0.55f + 0.45f * m->hiss);
        p->tail = wave(now, 260u);
    } else if (m->growl > 0.06f) {
        p->eyes = EYES_ANGRY;
        p->ears = EARS_FLAT;
        p->fangs = 1;
        p->mouth = fm_maxf(p->mouth, 0.25f);
        p->tail = wave(now, 420u);
    } else if (m->chirp > 0.06f) {
        p->eyes = EYES_WIDE;
        p->ears = EARS_PERKED;
        p->lookx = -0.8f;
        p->looky = -0.9f;
        p->tail = wave(now, 300u);
    } else if (m->purr > 0.05f) {
        p->eyes = EYES_HAPPY;
        p->hearts = 1;
        p->breathe = m->breath_in ? 1.0f : 0.2f;
        p->tail = wave(now, 4200u) * 0.5f;
    } else if (p->mouth > 0.3f) {
        p->eyes = EYES_OPEN;
        p->tail = wave(now, 900u);
    } else if (m->voices == 0u && now - ui.touched_at > 12000u && now % 9000u > 6500u) {
        p->eyes = EYES_HALF;                 /* left alone: bored */
    }
    if (ed.breed == BREED_RAGDOLL && p->eyes == EYES_OPEN && !m->voices)
        p->eyes = EYES_HALF;                 /* a Ragdoll left alone is half asleep */
    if ((int32_t)(ui.told_until - now) > 0) {   /* told off */
        p->eyes = EYES_HALF;
        p->ears = EARS_FLAT;
        p->looky = 1.0f;
        p->tail = 0.0f;
        p->puff = p->hearts = 0;
    }
}

/* ---- FOOD: two tins, two bowls, and who is eating ---- */
static void draw_tin(int32_t cx, int32_t y, uint32_t tin, char knob)
{
    uint16_t c = TIN_COL[tin], ink = tin == 5u || tin == 1u ? C_INK : C_WHITE;
    rrect(cx - 28, y, 56, 46, 5, RGB(176, 178, 190));
    cv_rect(cx - 28, y + 6, 56, 34, c);
    cv_rect(cx - 28, y + 3, 56, 1, RGB(120, 122, 136));
    cv_rect(cx - 28, y + 42, 56, 1, RGB(120, 122, 136));
    cv_text(cx - text_w(&FONT_T, TIN_A[tin]) / 2, y + 9, &FONT_T, TIN_A[tin], ink);
    cv_text(cx - text_w(&FONT_T, TIN_B[tin]) / 2, y + 21, &FONT_T, TIN_B[tin], ink);
    tag(cx - 36, y - 6, knob, 1);
}

static void draw_bowl(int32_t cx, int32_t y, uint32_t tin, uint32_t fill, uint16_t c, char knob)
{
    int32_t i;
    for (i = 0; i < (int32_t)FILL_MAX; i++)      /* the spoonfuls */
        ell((float)(cx - 28 + i * 8), (float)(y - 36), 2.6f, 2.6f, i < (int32_t)fill ? TIN_COL[tin] : C_FAINT);
    if (fill) {                          /* the food heaped over the rim */
        ell((float)cx, (float)y, 22.0f, 2.5f + 1.6f * (float)fill, TIN_FOOD[tin]);
        if (tin == 4u)
            for (i = 0; i < (int32_t)fill + 2; i++)
                ell((float)(cx - 15 + (i * 37) % 31), (float)(y - 2 - (i * 5) % (2 + (int32_t)fill)), 1.8f, 1.8f, RGB(150, 100, 50));
    }
    ell((float)cx, (float)y, 29.0f, 4.0f, c);
    tri((float)(cx - 29), (float)y, (float)(cx + 29), (float)y, (float)(cx - 20), (float)(y + 20), c);
    tri((float)(cx + 29), (float)y, (float)(cx + 20), (float)(y + 20), (float)(cx - 20), (float)(y + 20), c);
    cv_rect(cx - 20, y + 19, 41, 3, c);
    cv_rect(cx - 22, y + 4, 44, 2, C_WHITE);     /* a stripe round it */
    tag(cx - 6, y + 26, knob, 1);
}

static void draw_food(uint32_t now)
{
    pose_t p;
    tf_t t = {180.0f, 164.0f, 1.22f};
    pose_now(&p, now);
    if (!ce_meter()->voices && !ed.fill[0] && !ed.fill[1]) {
        p.eyes = EYES_OPEN;              /* both bowls empty: it stares at them */
        p.lookx = -1.0f;
        p.looky = 1.0f;
    }
    cv_rect(0, 152, 240, 32, C_FLOOR);
    draw_tin(42, 12, ed.tin[0], '1');
    draw_tin(112, 12, ed.tin[1], '3');
    draw_bowl(42, 122, ed.tin[0], ed.fill[0], RGB(92, 150, 226), '2');
    draw_bowl(112, 122, ed.tin[1], ed.fill[1], RGB(238, 120, 150), '4');
    tag(152, 6, 'A', 1);
    cv_text(170, 5, &FONT_XS, WHO_NAME[ed.who], C_TEXT);
    cv_text(170, 20, &FONT_T, "IS EATING", C_MUTE);
    t.s = ed.who == WHO_KITTEN ? 0.92f : ed.who == WHO_TOM ? 1.24f : 1.18f;
    if (LOOK[ed.breed].flags & LK_FLUFF)
        t.s *= 0.95f;                    /* (the fur needs the room) */
    t.x = 240.0f - 52.0f * t.s;          /* room for the tail, whoever is eating */
    cat_sit(t, coat_now(), &p, now);
}

/* ---- SCRATCH: the cat on its side, five places to put your hand ---- */
static void zone_label(int32_t x, int32_t y, uint32_t z, char knob)
{
    int on = ed.zone == z;
    tag(x, y, knob, on);
    cv_text(x + 17, y - 1, &FONT_XS, ZONE_NAME[z], on ? C_TEXT : C_MUTE);
    bar(x, y + 17, amount_of(z),
        AMT_MAX, z == ZONE_BELLY ? ce_temper(ed.breed)->line : 0u, on ? SCR_COL[SCR_SCRATCH] : C_MUTE);
}

static void draw_scratch(uint32_t now)
{
    static const int16_t AT[NZONE][2] = {{50, 112}, {44, 52}, {130, 62}, {200, 76}, {126, 116}};
    const coat_t *k = coat_now();
    const ce_meter_t *m = ce_meter();
    pose_t p;
    tf_t h = {58.0f, 84.0f, 1.28f};
    uint32_t lf = LOOK[ed.breed].flags;
    uint16_t paw = k->pat == PAT_POINTS && !(lf & LK_BLAZE) ? k->dark : k->light, tailc = k->pat == PAT_POINTS ? k->dark : k->fur;
    int danger = ed.zone == ZONE_BELLY && call_now() != CALL_BEG;
    float a, tr;
    int32_t i;
    pose_now(&p, now);
    if (danger && !m->voices) {          /* past the red line: it watches your hand */
        p.eyes = EYES_ANGRY;
        p.ears = EARS_FLAT;
        p.lookx = 0.8f;
        p.looky = 0.8f;
        p.tail = wave(now, 500u);
    }
    a = p.tail * (p.puff ? 3.0f : 9.0f);
    tr = fm_minf((p.puff ? 8.5f : 5.6f) * LOOK[ed.breed].tail_r, 9.5f);
    cv_rect(0, 150, 240, 34, C_FLOOR);
    rrect(18, 128, 204, 30, 12, RGB(96, 70, 110));          /* a rug */
    rrect(26, 133, 188, 20, 8, RGB(124, 92, 138));
    bez(190.0f, 92.0f, 224.0f + a, 94.0f, 222.0f + 1.4f * a, 52.0f, tr, tailc);
    ell(222.0f + 1.4f * a, 52.0f, tr + 0.3f, tr + 0.3f, k->pat == PAT_PLAIN ? k->fur : k->pat == PAT_TUX ? k->light : k->dark);
    ell(180.0f, 112.0f, 21.0f, 17.0f, k->dark);             /* the far hind leg */
    ell(132.0f, 99.5f, 67.0f, 31.0f, k->dark);
    ell(132.0f, 98.0f, 66.0f, 30.0f + p.breathe, k->fur);
    if (k->pat == PAT_TABBY)
        for (i = 0; i < 6; i++) {
            float x = 96.0f + 14.0f * (float)i, d = (x - 132.0f) / 66.0f, y = 98.0f - 30.0f * fm_sqrtf(1.0f - d * d);
            thick(x, y + 1.0f, x + 3.0f, y + 13.0f, 1.4f, k->dark);
        }
    else if (k->pat == PAT_PATCH) {
        ell(150.0f, 84.0f, 20.0f, 12.0f, k->dark);
        ell(108.0f, 80.0f, 12.0f, 8.0f, RGB(78, 70, 84));
    } else if (k->pat == PAT_SPOTS) {
        for (i = 0; i < 12; i++)
        {
            float x = 94.0f + (float)((i * 29) % 84), y = 77.0f + (float)((i * 7) % 19);
            ell(x, y, 4.2f, 3.2f, k->dark);  /* rosettes: a dark ring, pale inside */
            ell(x, y, 1.9f, 1.3f, k->light);
        }
    } else if (lf & LK_BALD) {
        for (i = 0; i < 4; i++)
            bez(104.0f + 19.0f * (float)i, 73.0f, 109.0f + 19.0f * (float)i, 80.0f, 104.0f + 19.0f * (float)i, 88.0f, 0.6f, k->dark);
    }
    if ((lf & LK_FLUFF) && !p.puff)      /* a long coat: the back is a row of tufts */
        for (i = 0; i < 9; i++) {
            float x = 80.0f + 13.0f * (float)i, d = (x - 132.0f) / 66.0f, y = 98.0f - 30.0f * fm_sqrtf(1.0f - d * d);
            ell(x, y + 2.0f, 7.0f, 5.0f, k->fur);
        }
    if (p.puff)
        for (i = 0; i < 8; i++) {
            float x = 84.0f + 13.0f * (float)i, d = (x - 132.0f) / 66.0f, y = 98.0f - 30.0f * fm_sqrtf(1.0f - d * d);
            tri(x - 5.0f, y + 2.0f, x + 5.0f, y + 2.0f, x + 1.0f, y - 8.0f, k->fur);
        }
    ell(128.0f, 111.0f, 41.0f, 15.5f, k->light);            /* the belly */
    for (i = 0; i < 24; i++)                                /* and its red line */
        if (!(i & 1)) {
            float f0 = (float)i * (1.0f / 24.0f), f1 = f0 + 1.0f / 24.0f;
            thick(128.0f + 41.0f * fm_cosf(6.2831853f * f0), 111.0f + 15.5f * fm_sinf(6.2831853f * f0),
                  128.0f + 41.0f * fm_cosf(6.2831853f * f1), 111.0f + 15.5f * fm_sinf(6.2831853f * f1), danger ? 1.5f : 0.9f, C_RED);
        }
    ell(182.0f, 114.0f, 20.0f, 16.0f, k->fur);              /* the near hind leg, its foot in the air */
    thick(176.0f, 124.0f, 160.0f, 141.0f, 6.0f, k->fur);
    ell(156.0f, 143.0f, 8.5f, 5.5f, paw);
    thick(88.0f, 112.0f, 66.0f, 137.0f, 6.0f, k->fur);      /* the front legs, stretched */
    ell(62.0f, 139.0f, 8.5f, 5.5f, paw);
    thick(100.0f, 118.0f, 88.0f, 146.0f, 6.0f, k->fur);
    ell(85.0f, 148.0f, 8.5f, 5.5f, paw);
    if (danger || m->hiss > 0.06f || m->growl > 0.06f)      /* claws out */
        for (i = 0; i < 3; i++) {
            tri(56.0f + 4.0f * (float)i, 141.0f, 58.5f + 4.0f * (float)i, 141.0f, 55.0f + 4.0f * (float)i, 148.0f, C_WHITE);
            tri(79.0f + 4.0f * (float)i, 150.0f, 81.5f + 4.0f * (float)i, 150.0f, 78.0f + 4.0f * (float)i, 157.0f, C_WHITE);
        }
    if (lf & LK_RUFF)                    /* the ruff, round the neck */
        for (i = 0; i < 5; i++)
            tri(78.0f + 3.0f * (float)i, 86.0f + 6.0f * (float)i, 92.0f + 2.0f * (float)i, 84.0f + 7.0f * (float)i, 96.0f + 3.0f * (float)i,
                98.0f + 7.0f * (float)i, k->light);
    cat_head(h, k, &p);
    if (p.hearts)
        for (i = 0; i < 2; i++) {
            float f = (float)((now + (uint32_t)i * 900u) % 1800u) * (1.0f / 1800.0f);
            heart(i ? 96.0f : 20.0f, 60.0f - 20.0f * f, 4.0f * (1.0f - 0.5f * f), C_PINK);
        }
    {                                    /* your hand, where it is; it scratches while the cat sounds */
        float hx = (float)AT[ed.zone][0], hy = (float)AT[ed.zone][1], w = m->voices ? 3.0f * wave(now, 240u) : 0.0f;
        hx += w;
        for (i = -1; i <= 1; i++)
            thick(hx + 5.0f * (float)i, hy - 2.0f, hx + 6.5f * (float)i, hy + 9.0f, 2.2f, C_INK);
        ell(hx, hy - 7.0f, 9.5f, 8.0f, C_INK);
        for (i = -1; i <= 1; i++)
            thick(hx + 5.0f * (float)i, hy - 2.0f, hx + 6.5f * (float)i, hy + 8.0f, 1.5f, C_SKIN);
        ell(hx, hy - 7.0f, 8.5f, 7.0f, C_SKIN);
    }
    zone_label(6, 4, ZONE_EARS, '2');
    zone_label(92, 4, ZONE_BACK, '3');
    zone_label(172, 4, ZONE_TAIL, '4');
    zone_label(6, 158, ZONE_CHIN, '1');
    zone_label(92, 158, ZONE_BELLY, 'A');
}

/* ---- SHELF: five things to push off ---- */
static void draw_thing(uint32_t i, float x, float y, uint32_t now)       /* standing: y is what it stands on */
{
    int32_t k;
    switch (i) {
    case THING_MUG:
        ell(x + 11.0f, y - 12.0f, 7.0f, 7.5f, RGB(226, 82, 74));
        ell(x + 11.0f, y - 12.0f, 3.6f, 4.2f, C_BG);
        rrect((int32_t)x - 11, (int32_t)y - 24, 22, 24, 3, RGB(226, 82, 74));
        cv_rect((int32_t)x - 11, (int32_t)y - 14, 22, 4, C_WHITE);
        ell(x, y - 23.0f, 9.0f, 2.0f, RGB(110, 62, 36));
        for (k = 0; k < 2; k++) {        /* steam */
            float w = 2.0f * wave(now + (uint32_t)k * 500u, 1500u);
            bez(x - 4.0f + 8.0f * (float)k, y - 28.0f, x - 4.0f + 8.0f * (float)k + w, y - 33.0f, x - 4.0f + 8.0f * (float)k - w, y - 39.0f, 0.6f, C_MUTE);
        }
        break;
    case THING_PLANT:
        thick(x, y - 18.0f, x - 9.0f, y - 38.0f, 0.9f, RGB(60, 140, 70));
        thick(x, y - 18.0f, x + 2.0f, y - 44.0f, 0.9f, RGB(60, 140, 70));
        thick(x, y - 18.0f, x + 10.0f, y - 34.0f, 0.9f, RGB(60, 140, 70));
        ell(x - 10.0f, y - 39.0f, 6.0f, 4.0f, RGB(90, 190, 100));
        ell(x + 2.0f, y - 46.0f, 4.5f, 6.5f, RGB(110, 210, 110));
        ell(x + 11.0f, y - 35.0f, 6.0f, 4.0f, RGB(90, 190, 100));
        ell(x - 4.0f, y - 28.0f, 5.0f, 3.2f, RGB(110, 210, 110));
        tri(x - 12.0f, y - 18.0f, x + 12.0f, y - 18.0f, x - 8.0f, y, RGB(204, 110, 70));
        tri(x + 12.0f, y - 18.0f, x + 8.0f, y, x - 8.0f, y, RGB(204, 110, 70));
        cv_rect((int32_t)x - 13, (int32_t)y - 20, 27, 4, RGB(226, 132, 90));
        break;
    case THING_KEYS:
        ell(x, y - 26.0f, 7.0f, 7.0f, RGB(196, 198, 210));
        ell(x, y - 26.0f, 4.6f, 4.6f, C_BG);
        thick(x - 3.0f, y - 20.0f, x - 8.0f, y - 2.0f, 1.6f, RGB(240, 200, 80));
        cv_rect((int32_t)x - 9, (int32_t)y - 7, 4, 2, RGB(240, 200, 80));
        cv_rect((int32_t)x - 10, (int32_t)y - 3, 4, 2, RGB(240, 200, 80));
        thick(x + 2.0f, y - 20.0f, x + 4.0f, y - 2.0f, 1.6f, RGB(206, 208, 220));
        cv_rect((int32_t)x + 5, (int32_t)y - 8, 4, 2, RGB(206, 208, 220));
        rrect((int32_t)x + 5, (int32_t)y - 24, 9, 13, 3, C_RED);
        break;
    case THING_GLASS:
        tri(x - 10.0f, y - 30.0f, x + 10.0f, y - 30.0f, x - 7.0f, y, RGB(170, 214, 240));
        tri(x + 10.0f, y - 30.0f, x + 7.0f, y, x - 7.0f, y, RGB(170, 214, 240));
        tri(x - 8.0f, y - 28.0f, x + 8.0f, y - 28.0f, x - 6.0f, y - 2.0f, C_BG);
        tri(x + 8.0f, y - 28.0f, x + 6.0f, y - 2.0f, x - 6.0f, y - 2.0f, C_BG);
        tri(x - 7.2f, y - 17.0f, x + 7.2f, y - 17.0f, x - 6.0f, y - 2.0f, RGB(80, 150, 230));
        tri(x + 7.2f, y - 17.0f, x + 6.0f, y - 2.0f, x - 6.0f, y - 2.0f, RGB(80, 150, 230));
        break;
    default:                             /* the phone, leaning on the wall */
        rrect((int32_t)x - 9, (int32_t)y - 34, 18, 34, 4, RGB(64, 66, 82));
        cv_rect((int32_t)x - 7, (int32_t)y - 30, 14, 24, RGB(90, 190, 230));
        cv_rect((int32_t)x - 5, (int32_t)y - 27, 10, 3, C_WHITE);
        cv_rect((int32_t)x - 5, (int32_t)y - 22, 7, 2, RGB(200, 236, 250));
        ell(x + 6.0f, y - 32.0f, 2.2f, 2.2f, now % 1400u < 700u ? C_RED : RGB(64, 66, 82));
        break;
    }
}

static void draw_wreck(uint32_t i, float x, float y, uint32_t now, uint32_t since)   /* on the floor at y */
{
    switch (i) {
    case THING_MUG:
        ell(x + 4.3f, y + 1.4f, 24.0f, 5.0f, RGB(130, 78, 44));           /* tea */
        tri(x - 20.3f, y - 17.4f, x - 2.9f, y - 20.3f, x - 11.6f, y, RGB(226, 82, 74));
        tri(x - 20.3f, y - 17.4f, x - 23.2f, y, x - 11.6f, y, RGB(226, 82, 74));
        tri(x + 5.8f, y - 8.7f, x + 17.4f, y - 2.9f, x + 7.2f, y + 1.4f, RGB(226, 82, 74));
        tri(x + 17.4f, y - 13.0f, x + 24.6f, y - 7.2f, x + 18.8f, y - 4.3f, C_WHITE);
        break;
    case THING_PLANT:
        ell(x + 8.7f, y - 1.4f, 21.0f, 6.0f, RGB(96, 64, 44));            /* soil */
        tri(x - 23.2f, y - 20.3f, x - 23.2f, y, x - 2.9f, y - 4.3f, RGB(204, 110, 70));
        tri(x - 23.2f, y - 20.3f, x - 2.9f, y - 15.9f, x - 2.9f, y - 4.3f, RGB(204, 110, 70));
        ell(x + 14.5f, y - 11.6f, 6.0f, 3.2f, RGB(90, 190, 100));
        ell(x + 2.9f, y - 17.4f, 5.0f, 3.0f, RGB(110, 210, 110));
        break;
    case THING_KEYS:
        ell(x, y - 5.8f, 6.0f, 3.0f, RGB(196, 198, 210));
        ell(x, y - 5.8f, 4.0f, 1.6f, C_FLOOR);
        thick(x + 5.8f, y - 4.3f, x + 24.6f, y - 1.4f, 1.5f, RGB(240, 200, 80));
        thick(x - 5.8f, y - 4.3f, x - 23.2f, y - 8.7f, 1.5f, RGB(206, 208, 220));
        rrect((int32_t)x - 6, (int32_t)y - 17, 12, 6, 2, C_RED);
        break;
    case THING_GLASS:
        ell(x, y + 1.4f, 25.0f, 5.0f, RGB(80, 150, 230));                 /* water */
        tri(x - 17.4f, y - 2.9f, x - 8.7f, y - 17.4f, x - 4.3f, y - 1.4f, RGB(170, 214, 240));
        tri(x, y - 1.4f, x + 7.2f, y - 13.0f, x + 11.6f, y, RGB(200, 232, 250));
        tri(x + 14.5f, y - 2.9f, x + 23.2f, y - 10.2f, x + 21.8f, y, RGB(170, 214, 240));
        tri(x - 24.6f, y, x - 20.3f, y - 7.2f, x - 17.4f, y, RGB(200, 232, 250));
        break;
    default: {                           /* face down, cracked, buzzing for a moment */
        float w = since > 750u && since < 1700u ? 1.5f * wave(now, 60u) : 0.0f;
        rrect((int32_t)(x - 24.6f + w), (int32_t)y - 13, 49, 14, 4, RGB(64, 66, 82));
        cv_rect((int32_t)(x - 20.3f + w), (int32_t)y - 10, 40, 8, RGB(90, 190, 230));
        thick(x - 8.7f + w, y - 10.2f, x + 1.4f + w, y - 2.9f, 0.5f, C_INK);
        thick(x + 1.4f + w, y - 2.9f, x - 2.9f + w, y - 1.4f, 0.5f, C_INK);
        thick(x - 1.4f + w, y - 7.2f, x + 11.6f + w, y - 10.2f, 0.5f, C_INK);
        if (w != 0.0f) {
            thick(x - 31.9f, y - 17.4f, x - 36.2f, y - 21.8f, 0.5f, C_TEXT);
            thick(x + 31.9f, y - 17.4f, x + 36.2f, y - 21.8f, 0.5f, C_TEXT);
        }
    }
    }
}

static void draw_shelf(uint32_t now)
{
    static const uint8_t ORDER[NTHING] = {THING_PHONE, THING_MUG, THING_PLANT, THING_KEYS, THING_GLASS};
    static const char KNOB[NTHING] = {'A', '1', '2', '3', '4'};
    pose_t p;
    tf_t t = {200.0f, 88.0f, 0.84f};
    uint32_t c, pushes = ce_temper(ed.breed)->nudges;
    int falling = 0;
    pose_now(&p, now);
    cv_rect(0, 148, 240, 2, RGB(44, 36, 50));                 /* the skirting */
    cv_rect(4, 88, 232, 7, C_WOOD);                           /* the shelf and its brackets */
    cv_rect(4, 95, 232, 2, C_WOOD_D);
    tri(30.0f, 97.0f, 30.0f, 112.0f, 44.0f, 97.0f, C_WOOD_D);
    tri(196.0f, 97.0f, 210.0f, 97.0f, 210.0f, 112.0f, C_WOOD_D);
    cv_rect(0, 150, 240, 34, C_FLOOR);
    for (c = 0; c < NTHING; c++) {
        uint32_t i = ORDER[c], since = now - shelf.fell[i];
        float x = 20.0f + 34.0f * (float)c;
        int onfloor = shelf.off >> i & 1u;
        tag((int32_t)x - 6, 101, KNOB[c], !onfloor);
        if (!onfloor) {
            float n = (float)shelf.nudge[i] * 4.0f / (float)pushes, wob = shelf.nudge[i] == pushes - 1u ? 1.2f * wave(now, 180u) : 0.0f;
            draw_thing(i, x + wob, 88.0f + 2.5f * n, now);
        } else if (since < FALL_MS) {    /* falling */
            float f = (float)since * (1.0f / (float)FALL_MS);
            draw_thing(i, x + 3.0f * f, 98.0f + (176.0f - 98.0f) * f * f, now);
            falling = 1;
        } else {
            draw_wreck(i, i == THING_PHONE ? x + 8.0f : x, 174.0f, now, since);
            if (since < FALL_MS + 260u) {   /* the crash: a burst of lines */
                float r = 6.0f + (float)(since - FALL_MS) * 0.07f;
                int32_t k;
                for (k = 0; k < 7; k++) {
                    float cs = fm_cosf(3.14159f + 0.5236f * (float)k), sn = fm_sinf(3.14159f + 0.5236f * (float)k);
                    thick(x + r * cs, 172.0f + r * sn, x + (r + 6.0f) * cs, 172.0f + (r + 6.0f) * sn, 0.5f, C_TAG);
                }
                falling = 1;
            }
        }
    }
    /* the cat on the end of the shelf: it watches what it pushes, and what falls */
    {
        uint32_t lt = ui.last_thing, col = lt == THING_PHONE ? 0u : lt + 1u;
        if (!ce_meter()->voices || falling) {
            p.lookx = -1.0f + 0.15f * (float)col;
            p.looky = (shelf.off >> lt & 1u) ? 1.0f : 0.3f;
            if (falling)
                p.eyes = EYES_WIDE;
            else if (shelf.off)
                p.eyes = EYES_HALF;      /* pleased with itself */
        }
    }
    cat_sit(t, coat_now(), &p, now);
    {                                    /* the thing touched last, and how it is */
        uint32_t lt = ui.last_thing, onfloor = shelf.off >> lt & 1u;
        int32_t x = cv_text(8, 4, &FONT_XS, THING_NAME[lt], C_TEXT);
        cv_text(x + 6, 4, &FONT_XS, onfloor ? THING_OFF[lt] : shelf.nudge[lt] ? "NEAR THE EDGE" : "ON THE SHELF",
                onfloor ? C_TAG : C_MUTE);
    }
}

/* ---- ROOM: where the cat is ---- */
static void draw_door(void)
{
    int32_t w = 3 + (int32_t)ed.door * 4;
    cv_rect(194, 34, 42, 118, RGB(58, 48, 66));               /* the frame, and what is past it */
    cv_rect(197, 37, 36, 115, RGB(250, 226, 150));
    cv_rect(197, 37, w, 115, C_WOOD);
    cv_rect(197 + w - 1, 37, 1, 115, C_WOOD_D);
    if (ed.door > 2u) {
        cv_rect(200, 46, w - 6, 40, C_WOOD_D);
        cv_rect(200, 96, w - 6, 48, C_WOOD_D);
        cv_rect(201, 47, w - 8, 38, C_WOOD);
        cv_rect(201, 97, w - 8, 46, C_WOOD);
        ell((float)(197 + w - 5), 92.0f, 2.0f, 2.0f, C_TAG);
    }
    tag(196, 160, '3', 1);
    cv_text(212, 160, &FONT_T, "DOOR", C_MUTE);
}

static void draw_room(uint32_t now)
{
    const coat_t *k = coat_now();
    coat_t night;
    pose_t p;
    float sc = 1.18f - 0.06f * (float)ed.far;
    tf_t t = {96.0f, 150.0f, 1.0f};
    int32_t i;
    pose_now(&p, now);
    t.s = sc;
    switch (ed.room) {
    case ROOM_BOX:
        cv_rect(0, 150, 190, 34, C_FLOOR);
        t.y = 150.0f - 20.0f * sc;
        tri(96.0f - 62.0f * sc, 150.0f - 52.0f * sc, 96.0f - 86.0f * sc, 150.0f - 70.0f * sc, 96.0f - 40.0f * sc, 150.0f - 52.0f * sc, RGB(170, 128, 82));
        tri(96.0f + 62.0f * sc, 150.0f - 52.0f * sc, 96.0f + 86.0f * sc, 150.0f - 70.0f * sc, 96.0f + 40.0f * sc, 150.0f - 52.0f * sc, RGB(170, 128, 82));
        cat_sit(t, k, &p, now);
        cv_rect((int32_t)(96.0f - 62.0f * sc), (int32_t)(150.0f - 52.0f * sc), (int32_t)(124.0f * sc), (int32_t)(52.0f * sc) + 2, RGB(206, 162, 106));
        cv_rect((int32_t)(96.0f - 62.0f * sc), (int32_t)(150.0f - 52.0f * sc), (int32_t)(124.0f * sc), 3, RGB(170, 128, 82));
        cv_rect((int32_t)(96.0f - 5.0f * sc), (int32_t)(150.0f - 52.0f * sc), (int32_t)(10.0f * sc), (int32_t)(52.0f * sc) + 2, RGB(226, 190, 140));   /* the tape */
        if (sc > 0.85f) {
            cv_text((int32_t)(96.0f - 54.0f * sc), (int32_t)(150.0f - 22.0f * sc), &FONT_T, "THIS WAY UP", RGB(120, 84, 50));
            tri(96.0f + 30.0f * sc, 150.0f - 12.0f * sc, 96.0f + 46.0f * sc, 150.0f - 12.0f * sc, 96.0f + 38.0f * sc, 150.0f - 26.0f * sc, RGB(120, 84, 50));
        }
        break;
    case ROOM_BATH:
        cv_rect(0, 0, 190, 150, RGB(40, 66, 78));                 /* tiles */
        for (i = 0; i < 190; i += 19)
            cv_rect(i, 28, 1, 122, RGB(58, 92, 106));
        for (i = 28; i < 150; i += 19)
            cv_rect(0, i, 190, 1, RGB(58, 92, 106));
        cv_rect(0, 150, 190, 34, RGB(70, 84, 96));
        t.y = 138.0f;
        cat_sit(t, k, &p, now);
        rrect(14, 118, 166, 40, 14, RGB(238, 240, 244));          /* the bath, the cat in it */
        rrect(10, 112, 174, 10, 5, C_WHITE);
        cv_rect(30, 158, 6, 8, RGB(196, 198, 210));
        cv_rect(158, 158, 6, 8, RGB(196, 198, 210));
        cv_rect(20, 84, 5, 30, RGB(196, 198, 210));               /* the tap, dripping */
        cv_rect(20, 84, 18, 5, RGB(196, 198, 210));
        cv_rect(34, 84, 5, 9, RGB(196, 198, 210));
        ell(36.0f, 96.0f + 14.0f * (float)(now % 1200u) * (1.0f / 1200.0f), 1.8f, 2.4f, RGB(120, 190, 250));
        break;
    case ROOM_HALL:
        cv_rect(0, 0, 190, 184, RGB(12, 12, 26));                 /* night */
        tri(0.0f, 184.0f, 190.0f, 184.0f, 96.0f, 96.0f, RGB(22, 22, 42));
        tri(0.0f, 184.0f, 70.0f, 104.0f, 96.0f, 96.0f, RGB(22, 22, 42));
        tri(190.0f, 184.0f, 122.0f, 104.0f, 96.0f, 96.0f, RGB(22, 22, 42));
        thick(0.0f, 30.0f, 70.0f, 62.0f, 0.5f, RGB(40, 40, 70));
        thick(190.0f, 30.0f, 122.0f, 62.0f, 0.5f, RGB(40, 40, 70));
        thick(0.0f, 184.0f, 70.0f, 104.0f, 0.5f, RGB(40, 40, 70));
        thick(190.0f, 184.0f, 122.0f, 104.0f, 0.5f, RGB(40, 40, 70));
        cv_rect(70, 62, 52, 42, RGB(18, 18, 36));                 /* the far wall and its window: the moon */
        cv_rect(84, 68, 24, 22, RGB(30, 40, 84));
        ell(101.0f, 76.0f, 5.0f, 5.0f, RGB(240, 236, 200));
        ell(103.5f, 74.5f, 4.2f, 4.2f, RGB(30, 40, 84));
        cv_rect(95, 68, 1, 22, RGB(18, 18, 36));
        night = *k;                                               /* the cat is a shape with eyes */
        night.fur = night.dark = night.light = RGB(4, 4, 12);
        night.eye = RGB(250, 230, 90);
        night.pat = PAT_PLAIN;
        if (p.eyes == EYES_OPEN || p.eyes == EYES_HALF)
            p.eyes = EYES_WIDE;
        t.y = 160.0f;
        cat_sit(t, &night, &p, now);
        break;
    case ROOM_DUVET:
        cv_rect(0, 150, 190, 34, C_FLOOR);
        rrect(2, 78, 12, 82, 4, RGB(96, 70, 56));                 /* the bed: its head, the mattress, the pillow */
        rrect(6, 128, 182, 32, 8, RGB(120, 96, 80));
        rrect(12, 98, 66, 34, 14, RGB(238, 236, 228));
        {
            float lump = 27.0f * sc + 1.5f * p.breathe, cx = 122.0f, top = 112.0f + 13.0f * sc;
            uint16_t fur = k->pat == PAT_POINTS ? k->dark : k->fur;
            tf_t h;
            h.x = 52.0f;
            h.y = 112.0f;
            h.s = sc;
            cat_head(h, k, &p);                                   /* only its head is out */
            rrect(30, (int32_t)top, 158, 160 - (int32_t)top, 12, RGB(96, 130, 200));   /* the duvet, and the lump in it */
            ell(cx, top + 8.0f, 58.0f * sc, lump, RGB(96, 130, 200));
            cv_rect(30, (int32_t)top, 158, 3, RGB(150, 180, 236));
            for (i = 0; i < 12; i++)                              /* spots */
                ell(44.0f + (float)((i * 53) % 136), top + 12.0f + (float)((i * 29) % 26), 2.4f, 2.4f, RGB(150, 180, 236));
            bez(170.0f, 150.0f, 186.0f + 5.0f * p.tail, 146.0f, 180.0f + 8.0f * p.tail, 122.0f, 4.0f, fur);   /* and the tail, out of the far end */
            if (p.hearts)
                heart(52.0f, 112.0f - 34.0f * sc - 6.0f * p.breathe, 3.6f, C_PINK);
        }
        break;
    default:                             /* your lap: two knees, the cat on them */
        cv_rect(0, 150, 190, 34, C_FLOOR);
        rrect(26, 62, 150, 92, 16, RGB(120, 60, 70));             /* the armchair */
        rrect(12, 88, 30, 66, 12, RGB(146, 76, 86));
        rrect(160, 88, 30, 66, 12, RGB(146, 76, 86));
        rrect(44, 110, 114, 26, 10, RGB(70, 104, 170));           /* your legs */
        rrect(118, 118, 26, 38, 8, RGB(70, 104, 170));
        rrect(132, 118, 26, 38, 8, RGB(70, 104, 170));
        cv_rect(100, 114, 1, 20, RGB(50, 78, 134));
        rrect(110, 150, 30, 9, 4, RGB(206, 160, 90));             /* slippers */
        rrect(132, 152, 32, 9, 4, RGB(226, 180, 110));
        t.x = 96.0f;
        t.y = 114.0f;
        cat_sit(t, k, &p, now);
        break;
    }
    draw_door();
    tag(6, 6, '1', 1);
    cv_text(24, 5, &FONT_XS, ROOM_NAME[ed.room], C_TEXT);
    rrect(2, 156, 82, 22, 6, C_INK);
    tag(6, 160, '2', 1);
    bar(24, 164, ed.far, FAR_MAX, 0, SCR_COL[SCR_ROOM]);
    cv_text(60, 160, &FONT_T, "FAR", C_MUTE);
    rrect(88, 156, 104, 22, 6, C_INK);   /* what kind of cat it is */
    tag(92, 160, 'A', 1);
    cv_text(109, 160, &FONT_T, BREED_NAME[ed.breed], C_TEXT);
}

static void draw(uint32_t now)
{
    uint32_t i;
    if (ui.redraw & 1u) {                    /* the four screens' names */
        cv_begin(240, 24, C_INK);
        for (i = 0; i < NSCR; i++) {
            int on = i == ui.screen;
            cv_text(30 + (int32_t)i * 60 - text_w(&FONT_XS, SCR_NAME[i]) / 2, 3, &FONT_XS, SCR_NAME[i], on ? SCR_COL[i] : C_MUTE);
            if (on)
                cv_rect((int32_t)i * 60 + 8, 20, 44, 3, SCR_COL[i]);
        }
        cv_blit(0, 0);
    }
    if (ui.redraw & 2u) {                    /* the picture */
        cv_begin(240, 184, C_BG);
        if (ui.screen == SCR_FOOD)
            draw_food(now);
        else if (ui.screen == SCR_SCRATCH)
            draw_scratch(now);
        else if (ui.screen == SCR_SHELF)
            draw_shelf(now);
        else
            draw_room(now);
        cv_blit(0, 24);
    }
    if (ui.redraw & 4u) {                    /* the foot: this cat and what it says, or a message for a moment */
        cv_begin(240, 32, C_INK);
        if (ui.btn >> B_REC & 1u) {          /* REC held: how hard the FM-1 is working (the sound's share of its time) */
            char t[8];
            int32_t x = cv_text(8, 7, &FONT_B, "HOW BUSY", C_TEXT);
            int_text((int32_t)plat_cpu_pct(), t);
            text_cat(t, "%");
            x = cv_text(x + 7, 7, &FONT_B, t, SCR_COL[ui.screen]);
            int_text(ce_meter()->voices, t);
            cv_text(x + 14, 7, &FONT_B, t, C_MUTE);
            cv_text(x + 26, 10, &FONT_T, "CATS", C_MUTE);
        } else if (now < ui.msg_until) {
            int32_t x = cv_text(8, 7, &FONT_B, ui.msg[0], C_TEXT);
            cv_text(x + 7, 7, &FONT_B, ui.msg[1], SCR_COL[ui.screen]);
        } else {
            int32_t x;
            ell(14.0f, 16.0f, 6.0f, 6.0f, COAT[set.cur].fur);
            ell(14.0f, 16.0f, 2.5f, 2.5f, COAT[set.cur].pat == PAT_PLAIN ? COAT[set.cur].eye : COAT[set.cur].dark);
            x = cv_text(26, 7, &FONT_B, COAT[set.cur].name, C_TEXT);
            if (set_dirty)
                ell((float)x + 6.0f, 11.0f, 2.0f, 2.0f, C_TAG);
            if (ed.breed)                    /* its breed, small, beside its name */
                cv_text(x + 14, ed.octave ? 3 : 10, &FONT_T, BREED_NAME[ed.breed], C_MUTE);
            if (ed.octave) {
                char t[16] = "", n[4];
                int_text(ed.octave < 0 ? -ed.octave : ed.octave, n);
                text_cat(t, ed.octave < 0 ? "DOWN " : "UP ");
                text_cat(t, n);
                cv_text(x + 14, ed.breed ? 16 : 10, &FONT_T, t, C_MUTE);
            }
            cv_text(232 - text_w(&FONT_B, call_name(call_now())), 7, &FONT_B, call_name(call_now()), SCR_COL[ui.screen]);
        }
        cv_blit(0, 208);
    }
    ui.redraw = 0;
}

void app_ui_init(void)
{
    touch_on(1);                             /* velocity: the keys' readings on */
    lcd_fill(0, 0, 240, 240, C_INK);
    ui.redraw = 7u;
    ui.last_thing = THING_MUG;
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    input();
    speak();
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw |= 4u;
    }
    if ((ui.btn ^ ui.btn_was) >> B_REC & 1u)
        ui.redraw |= 4u;
    ui.btn_was = ui.btn;
    if (now - ui.drawn_at >= (ce_meter()->voices || shelf.off ? 50u : 90u)) {   /* the cat is alive: the picture moves */
        ui.redraw |= (ui.btn >> B_REC & 1u) ? 6u : 2u;
        ui.drawn_at = now;
    }
    if (ui.redraw)
        draw(now);
}

#ifdef PLAT_HOST
void app_host_reboot(void)               /* what RAM held is gone */
{
    uint32_t i;
    for (i = 0; i < sizeof ui; i++)
        ((uint8_t *)&ui)[i] = 0;
    for (i = 0; i < sizeof shelf; i++)
        ((uint8_t *)&shelf)[i] = 0;
    midi_wheel = midi_knock = 0;
    midi_cat = 0xFFu;
    ce_panic();
    ce_bend(0.0f);
}

int app_expect(const char *what, int *got)
{
    const ce_meter_t *m = ce_meter();
    if (!strcmp(what, "screen"))
        *got = ui.screen;
    else if (!strcmp(what, "cat"))
        *got = set.cur;
    else if (!strcmp(what, "who"))
        *got = ed.who;
    else if (!strcmp(what, "breed"))
        *got = ed.breed;
    else if (!strcmp(what, "line"))          /* where this breed's red line is */
        *got = ce_temper(ed.breed)->line;
    else if (!strcmp(what, "fp_new")) {      /* start listening afresh */
        fp.e = fp.d = fp.zc = fp.n = 0.0f;
        *got = 1;
    } else if (!strcmp(what, "fp_keep")) {   /* keep what was heard, to compare the next with */
        uint32_t i;
        for (i = 0; i < 4u; i++)
            fp.ref[i] = fp_get(i);
        *got = fp.n > 0.0f;
    } else if (!strcmp(what, "fp_diff")) {   /* how far what was heard is from what was kept: the largest of the four
                                              * numbers' differences, % of the larger */
        uint32_t i;
        float worst = 0.0f;
        for (i = 0; i < 4u; i++) {
            float a = fp_get(i), b = fp.ref[i], m = fm_maxf(a, b);
            if (m > 0.0f)
                worst = fm_maxf(worst, 100.0f * fm_fabsf(a - b) / m);
        }
        *got = (int)worst;
    } else if (!strcmp(what, "fp_loud"))
        *got = (int)fp_get(0);
    else if (!strcmp(what, "fp_bright"))
        *got = (int)fp_get(1);
    else if (!strcmp(what, "fp_zc"))
        *got = (int)fp_get(2);
    else if (!strcmp(what, "fp_ms"))
        *got = (int)fp_get(3);
    else if (!strcmp(what, "zone"))
        *got = ed.zone;
    else if (!strncmp(what, "amt", 3))
        *got = ed.amt[atoi(what + 3) % (int)NZONE];
    else if (!strcmp(what, "amount")) {      /* the hand's zone with the wheel */
        ce_params_t p;
        p.zone = ed.zone;
        p.wheel = midi_wheel;
        p.amt[ed.zone] = ed.amt[ed.zone];
        *got = (int)ce_amount(&p);
    } else if (!strcmp(what, "call"))
        *got = call_now();
    else if (!strcmp(what, "sounding"))      /* the newest voice's call */
        *got = m->call;
    else if (!strcmp(what, "tin0"))
        *got = ed.tin[0];
    else if (!strcmp(what, "tin1"))
        *got = ed.tin[1];
    else if (!strcmp(what, "fill0"))
        *got = ed.fill[0];
    else if (!strcmp(what, "fill1"))
        *got = ed.fill[1];
    else if (!strcmp(what, "room"))
        *got = ed.room;
    else if (!strcmp(what, "far"))
        *got = ed.far;
    else if (!strcmp(what, "door"))
        *got = ed.door;
    else if (!strcmp(what, "off"))
        *got = shelf.off;
    else if (!strncmp(what, "nudge", 5))
        *got = shelf.nudge[atoi(what + 5) % (int)NTHING];
    else if (!strcmp(what, "octave"))
        *got = ed.octave;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "voices"))
        *got = m->voices;
    else if (!strcmp(what, "playing"))
        *got = ui.playing;
    else if (!strcmp(what, "mouth"))
        *got = (int)(m->mouth * 100.0f);
    else if (!strcmp(what, "purring"))
        *got = (int)(m->purr * 100.0f);
    else if (!strcmp(what, "hissing"))
        *got = (int)(m->hiss * 100.0f);
    else if (!strcmp(what, "wheel"))
        *got = midi_wheel;
    else if (!strcmp(what, "load"))          /* the render's share of its time, % (the Mac's, not the chip's) */
        *got = (int)plat_cpu_pct();
    else
        return 0;
    return 1;
}
#endif
