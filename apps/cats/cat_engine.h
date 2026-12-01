/* SPDX-License-Identifier: MPL-2.0 */
/* The cat voice (cat_engine.c, its own -O2 unit): every sound is synthesised, nothing is a recording.
 * The main loop sets the parameters and queues notes; ce_render runs in the audio interrupt. */
#pragma once
#include <stdint.h>

#define CE_VOICES 6u                     /* cats sounding at once */
#define CE_ARENA 31232u                  /* floats the room and the echo need (the app lends them: its pool) */

enum { WHO_KITTEN, WHO_HOUSE, WHO_TOM, WHO_5AM, NWHO };
enum { ZONE_CHIN, ZONE_EARS, ZONE_BACK, ZONE_TAIL, ZONE_BELLY, NZONE };
enum { CALL_MIAOW, CALL_PURR, CALL_CHIRP, CALL_TRILL, CALL_CHATTER, CALL_YOWL, CALL_BEG, CALL_GROWL, CALL_HISS,
       CALL_SPIT, NCALL };
enum { THING_MUG, THING_PLANT, THING_KEYS, THING_GLASS, THING_PHONE, NTHING };
enum { ROOM_LAP, ROOM_BOX, ROOM_BATH, ROOM_HALL, ROOM_DUVET, NROOM };
/* the breed: its own voice, and its own temper (0, the moggy, is the cat as it was before there were breeds) */
enum { BREED_MOGGY, BREED_SIAMESE, BREED_COON, BREED_PERSIAN, BREED_RAGDOLL, BREED_BENGAL, BREED_SPHYNX, NBREED };
#define NTIN 6u
#define AMT_MAX 15u                      /* a scratch zone's amount, 0..15 */
#define BELLY_LINE 8u                    /* a moggy's red line on the belly: from here on the purr is over */
#define FILL_MAX 8u
#define FAR_MAX 8u
#define DOOR_MAX 8u

typedef struct {                         /* what the player set; bytes, read by the render as they are */
    uint8_t who;                         /* WHO_* */
    uint8_t zone;                        /* where the hand is: ZONE_* */
    uint8_t amt[NZONE];                  /* how much each zone was scratched, 0..AMT_MAX */
    uint8_t tin[2], fill[2];             /* the two bowls: which tin, how many spoonfuls (0..FILL_MAX) */
    uint8_t room, far, door;             /* ROOM_*, 0..FAR_MAX, 0 open .. DOOR_MAX shut */
    uint8_t off;                         /* bit THING_*: knocked off the shelf */
    uint8_t wheel;                       /* 0..127: added to the hand's zone (a mod wheel) */
    uint8_t breed;                       /* BREED_* */
} ce_params_t;

typedef struct {                         /* a breed's temper: what it changes in the game */
    uint8_t line;                        /* where the belly's red line is, 1..AMT_MAX */
    uint8_t nudges;                      /* pushes before a thing goes off the shelf */
    uint8_t knock;                       /* how hard it lands, 1..127 */
    uint8_t trill, chatter;              /* ears: from this amount a trill, from this a chatter */
    uint8_t full;                        /* spoonfuls (both bowls together) that fill it up */
} ce_temper_t;
const ce_temper_t *ce_temper(uint32_t breed);

typedef struct {                         /* what sounds now, for the drawn cat (written by the render) */
    float mouth;                         /* 0..1: how open the mouth is (a voiced call) */
    float purr, hiss, growl, chirp;      /* 0..1 levels */
    uint8_t breath_in;                   /* a purr: breathing in now */
    uint8_t voices;                      /* cats sounding */
    uint8_t call;                        /* the newest voice's CALL_* */
} ce_meter_t;

void ce_init(float *arena);              /* arena: CE_ARENA floats, zeroed */
void ce_set(const ce_params_t *p);       /* main loop */
int ce_call_of(uint32_t zone, uint32_t amt, uint32_t breed);   /* the call a zone and its amount give this breed */
uint32_t ce_amount(const ce_params_t *p);      /* the hand's zone's amount with the wheel added */
/* main loop: queued, taken by the next render */
void ce_note_on(int note, int vel);
void ce_note_off(int note);
void ce_knock(int obj, int vel);
void ce_quiet(void);                     /* every key let go, now */
/* audio interrupt only (MIDI read there) */
void ce_irq_note_on(int note, int vel);
void ce_irq_note_off(int note);
void ce_irq_knock(int obj, int vel);
void ce_bend(float semitones);
void ce_render(int32_t *lr, uint32_t n, float gain);
void ce_panic(void);
const ce_meter_t *ce_meter(void);
