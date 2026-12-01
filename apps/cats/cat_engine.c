/* SPDX-License-Identifier: MPL-2.0 */
/* The cat voice: a glottal pulse source and breath noise into three moving formant filters (a small source-filter
 * voice model), one model for every call. README.md gives the measurements the numbers here come from.
 *
 *   miaow    the mouth opens and closes over the note (m - ee - ah - oo): the formants glide, the pitch arches
 *   purr     low pulses near 25 a second, breathing in and out, each phase about 0.6 s
 *   chirp    a short rising call; trill: the same rolled; chatter: short calls repeated
 *   yowl     a slow rough wail
 *   growl    a low rough voice; hiss and spit: shaped noise, no voice
 *
 * Everything here is single precision and uses fastmath.h (no libm). ce_render runs in the audio interrupt. */
#include "cat_engine.h"
#include "fastmath.h"

#define SR 44100.0f
#define CTL 32u                          /* the control step: parameters move every 32 frames (0.73 ms) */
#define DT ((float)CTL / SR)
#define PI 3.14159265f

/* ------------------------------------------------------------------ parts --- */
typedef struct {
    float ic1, ic2, a1, a2, a3, k;
} svf_t;

static inline void svf_set(svf_t *s, float fc, float q)
{
    float g = fm_tanf(PI * fm_clampf(fc, 30.0f, 15000.0f) * (1.0f / SR));
    s->k = 1.0f / q;
    s->a1 = 1.0f / (1.0f + g * (g + s->k));
    s->a2 = g * s->a1;
    s->a3 = g * s->a2;
}
/* one step; *lp gets the low-pass output, the band-pass one (unity at its peak) is returned */
static inline __attribute__((always_inline)) float svf_run(svf_t *s, float v0, float *lp)
{
    float v3 = v0 - s->ic2, v1 = s->a1 * s->ic1 + s->a2 * v3, v2 = s->ic2 + s->a2 * s->ic1 + s->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    *lp = v2;
    return v1 * s->k;
}

static inline float rnd(uint32_t *s)     /* -1 .. 1 */
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(int32_t)*s * (1.0f / 2147483648.0f);
}
static inline float smooth01(float x)
{
    x = fm_clampf(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
static inline float one_pole(float ms) { return 1.0f / (1.0f + ms * (SR / 1000.0f)); }   /* a time as a coefficient */
static inline float hz_of(float note) { return 440.0f * fm_exp2f((note - 69.0f) * (1.0f / 12.0f)); }

/* ------------------------------------------------------------------ tables --- */
/* who is calling: the length of its mouth and throat (a kitten's is short: every resonance higher), how far its voice
 * sits from the key, how slowly it speaks, its breath and its roughness */
typedef struct {
    float tract, shift, time, breath, rough, loud;
} who_t;
static const who_t WHO[NWHO] = {
    {1.30f, 12.0f, 0.70f, 0.22f, 0.00f, 0.85f},      /* kitten: an octave up, quick, breathy */
    {1.00f, 0.0f, 1.00f, 0.10f, 0.03f, 1.00f},       /* house cat: at the key */
    {0.80f, -12.0f, 1.25f, 0.08f, 0.22f, 1.00f},     /* big tom: an octave down, slow, rough */
    {0.94f, 0.0f, 1.90f, 0.06f, 0.30f, 1.15f},       /* hungry at 5 am: drawn out, pressed, loud */
};

/* the breed, on top of who is eating: its mouth and throat, how slowly it speaks, breath, roughness, loudness; its
 * nose, how hard it presses its voice, how much the held note wobbles, how far the pitch travels to and from the key,
 * the octave below; its purr (rate, chest, level); a miaow that starts rolled, one that lifts at the end instead of
 * falling, one that is answered by a second; how fast it chatters; how much an emptier bowl strains its voice, and
 * the level two empty bowls leave (floor + span = 1). The moggy changes nothing: every number here is 1 or 0 */
typedef struct {
    float tract, time, breath, rough, loud;
    float nasal, tense, vib, arch, sub;
    float purr_rate, purr_body, purr_loud;
    float roll, lift, talk, chat, hungry, floor, span;
} breed_t;
static const breed_t BREED[NBREED] = {
    {1.00f, 1.00f, 0.00f, 0.00f, 1.00f, 0.00f, 0.00f, 1.0f, 1.0f, 0.00f, 1.00f, 1.00f, 1.00f, 0.0f, 0.0f, 0.0f, 1.00f, 0.0f,
     0.22f, 0.78f},                      /* moggy */
    {1.08f, 1.45f, -0.03f, 0.10f, 1.22f, 0.75f, 0.30f, 3.0f, 1.7f, 0.12f, 1.00f, 1.00f, 0.90f, 0.0f, 0.0f, 0.7f, 1.00f, 0.0f,
     0.22f, 0.78f},                      /* Siamese: loud, through the nose, long, and it has the last word */
    {0.84f, 0.80f, 0.05f, 0.00f, 0.95f, 0.00f, -0.10f, 1.0f, 0.6f, 0.00f, 0.88f, 0.70f, 1.30f, 0.8f, 3.0f, 0.0f, 1.00f, 0.0f,
     0.22f, 0.78f},                      /* Maine Coon: a big chest, a rolled chirrup that lifts, a deep purr */
    {0.95f, 1.30f, 0.38f, 0.00f, 0.60f, 0.30f, -0.35f, 0.5f, 0.5f, 0.00f, 1.00f, 1.00f, 0.80f, 0.0f, 0.0f, 0.0f, 0.85f, 0.0f,
     0.22f, 0.78f},                      /* Persian: quiet, breathy, slow, flat */
    {0.92f, 1.15f, 0.16f, 0.00f, 0.75f, 0.00f, -0.22f, 0.7f, 0.8f, 0.00f, 0.93f, 1.00f, 1.20f, 0.0f, 0.0f, 0.0f, 1.00f, 0.0f,
     0.22f, 0.78f},                      /* Ragdoll: soft, and a big slow purr */
    {0.92f, 0.85f, 0.00f, 0.30f, 1.12f, 0.25f, 0.22f, 2.5f, 2.0f, 0.55f, 1.00f, 1.00f, 1.00f, 0.0f, 0.0f, 0.0f, 1.35f, 0.0f,
     0.22f, 0.78f},                      /* Bengal: wild, rough, quick to chatter */
    {1.12f, 1.00f, 0.14f, 0.24f, 1.00f, 0.20f, 0.10f, 1.5f, 1.1f, 0.00f, 1.10f, 1.00f, 1.25f, 0.0f, 0.0f, 0.0f, 1.00f, 1.0f,
     0.10f, 0.90f},                      /* Sphynx: thin and raspy; hungry, and it lets you know */
};
static const ce_temper_t TEMPER[NBREED] = {
    /* red line, pushes, how hard, trill from, chatter from, spoonfuls to fill it */
    {BELLY_LINE, 4, 110, 5, 11, FILL_MAX},   /* moggy */
    {7, 3, 118, 5, 11, 8},               /* Siamese: touchy, and it wants your attention */
    {10, 4, 120, 3, 13, 11},             /* Maine Coon: patient, a trill for everything, eats for two */
    {9, 6, 80, 6, 13, 5},                /* Persian: cannot be bothered with the shelf; picks at its food */
    {14, 5, 90, 5, 11, 8},               /* Ragdoll: goes floppy; the red line is nearly off the end */
    {5, 2, 127, 3, 6, 8},                /* Bengal: the red line comes early, the shelf is cleared in two pushes */
    {9, 4, 110, 5, 11, 12},              /* Sphynx: always hungry */
};
const ce_temper_t *ce_temper(uint32_t breed) { return &TEMPER[breed % NBREED]; }

/* the mouth's four shapes of a miaow, a house cat's: three resonances (Hz), their levels, and how much of the
 * unfiltered voice comes through (the closed mouth hums). "ah" is the measured middle of a miaow: 1458 and 3053 Hz */
static const float VOW_F[4][3] = {{420.0f, 1900.0f, 3400.0f}, {800.0f, 3400.0f, 4600.0f},
                                  {1460.0f, 3050.0f, 4800.0f}, {650.0f, 1500.0f, 3600.0f}};
static const float VOW_G[4][3] = {{0.90f, 0.12f, 0.05f}, {1.00f, 0.70f, 0.35f}, {1.00f, 0.60f, 0.30f},
                                  {1.00f, 0.35f, 0.10f}};
static const float VOW_D[4] = {0.50f, 0.16f, 0.12f, 0.28f};

/* the tins: how long the throat stays open each pulse (longer is softer), brightness, breath, how sharp the
 * resonances are, where they sit, roughness, the octave below, the nose */
typedef struct {
    float oq, bright, breath, q, shift, rough, sub, nasal;
} tin_t;
static const tin_t TIN[NTIN] = {
    {0.00f, 0.20f, 0.10f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f},      /* tuna: plain and bright */
    {0.12f, -0.40f, 0.30f, 0.80f, 0.93f, 0.00f, 0.00f, 0.0f},     /* chicken in jelly: soft and round */
    {-0.05f, 0.10f, 0.05f, 1.90f, 1.10f, 0.00f, 0.00f, 0.7f},     /* salmon: pinched, through the nose */
    {0.05f, -0.60f, 0.12f, 1.10f, 0.82f, 0.25f, 0.45f, 0.0f},     /* mystery meat: dark, hollow, an octave below */
    {-0.12f, 0.55f, 0.04f, 1.20f, 1.04f, 0.50f, 0.15f, 0.0f},     /* biscuits: crunchy */
    {0.25f, -0.80f, 0.02f, 0.70f, 0.97f, 0.00f, 0.00f, 0.0f},     /* cream: smooth, nearly pure */
};

/* ------------------------------------------------------------------ voices --- */
typedef struct {
    uint8_t on;                          /* 0 free, 1 the key is held, 2 let go */
    uint8_t call, note, bitten;
    uint8_t br_in, subtog, ev_on, fresh, talked;
    float vel, t, trel;
    float ph, inc_base, jfac;            /* the voice's pulses; jfac: this pulse's length against the last's */
    float ph2, inc2;                     /* a second voice in the same mouth (the second bowl; a purr's cry) */
    float oq, inv_oq, oq2, inv_oq2;
    float cyc;                           /* this pulse's level (shimmer, the octave below) */
    float jit, shim, sub;
    float voiced, g2, noise_fix, noise_mod, direct;
    float amp, amp_t, amp_c;
    float burst, burst_dec;              /* a burst of noise: a spit, a bite, teeth */
    float tilt_c, tilt_z;
    float fg[3];
    svf_t f[3];
    float br_t, br_len;                  /* a purr's breath: time into this phase, its length */
    float ev_t, ev_st;                   /* chatter: time into this call, its pitch */
    float open;                          /* the mouth, for the drawn cat */
    uint32_t rng, age;
} voice_t;

static voice_t vo[CE_VOICES];
static volatile ce_params_t P;
static ce_meter_t meter;
static uint32_t age_now;
static float bend_st;

/* what the bowls give, worked out once a control step */
static struct {
    float oq, bright, breath, q, shift, rough, sub, nasal, level, second, press;
} food;
static const breed_t *B = &BREED[0];     /* this control step's breed, its temper, and who is eating as that breed */
static const ce_temper_t *T = &TEMPER[0];
static who_t W;
static uint8_t five;                     /* hungry at 5 am */

static void who_blend(void)
{
    B = &BREED[P.breed % NBREED];
    T = &TEMPER[P.breed % NBREED];
    W = WHO[P.who % NWHO];
    five = P.who % NWHO == WHO_5AM;
    W.tract *= B->tract;
    W.time *= B->time;
    W.breath = fm_maxf(W.breath + B->breath, 0.0f);
    W.rough += B->rough;
    W.loud *= B->loud;
}

static void food_blend(void)
{
    float a = (float)P.fill[0], b = (float)P.fill[1], sum = a + b, wa, wb, hunger;
    const tin_t *ta = &TIN[P.tin[0] % NTIN], *tb = &TIN[P.tin[1] % NTIN];
    if (sum <= 0.0f) {                   /* both bowls empty: the first tin's colour, thin and quiet */
        wa = 1.0f;
        wb = 0.0f;
    } else {
        wa = a / sum;
        wb = b / sum;
    }
    food.oq = wa * ta->oq + wb * tb->oq;
    food.bright = wa * ta->bright + wb * tb->bright;
    food.breath = wa * ta->breath + wb * tb->breath;
    food.q = wa * ta->q + wb * tb->q;
    food.shift = wa * ta->shift + wb * tb->shift;
    food.rough = wa * ta->rough + wb * tb->rough;
    food.sub = wa * ta->sub + wb * tb->sub;
    food.nasal = wa * ta->nasal + wb * tb->nasal;
    food.nasal += B->nasal;
    sum = fm_minf(sum / (float)T->full, 1.5f);           /* a bigger appetite: more spoonfuls for the same voice */
    food.level = B->floor + B->span * fm_sqrtf(fm_minf(sum, 1.0f));
    hunger = 1.0f - fm_minf(sum, 1.0f);                   /* a breed that minds: the emptier, the rougher and harder */
    food.rough += 0.35f * B->hungry * hunger;
    food.press = 0.35f * B->hungry * hunger;
    food.bright += 0.35f * (sum - 0.5f);                  /* a fuller bowl: a fuller, brighter voice */
    food.second = a > 0.0f && b > 0.0f ? fm_minf(a, b) / fm_maxf(a, b) : 0.0f;   /* both bowls: two voices */
}

int ce_call_of(uint32_t zone, uint32_t amt, uint32_t breed)
{
    const ce_temper_t *t = &TEMPER[breed % NBREED];
    switch (zone) {
    case ZONE_CHIN:
        return CALL_PURR;
    case ZONE_EARS:
        return amt < t->trill ? CALL_CHIRP : amt < t->chatter ? CALL_TRILL : CALL_CHATTER;
    case ZONE_TAIL:
        return CALL_YOWL;
    case ZONE_BELLY:
        return amt < t->line ? CALL_BEG : amt < t->line + 3u ? CALL_GROWL : amt < t->line + 6u ? CALL_HISS : CALL_SPIT;
    default:
        return CALL_MIAOW;
    }
}

uint32_t ce_amount(const ce_params_t *p)
{
    uint32_t a = p->amt[p->zone % NZONE] + (p->wheel * AMT_MAX + 63u) / 127u;
    return a > AMT_MAX ? AMT_MAX : a;
}

static void set_oq(voice_t *v, float oq)
{
    v->oq = fm_clampf(oq, 0.12f, 0.92f);
    v->inv_oq = 1.0f / v->oq;
}

/* the mouth at pos (0 m, 1 ee, 2 ah, 3 oo), for this cat; wide: how far it opens on "ah" */
static void set_vowel(voice_t *v, float pos, float tract, float wide)
{
    uint32_t i = (uint32_t)pos, k;
    float fr, d;
    if (i > 2u)
        i = 2u;
    fr = fm_clampf(pos - (float)i, 0.0f, 1.0f);
    for (k = 0; k < 3u; k++) {
        static const float Q[3] = {5.0f, 8.0f, 9.0f};
        float f = VOW_F[i][k] + (VOW_F[i + 1u][k] - VOW_F[i][k]) * fr;
        float g = VOW_G[i][k] + (VOW_G[i + 1u][k] - VOW_G[i][k]) * fr;
        if (k == 0u) {
            float ah = 1.0f - fm_fabsf(pos - 2.0f);       /* how much of "ah" this is */
            if (ah > 0.0f)
                f *= 1.0f + (wide - 1.0f) * ah;
            g *= 1.0f - 0.5f * food.nasal;
        } else if (k == 1u) {
            g *= 1.0f + 1.2f * food.nasal;
        }
        svf_set(&v->f[k], f * tract * food.shift, Q[k] * food.q);
        v->fg[k] = g;
    }
    d = VOW_D[i] + (VOW_D[i + 1u] - VOW_D[i]) * fr;
    v->direct = d * (1.0f + 0.6f * food.nasal);
    v->open = pos < 1.0f ? 0.25f * pos : pos < 2.0f ? 0.25f + 0.75f * (pos - 1.0f) : 1.0f - 0.8f * (pos - 2.0f);
}

/* the voice's pitch: the key, this cat's octave, st semitones from it */
static void set_pitch(voice_t *v, float st, const who_t *w)
{
    float f = hz_of((float)v->note + w->shift + st + bend_st);
    v->inc_base = fm_clampf(f, 8.0f, 5000.0f) * (1.0f / SR);
}

/* the voice as the bowls and the key's force colour it: tense 0 (lax) .. 1 (pressed) */
static void set_source(voice_t *v, float tense, float breath, float rough, const who_t *w)
{
    float b, r = rough + food.rough + w->rough;
    tense = fm_clampf(tense + B->tense + food.press, 0.0f, 1.0f);
    b = 0.1f + food.bright + 0.9f * (tense - 0.5f);
    set_oq(v, 0.74f - 0.34f * tense + food.oq);
    v->oq2 = v->oq;
    v->inv_oq2 = v->inv_oq;
    v->tilt_c = 1.0f - fm_expf(-2.0f * PI * fm_clampf(3500.0f * fm_exp2f(1.6f * b), 500.0f, 16000.0f) * (1.0f / SR));
    v->voiced = 0.62f * fm_rsqrtf(v->oq);
    v->noise_fix = 0.02f * (breath + food.breath + w->breath);
    v->noise_mod = 0.55f * (breath + food.breath + w->breath);
    v->jit = 0.004f + 0.035f * r;
    v->shim = 0.03f + 0.5f * r;
    v->sub = fm_minf(food.sub + 0.6f * rough + B->sub, 0.85f);
    v->g2 = food.second * 0.8f;
    v->inc2 = v->inc_base * 1.0058f;                      /* the second bowl's voice: ten cents sharp */
}

static void off(voice_t *v)
{
    v->on = 0;
    v->amp_t = 0.0f;
}
/* a held call let go: fade over ms, then free */
static int released(voice_t *v, float ms)
{
    if (v->on != 2u)
        return 0;
    v->amp_t = 0.0f;
    v->amp_c = one_pole(ms * 0.3f);
    v->trel += DT;
    if (v->trel * 1000.0f > ms)
        off(v);
    return 1;
}

static void ctl_miaow(voice_t *v, const who_t *w, float mood)
{
    float ts = w->time * (0.6f + 0.08f * mood), tm = 0.05f * ts, te = tm + 0.09f * ts, ta = te + 0.15f * ts;
    float fall = ((five ? 8.0f : 5.5f) - 2.0f * v->vel) * B->arch, pos, amp, st, t = v->t;
    float wide = 0.9f + 0.22f * v->vel, under = -3.0f * B->arch;
    if (t < 0.0f) {                      /* the pause before it answers back */
        v->amp_t = 0.0f;
        v->open = 0.0f;
        return;
    }
    if (v->on == 2u && t >= ta) {        /* let go (a tap still opens the mouth first): ah - oo, the pitch falls */
        float r = v->trel / ((B->lift > 0.0f ? 0.17f : 0.30f) * ts), r1;
        v->trel += DT;
        if (r >= 1.0f) {
            if (B->talk > 0.0f && !v->talked) {   /* a breed that has the last word: a second, smaller miaow */
                v->talked = 1;
                v->t = -(0.20f + 0.10f * fm_fabsf(rnd(&v->rng))) - DT;
                v->trel = 0.0f;
                v->vel *= B->talk;
                v->amp_t = 0.0f;
                return;
            }
            off(v);
            return;
        }
        r1 = 1.0f - r;
        amp = r1 * fm_sqrtf(r1);
        if (B->lift > 0.0f) {            /* a chirrup: it ends going up, the mouth closing */
            pos = 2.0f - 1.2f * r;
            st = B->lift * r;
        } else {
            pos = 2.0f + smooth01(r * 1.15f);
            st = -fall * r * r;
        }
    } else if (t < tm) {                 /* m: lips shut, the hum */
        pos = 0.0f;
        amp = 0.45f * t / tm;
        st = under;
    } else if (t < te) {                 /* m - ee */
        float x = (t - tm) / (te - tm);
        pos = x;
        amp = 0.45f + 0.35f * x;
        st = under * (1.0f - smooth01(x * 0.8f));
    } else if (t < ta) {                 /* ee - ah: the mouth opens, the pitch arrives a little over the key */
        float x = (t - te) / (ta - te);
        pos = 1.0f + x;
        amp = 0.80f + 0.20f * x;
        st = under * (1.0f - smooth01(0.8f + 0.2f * x)) + 0.35f * v->vel * fm_sin_turns(0.5f * x);
    } else {                             /* held on "ah", at the key */
        float h = t - ta;
        pos = 2.0f;
        amp = 1.0f;
        st = 0.06f * B->vib * fm_sin_turns(h * 5.3f - fm_floorf(h * 5.3f)) * smooth01(h * 2.0f);
        if (five) {                      /* 5 am: the wail wanders between "ah" and "ee" and will not stop */
            float ph = h * 0.9f;
            pos = 2.0f - 0.7f * (0.5f - 0.5f * fm_cosf(2.0f * PI * (ph - fm_floorf(ph))));
        }
    }
    set_pitch(v, st, w);
    set_source(v, 0.25f + 0.75f * v->vel, 0.0f, 0.0f, w);
    set_vowel(v, pos, w->tract, wide);
    if (five && t < te)                  /* "mrr": the start is rolled */
        amp *= 0.6f + 0.4f * fm_sin_turns(t * 27.0f - fm_floorf(t * 27.0f));
    if (B->roll > 0.0f && t < 0.42f)     /* "prrr-": a breed whose miaow starts as a trill */
        amp *= 1.0f - B->roll * (0.5f - 0.5f * fm_sin_turns(t * 24.0f - fm_floorf(t * 24.0f))) * (1.0f - smooth01((t - 0.24f) * (1.0f / 0.18f)));
    v->amp_t = amp * (0.30f + 0.70f * v->vel) * w->loud;
    v->amp_c = one_pole(3.0f);
}

static void ctl_yowl(voice_t *v, const who_t *w, float mood)
{
    float ts = w->time, t = v->t, rise = smooth01(t / (0.55f * ts)), pos, st, amp = fm_minf(t / 0.06f, 1.0f), wr, x;
    wr = (1.2f + 0.12f * mood) * t;
    x = 0.5f - 0.5f * fm_cosf(2.0f * PI * (wr - fm_floorf(wr)));
    pos = t < 0.3f * ts ? 1.4f * t / (0.3f * ts) : 1.4f + (0.6f + 0.9f * x) * smooth01((t - 0.3f * ts) * 4.0f);
    st = -7.0f * (1.0f - rise) + (0.12f + 0.045f * mood) * (1.0f + 0.5f * (B->vib - 1.0f)) * fm_sin_turns(t * 4.6f - fm_floorf(t * 4.6f)) * rise;
    if (v->on == 2u) {                   /* let go: a long fall */
        float r = v->trel / (0.5f * ts);
        v->trel += DT;
        if (r >= 1.0f) {
            off(v);
            return;
        }
        st -= 9.0f * r * r;
        pos = pos + (3.0f - pos) * r;
        amp *= (1.0f - r);
    }
    set_pitch(v, st, w);
    set_source(v, 0.55f + 0.45f * v->vel, 0.0f, 0.10f + 0.035f * mood, w);
    set_vowel(v, pos, w->tract, 1.05f);
    v->amp_t = amp * (0.35f + 0.65f * v->vel) * w->loud;
    v->amp_c = one_pole(4.0f);
}

/* ears: a chirp is over by itself, short and rising */
static void ctl_chirp(voice_t *v, const who_t *w, float mood)
{
    float dur = (0.09f + 0.02f * mood) * (0.6f + 0.4f * w->time), x = v->t / dur;
    if (x >= 1.0f) {
        off(v);
        return;
    }
    set_pitch(v, -4.0f + 4.0f * smooth01(x * 1.3f), w);
    set_source(v, 0.5f + 0.4f * v->vel, 0.1f, 0.0f, w);
    set_vowel(v, 0.8f + x, w->tract, 1.0f);
    v->amp_t = fm_sin_turns(0.5f * x) * (0.4f + 0.6f * v->vel) * w->loud;
    v->amp_c = one_pole(2.0f);
}

/* a trill: the chirp rolled ("prrr"), about 25 flutters a second, rising to the key; a lift at the end */
static void ctl_trill(voice_t *v, const who_t *w, float mood)
{
    float ts = 0.6f + 0.4f * w->time, t = v->t, up = smooth01(t / (0.28f * ts)), fl = (20.0f + mood) * t, amp, st;
    amp = fm_minf(t / 0.03f, 1.0f) * (0.55f + 0.45f * fm_sin_turns(fl - fm_floorf(fl)));
    st = -5.0f * (1.0f - up);
    if (v->on == 2u) {
        float r = v->trel / 0.09f;
        v->trel += DT;
        if (r >= 1.0f) {
            off(v);
            return;
        }
        st += 2.0f * r;
        amp *= 1.0f - r;
    }
    set_pitch(v, st, w);
    set_source(v, 0.4f + 0.4f * v->vel, 0.15f, 0.0f, w);
    set_vowel(v, 0.2f + 0.9f * up, w->tract, 1.0f);
    v->amp_t = amp * (0.4f + 0.6f * v->vel) * w->loud;
    v->amp_c = one_pole(2.0f);
}

/* chatter (at a bird through the window): short calls 8 to 11 a second, the teeth clicking at each */
static void ctl_chatter(voice_t *v, const who_t *w, float mood)
{
    float per = 1.0f / ((8.0f + 0.7f * (mood - (float)T->chatter)) * B->chat), x;
    if (released(v, 40.0f))
        return;
    if (v->t == 0.0f || v->ev_t >= per) {
        v->ev_t = 0.0f;
        v->ev_st = 0.6f * rnd(&v->rng);
        v->burst = 0.30f;
        v->burst_dec = 1.0f - one_pole(4.0f);
    }
    x = v->ev_t / per;
    v->ev_t += DT;
    set_pitch(v, v->ev_st - 1.5f * (1.0f - smooth01(x * 4.0f)), w);
    set_source(v, 0.6f, 0.2f, 0.0f, w);
    set_vowel(v, 1.2f + 0.6f * x, w->tract, 1.0f);
    v->amp_t = x < 0.45f ? (0.35f + 0.65f * v->vel) * w->loud : 0.0f;
    v->amp_c = one_pole(4.0f);
}

/* a purr's breath: in and out, each phase a little different in length; a dip where it turns */
static float breath(voice_t *v, const who_t *w, float slow)
{
    float edge;
    if (v->t == 0.0f) {
        v->br_in = 0;
        v->br_t = 0.0f;
        v->br_len = 0.56f * slow;
    }
    v->br_t += DT;
    if (v->br_t >= v->br_len) {
        v->br_in ^= 1u;
        v->br_t = 0.0f;
        v->br_len = (v->br_in ? 0.64f : 0.57f) * slow * (0.6f + 0.4f * w->time) * (1.0f + 0.10f * rnd(&v->rng));
    }
    edge = fm_minf(v->br_t, v->br_len - v->br_t);
    return 0.12f + 0.88f * smooth01(edge / 0.07f);
}

/* the purr; cry: the miaow inside it (a cat asking for food), 0 none */
static void ctl_purr(voice_t *v, const who_t *w, float mood, float cry)
{
    float env = breath(v, w, 1.0f + 0.02f * mood), in = v->br_in ? 1.0f : 0.0f, body, rate;
    float key = ((float)v->note - 72.0f) * (1.0f / 12.0f);
    if (released(v, 140.0f))
        return;
    rate = 25.0f * fm_exp2f(0.10f * key) * (1.0f + 0.03f * (in - 0.5f) * 2.0f) * (1.0f - 0.005f * mood) * B->purr_rate;
    v->inc_base = rate * (1.0f / SR);
    body = fm_clampf(hz_of((float)v->note + w->shift - 12.0f + bend_st), 110.0f, 520.0f) * B->purr_body;   /* the chest: tuned to the key */
    set_oq(v, in > 0.5f ? 0.26f : 0.20f);
    v->voiced = 0.75f;
    v->jit = 0.035f;
    v->shim = 0.18f;
    v->sub = 0.0f;
    v->tilt_c = in > 0.5f ? 0.80f : 0.60f;
    v->noise_fix = 0.004f + 0.01f * food.breath;
    v->noise_mod = (in > 0.5f ? 0.26f : 0.15f) * (1.0f + 2.0f * food.breath + w->breath);
    svf_set(&v->f[0], body * food.shift, 2.5f);
    svf_set(&v->f[1], (in > 0.5f ? 1200.0f : 950.0f) * w->tract * food.shift, 3.0f * food.q);
    svf_set(&v->f[2], (in > 0.5f ? 3100.0f : 2600.0f) * w->tract * food.shift, 4.0f * food.q);
    v->fg[0] = 0.8f;
    v->fg[1] = 0.75f;
    v->fg[2] = in > 0.5f ? 0.45f : 0.30f;
    v->direct = 0.06f;
    v->open = 0.0f;
    if (cry > 0.0f) {                    /* the cry: voiced at the key, swelling on each breath out */
        float sw = fm_sin_turns(0.5f * v->br_t / v->br_len);
        v->inc2 = fm_clampf(hz_of((float)v->note + w->shift + bend_st - 0.5f * (1.0f - sw)), 60.0f, 3000.0f) * (1.0f / SR);
        v->oq2 = 0.6f;
        v->inv_oq2 = 1.0f / 0.6f;
        v->g2 = cry * sw * (in > 0.5f ? 0.2f : 1.0f);
        v->direct = 0.45f;
        v->open = 0.3f * cry * sw;
    } else {
        v->g2 = 0.0f;
    }
    v->amp_t = (in > 0.5f ? 0.75f : 0.95f) * env * (0.50f + 0.03f * mood) * (0.5f + 0.5f * v->vel) * w->loud * B->purr_loud;
    v->amp_c = one_pole(12.0f);
}

/* past the belly's red line: a growl, low and rough, rumbling */
static void ctl_growl(voice_t *v, const who_t *w, float mood)
{
    float t = v->t, hot = (mood - (float)T->line) * 0.5f, am = 23.0f * t, f;
    if (released(v, 160.0f))
        return;
    f = fm_clampf(hz_of((float)v->note + w->shift - 24.0f + bend_st), 55.0f, 190.0f);
    v->inc_base = f * (1.0f / SR);
    set_source(v, 0.75f, 0.35f, 0.55f + 0.15f * hot, w);
    v->g2 = 0.0f;
    set_vowel(v, 0.35f + 0.5f * hot, w->tract, 1.0f);
    v->amp_t = fm_minf(t / 0.08f, 1.0f) * (0.62f + 0.38f * fm_sin_turns(am - fm_floorf(am))) * (0.45f + 0.55f * v->vel) *
               (0.8f + 0.1f * hot) * w->loud;
    v->amp_c = one_pole(4.0f);
    v->open = 0.2f + 0.2f * hot;
}

/* a hiss: noise alone, in bands from about 2 kHz up; spit: an explosive start, and a bite when let go */
static void ctl_hiss(voice_t *v, const who_t *w, int spit)
{
    float t = v->t, kf = fm_exp2f(((float)v->note - 72.0f + bend_st) * (1.0f / 36.0f)) * fm_sqrtf(w->tract) * food.shift;
    float amp = (0.55f + 0.45f * fm_expf(-t * (1.0f / 0.9f))) * (0.35f + 0.65f * v->vel);
    v->voiced = 0.0f;
    v->g2 = 0.0f;
    v->noise_mod = 0.0f;
    v->noise_fix = 0.5f;
    v->direct = 0.02f;
    v->tilt_c = 1.0f;
    v->inc_base = 100.0f / SR;
    v->open = 0.9f;
    if (v->on == 2u) {
        if (spit && !v->bitten) {        /* the bite: the jaw snaps shut */
            v->bitten = 1;
            v->burst = 2.2f * (0.5f + 0.5f * v->vel);
            v->burst_dec = 1.0f - one_pole(5.0f);
            svf_set(&v->f[0], 900.0f * kf, 3.0f);
            svf_set(&v->f[1], 2100.0f * kf, 4.0f);
            svf_set(&v->f[2], 3900.0f * kf, 4.0f);
            v->fg[0] = 1.0f;
            v->fg[1] = 0.9f;
            v->fg[2] = 0.5f;
            v->amp = fm_maxf(v->amp, 0.8f);
        }
        v->noise_fix = 0.0f;
        v->open = 0.0f;
        if (spit) {
            v->amp_t = 0.8f;
            v->trel += DT;
            if (v->trel > 0.09f)
                off(v);
        } else {
            released(v, 130.0f);
        }
        return;
    }
    if (t == 0.0f && spit) {             /* the spit */
        v->burst = 2.4f * (0.5f + 0.5f * v->vel);
        v->burst_dec = 1.0f - one_pole(16.0f);
    }
    svf_set(&v->f[0], 2100.0f * kf, 2.2f);
    svf_set(&v->f[1], 4300.0f * kf, 2.6f);
    svf_set(&v->f[2], 7000.0f * kf, 3.0f);
    v->fg[0] = 0.55f;
    v->fg[1] = 1.0f;
    v->fg[2] = 0.8f;
    v->amp_t = amp * w->loud * (spit ? 0.8f : 1.0f);
    v->amp_c = one_pole(spit ? 5.0f : 25.0f);
}

static void voice_ctl(voice_t *v)
{
    const who_t *w = &W;
    ce_params_t p;
    uint32_t amt;
    int call;
    p.zone = P.zone;
    p.wheel = P.wheel;
    p.amt[p.zone % NZONE] = P.amt[p.zone % NZONE];
    amt = ce_amount(&p);
    call = ce_call_of(p.zone, amt, P.breed);
    if (v->on == 1u && call != v->call && v->call != CALL_CHIRP) {   /* the mood changed under a held key: the call
                                                                       * changes with it (a purr turns into a hiss) */
        v->call = (uint8_t)call;
        v->t = 0.0f;
        v->bitten = 0;
        v->g2 = 0.0f;
        meter.call = v->call;
    }
    switch (v->call) {
    case CALL_PURR:
        ctl_purr(v, w, (float)amt, 0.0f);
        break;
    case CALL_BEG:
        ctl_purr(v, w, 6.0f, 0.25f + 0.11f * (float)amt * ((float)BELLY_LINE / (float)T->line));
        break;
    case CALL_CHIRP:
        ctl_chirp(v, w, (float)amt);
        break;
    case CALL_TRILL:
        ctl_trill(v, w, (float)amt);
        break;
    case CALL_CHATTER:
        ctl_chatter(v, w, (float)amt);
        break;
    case CALL_YOWL:
        ctl_yowl(v, w, (float)amt);
        break;
    case CALL_GROWL:
        ctl_growl(v, w, (float)amt);
        break;
    case CALL_HISS:
    case CALL_SPIT:
        ctl_hiss(v, w, v->call == CALL_SPIT);
        break;
    default:
        ctl_miaow(v, w, (float)amt);
        break;
    }
    v->amp_t *= food.level;
    v->t += DT;
    v->inc_base = fm_clampf(v->inc_base, 0.0001f, 0.45f);
    if (v->fresh) {                      /* a new call starts on a new pulse */
        v->fresh = 0;
        v->ph = 0.0f;
    }
}

/* one glottal pulse: the flow's slope, 0 while the throat is shut; its closing step is rounded off (polyBLEP) so a
 * high voice does not alias */
static inline __attribute__((always_inline)) float glot(float ph, float inc, float inv_inc, float oq, float inv_oq)
{
    float y = 0.0f, d = ph - oq;
    if (d < 0.0f) {
        float x = ph * inv_oq;
        y = x * (2.0f - 3.0f * x);
        if (d > -inc) {
            float t = d * inv_inc;
            y += 0.5f * (t * t + 2.0f * t + 1.0f);
        }
    } else if (d < inc) {
        float t = d * inv_inc;
        y += 0.5f * (2.0f * t - t * t - 1.0f);
    }
    return y;
}

static void voice_run(voice_t *v, float *bus, uint32_t n)
{
    uint32_t i, rng = v->rng;
    float ph = v->ph, inc = v->inc_base * v->jfac, inv_inc = 1.0f / inc, ph2 = v->ph2, amp = v->amp, tz = v->tilt_z;
    float cyc = v->cyc;
    float burst = v->burst, lp;
    const float inc2 = v->g2 > 0.0f ? fm_minf(v->inc2, 0.45f) : 0.0f, inv_inc2 = inc2 > 0.0f ? 1.0f / inc2 : 0.0f;
    for (i = 0; i < n; i++) {
        float g, nz, e, y;
        ph += inc;
        if (ph >= 1.0f) {                /* a new pulse: its length and level differ a little from the last */
            ph -= 1.0f;
            v->jfac = 1.0f + v->jit * rnd(&rng);
            inc = v->inc_base * v->jfac;
            inv_inc = 1.0f / inc;
            cyc = 1.0f - v->shim * fm_fabsf(rnd(&rng));
            v->subtog ^= 1u;
            if (v->subtog)
                cyc *= 1.0f - v->sub;    /* every other pulse weaker: the octave below */
        }
        g = glot(ph, inc, inv_inc, v->oq, v->inv_oq) * cyc * v->voiced;
        if (inc2 > 0.0f) {
            ph2 += inc2;
            if (ph2 >= 1.0f)
                ph2 -= 1.0f;
            g += glot(ph2, inc2, inv_inc2, v->oq2, v->inv_oq2) * v->g2 * 0.8f;
        }
        nz = rnd(&rng);
        e = g + nz * (v->noise_fix + burst + (ph < v->oq ? v->noise_mod : 0.0f));   /* breath, let through as the throat opens */
        burst *= v->burst_dec;
        tz += v->tilt_c * (e - tz);
        y = v->direct * tz;
        y += v->fg[0] * svf_run(&v->f[0], tz, &lp);
        y += v->fg[1] * svf_run(&v->f[1], tz, &lp);
        y += v->fg[2] * svf_run(&v->f[2], tz, &lp);
        amp += (v->amp_t - amp) * v->amp_c;
        bus[i] += y * amp;
    }
    v->ph = ph;
    v->ph2 = ph2;
    v->amp = amp;
    v->tilt_z = fm_flush(tz);
    v->cyc = cyc;
    v->burst = burst < 1e-5f ? 0.0f : burst;
    v->rng = rng;
    for (i = 0; i < 3u; i++) {
        v->f[i].ic1 = fm_flush(v->f[i].ic1);
        v->f[i].ic2 = fm_flush(v->f[i].ic2);
    }
}

static void voice_start(int note, int vel)
{
    voice_t *v = 0;
    uint32_t i, oldest = 0xFFFFFFFFu;
    ce_params_t p;
    for (i = 0; i < CE_VOICES; i++)      /* the same key again: the same cat */
        if (vo[i].on && vo[i].note == note)
            v = &vo[i];
    for (i = 0; i < CE_VOICES && !v; i++)
        if (!vo[i].on && vo[i].amp < 0.001f)
            v = &vo[i];
    if (!v)                              /* all calling: the one let go longest ago, else the oldest */
        for (i = 0; i < CE_VOICES; i++) {
            uint32_t a = vo[i].age + (vo[i].on == 1u ? 0x40000000u : 0u);
            if (a < oldest) {
                oldest = a;
                v = &vo[i];
            }
        }
    p.zone = P.zone;
    p.wheel = P.wheel;
    p.amt[p.zone % NZONE] = P.amt[p.zone % NZONE];
    v->call = (uint8_t)ce_call_of(p.zone, ce_amount(&p), P.breed);
    v->on = 1;
    v->note = (uint8_t)note;
    v->vel = (float)vel * (1.0f / 127.0f);
    v->t = v->trel = 0.0f;
    v->bitten = 0;
    v->talked = 0;
    v->burst = 0.0f;
    v->burst_dec = 0.99f;
    v->ev_t = 0.0f;
    v->g2 = 0.0f;
    v->cyc = 1.0f;
    v->age = ++age_now;
    v->rng = v->rng * 22695477u + (uint32_t)note * 7919u + age_now + 1u;
    v->jfac = 1.0f;
    v->fresh = 1;
    if (v->inc_base <= 0.0f)
        v->inc_base = 100.0f / SR;
    meter.call = v->call;
}

static void voice_stop(int note)
{
    uint32_t i;
    for (i = 0; i < CE_VOICES; i++)
        if (vo[i].on == 1u && vo[i].note == note) {
            vo[i].on = 2;
            vo[i].trel = 0.0f;
        }
}

/* ------------------------------------------------------- things off the shelf --- */
/* each thing's fall and crash: a scrape as it leaves the shelf, the fall, then what it is made of. Partials that ring
 * (Hz, level, how long), the hits that strike them (after the landing: s, level), a band of noise, and loose bits */
typedef struct {
    float f, a, ms;
} part_t;
typedef struct {
    float fall;
    part_t p[6];
    float hit_t[4], hit_g[4];
    float nz_f, nz_q, nz_a, nz_ms;
    float bits, bits_s;                  /* loose bits a second, for this long: each strikes one partial */
    float buzz;                          /* a phone face down on the floor, ringing */
} thing_t;
static const thing_t THING[NTHING] = {
    {0.40f,                              /* mug: a clunk, china ringing, a few shards */
     {{190.0f, 0.9f, 70.0f}, {1130.0f, 0.5f, 110.0f}, {2610.0f, 0.4f, 140.0f}, {4270.0f, 0.3f, 90.0f},
      {6120.0f, 0.2f, 60.0f}, {3350.0f, 0.25f, 120.0f}},
     {0.0f, 0.11f, 0.19f, -1.0f}, {1.0f, 0.45f, 0.25f, 0.0f}, 2600.0f, 1.2f, 0.5f, 45.0f, 14.0f, 0.35f, 0.0f},
    {0.42f,                              /* plant: the pot's thud, soil, leaves */
     {{110.0f, 1.0f, 110.0f}, {245.0f, 0.5f, 80.0f}, {610.0f, 0.2f, 50.0f}, {0.0f, 0.0f, 1.0f},
      {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}},
     {0.0f, 0.16f, -1.0f, -1.0f}, {1.0f, 0.3f, 0.0f, 0.0f}, 1400.0f, 0.7f, 0.9f, 260.0f, 0.0f, 0.0f, 0.0f},
    {0.38f,                              /* keys: metal, bouncing three times */
     {{2140.0f, 0.5f, 220.0f}, {3170.0f, 0.5f, 260.0f}, {4390.0f, 0.4f, 200.0f}, {5830.0f, 0.4f, 240.0f},
      {7410.0f, 0.3f, 180.0f}, {9020.0f, 0.2f, 150.0f}},
     {0.0f, 0.09f, 0.15f, 0.19f}, {1.0f, 0.6f, 0.4f, 0.25f}, 6000.0f, 1.5f, 0.25f, 25.0f, 22.0f, 0.3f, 0.0f},
    {0.40f,                              /* glass: it shatters, the bits keep tinkling */
     {{3210.0f, 0.4f, 160.0f}, {4630.0f, 0.4f, 190.0f}, {5980.0f, 0.4f, 140.0f}, {7350.0f, 0.3f, 170.0f},
      {8900.0f, 0.3f, 120.0f}, {11200.0f, 0.2f, 90.0f}},
     {0.0f, -1.0f, -1.0f, -1.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, 5200.0f, 0.8f, 1.0f, 70.0f, 38.0f, 0.6f, 0.0f},
    {0.41f,                              /* phone: plastic, two bounces, then it buzzes */
     {{720.0f, 0.8f, 22.0f}, {1410.0f, 0.6f, 18.0f}, {2380.0f, 0.3f, 14.0f}, {0.0f, 0.0f, 1.0f},
      {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}},
     {0.0f, 0.13f, -1.0f, -1.0f}, {1.0f, 0.5f, 0.0f, 0.0f}, 1800.0f, 1.0f, 0.4f, 12.0f, 0.0f, 0.0f, 0.5f},
};
#define NCRASH 2u
typedef struct {
    uint8_t on, obj, hit;
    float vel, t;
    float ph[6], a[6], dec[6];
    float nz, nz_dec, wh;
    float bz;
    svf_t band;
    uint32_t rng;
} crash_t;
static crash_t cr[NCRASH];

static void crash_start(int obj, int vel)
{
    crash_t *c = cr[0].on && !cr[1].on ? &cr[1] : cr[0].on && cr[0].t < cr[1].t ? &cr[1] : &cr[0];
    uint32_t k, seed = c->rng;
    for (k = 0; k < sizeof *c; k++)
        ((uint8_t *)c)[k] = 0;
    c->on = 1;
    c->obj = (uint8_t)(obj % (int)NTHING);
    c->vel = 0.4f + 0.6f * (float)vel * (1.0f / 127.0f);
    c->rng = seed * 1103515245u + 12345u + (uint32_t)obj;
    c->nz = 0.5f;                        /* the scrape off the shelf's edge */
    c->nz_dec = 1.0f - one_pole(18.0f);
    svf_set(&c->band, 900.0f, 1.5f);
}

static void crash_ctl(crash_t *c)
{
    const thing_t *d = &THING[c->obj];
    float t = c->t - d->fall;
    uint32_t k;
    if (c->hit == 0u && t >= 0.0f) {     /* it lands */
        svf_set(&c->band, d->nz_f, d->nz_q);
        for (k = 0; k < 6u; k++)
            c->dec[k] = 1.0f - one_pole(d->p[k].ms);
    }
    while (c->hit < 4u && d->hit_t[c->hit] >= 0.0f && t >= d->hit_t[c->hit]) {
        float g = d->hit_g[c->hit];
        for (k = 0; k < 6u; k++)
            c->a[k] += d->p[k].a * g * (0.8f + 0.2f * rnd(&c->rng));
        c->nz = d->nz_a * g;
        c->nz_dec = 1.0f - one_pole(d->nz_ms);
        c->hit++;
    }
    if (t >= 0.0f && t < d->bits_s && fm_fabsf(rnd(&c->rng)) < d->bits * DT) {   /* a loose bit lands */
        k = (c->rng >> 8) % 6u;
        c->a[k] += d->p[k].a * 0.5f * (1.0f - t / d->bits_s);
    }
    c->bz = 0.0f;
    if (d->buzz > 0.0f && t > 0.35f) {   /* buzz, buzz */
        float x = (t - 0.35f) * (1.0f / 0.42f);
        if (x - fm_floorf(x) < 0.55f && x < 2.0f)
            c->bz = d->buzz;
    }
    c->t += DT;
    if (t > (d->buzz > 0.0f ? 1.4f : 1.2f + d->bits_s))
        c->on = 0;
}

static void crash_run(crash_t *c, float *bus, uint32_t n)
{
    const thing_t *d = &THING[c->obj];
    float fall = c->t - DT < d->fall ? (c->t - DT) / d->fall : -1.0f, lp;
    uint32_t i, k;
    for (i = 0; i < n; i++) {
        float y = 0.0f;
        for (k = 0; k < 6u; k++) {
            if (c->a[k] < 1e-4f)
                continue;
            c->ph[k] += d->p[k].f * (1.0f / SR);
            if (c->ph[k] >= 1.0f)
                c->ph[k] -= 1.0f;
            y += c->a[k] * fm_sin_turns(c->ph[k]);
            c->a[k] *= c->dec[k];
        }
        if (c->nz > 1e-4f) {
            y += 1.6f * svf_run(&c->band, rnd(&c->rng) * c->nz, &lp);
            c->nz *= c->nz_dec;
        }
        if (fall >= 0.0f) {              /* falling: a thin whistle downwards, louder as it nears the floor */
            c->wh += (1700.0f - 1200.0f * fall * fall) * (1.0f / SR);
            if (c->wh >= 1.0f)
                c->wh -= 1.0f;
            y += 0.05f * fall * fm_sin_turns(c->wh);
        }
        if (c->bz > 0.0f) {              /* the phone's motor: 170 Hz, rattling on the floor */
            c->wh += 170.0f / SR;
            if (c->wh >= 1.0f)
                c->wh -= 1.0f;
            y += c->bz * (c->wh < 0.5f ? 0.22f : -0.22f) * (0.7f + 0.3f * rnd(&c->rng));
        }
        bus[i] += y * c->vel * 0.2f;
    }
}

/* ------------------------------------------- the shelf's effects, the room, out --- */
#define COMB_N 1400u
#define AP_N 600u
#define PRE_N 8192u
#define ECHO_N 8192u
#define BOX_N 256u
static const uint16_t COMB_LEN[8] = {1116, 1188, 1277, 1356, 1139, 1211, 1300, 1379};
static const uint16_t AP_LEN[4] = {556, 441, 579, 464};
static const uint16_t BOX_LEN[3] = {84, 137, 190};
static struct {
    float *comb[8], *ap[4], *pre, *echo, *box[3];
    uint16_t ci[8], ai[4], bi[3];
    float cf[8], bf[3];
    uint32_t pw, ew;
    /* the settings glide: no click when a knob turns */
    float fb, damp, wet, dry, slap, boxmix, duvet, pre_s;
    float t_fb, t_damp, t_wet, t_dry, t_slap, t_boxmix, t_duvet;
    float door_c, t_door_c, door_g, t_door_g;
    float dz[2][2];                      /* the door, two poles a side */
    svf_t duv;
    /* the shelf */
    float drive, crush, ring, phone, echo_mix;      /* each 0..1, gliding to its switch */
    float hold, ring_ph, ph_lp, ph_hp, echo_hp;
    uint32_t hold_n;
} fx;

void ce_init(float *arena)
{
    uint32_t i;
    for (i = 0; i < 8u; i++, arena += COMB_N)
        fx.comb[i] = arena;
    for (i = 0; i < 4u; i++, arena += AP_N)
        fx.ap[i] = arena;
    fx.pre = arena;
    arena += PRE_N;
    fx.echo = arena;
    arena += ECHO_N;
    for (i = 0; i < 3u; i++, arena += BOX_N)
        fx.box[i] = arena;
    fx.dry = fx.t_dry = 1.0f;
    fx.door_c = fx.t_door_c = 1.0f;
    fx.door_g = fx.t_door_g = 1.0f;
    for (i = 0; i < CE_VOICES; i++) {
        vo[i].rng = 0x1234567u * (i + 1u);
        vo[i].burst_dec = 0.99f;
    }
    cr[0].rng = 77u;
    cr[1].rng = 991u;
    svf_set(&fx.duv, 900.0f, 0.7f);
}

/* where the cat is, as targets the render glides to */
static void room_ctl(void)
{
    float far = (float)P.far * (1.0f / (float)FAR_MAX), door = (float)P.door * (1.0f / (float)DOOR_MAX), rt = 0.3f, wet = 0.0f;
    float damp = 0.3f, slap = 0.0f, box = 0.0f, duv = 0.0f, pre = 0.004f;
    switch (P.room) {
    case ROOM_BOX:                       /* cardboard: no echo at all, only the box's own short ring */
        box = 0.5f + 0.4f * far;
        rt = 0.2f;
        wet = 0.02f;
        damp = 0.7f;
        break;
    case ROOM_BATH:                      /* tiles: bright and quick */
        rt = 1.1f;
        wet = 0.22f + 0.5f * far;
        damp = 0.12f;
        pre = 0.008f;
        break;
    case ROOM_HALL:                      /* a long dark hallway: a slow tail and one echo off the far wall */
        rt = 2.8f;
        wet = 0.25f + 0.6f * far;
        damp = 0.55f;
        slap = 0.25f + 0.25f * far;
        pre = 0.14f;
        break;
    case ROOM_DUVET:                     /* under the duvet: everything above 900 Hz is gone */
        duv = 1.0f;
        rt = 0.2f;
        wet = 0.0f;
        break;
    default:                             /* on your lap: close and dry */
        rt = 0.35f;
        wet = 0.03f + 0.12f * far;
        damp = 0.5f;
        break;
    }
    fx.t_fb = fm_exp2f(-3.0f * 3.3219f * 1234.0f / (rt * SR));   /* the tail's length as the combs' feedback */
    fx.t_damp = damp;
    fx.t_wet = wet;
    fx.t_dry = 1.0f - 0.45f * far;
    fx.t_slap = slap;
    fx.t_boxmix = box;
    fx.t_duvet = duv;
    fx.pre_s = pre;
    svf_set(&fx.duv, 900.0f * (1.0f - 0.4f * far), 0.7f);
    fx.t_door_c = 1.0f - fm_expf(-2.0f * PI * 17000.0f * fm_exp2f(-4.2f * door) * (1.0f / SR));   /* shut: 900 Hz */
    fx.t_door_g = 1.0f - 0.2f * door;
}

static inline float glide(float *v, float t)
{
    *v += (t - *v) * 0.02f;
    return *v;
}

/* the mono bus through the shelf and the room into lr (24-bit) */
static void fx_run(const float *bus, const float *crash, int32_t *lr, uint32_t n, float gain)
{
    uint32_t i, k, off = P.off;
    float fb = glide(&fx.fb, fx.t_fb), damp = glide(&fx.damp, fx.t_damp), wet = glide(&fx.wet, fx.t_wet);
    float dry = glide(&fx.dry, fx.t_dry), slap = glide(&fx.slap, fx.t_slap), boxmix = glide(&fx.boxmix, fx.t_boxmix);
    float duvet = glide(&fx.duvet, fx.t_duvet), dc = glide(&fx.door_c, fx.t_door_c), dg = glide(&fx.door_g, fx.t_door_g);
    float drive = glide(&fx.drive, off >> THING_MUG & 1u ? 1.0f : 0.0f);
    float crush = glide(&fx.crush, off >> THING_PLANT & 1u ? 1.0f : 0.0f);
    float ring = glide(&fx.ring, off >> THING_KEYS & 1u ? 1.0f : 0.0f);
    float echo = glide(&fx.echo_mix, off >> THING_GLASS & 1u ? 1.0f : 0.0f);
    float phone = glide(&fx.phone, off >> THING_PHONE & 1u ? 1.0f : 0.0f);
    const uint32_t pre_d = (uint32_t)(fx.pre_s * SR), slap_d = (uint32_t)(0.14f * SR);
    for (i = 0; i < n; i++) {
        float x = bus[i], l, r, in, rl = 0.0f, rr = 0.0f, lp;
        /* the shelf: what is on the floor colours the voice */
        if (drive > 0.001f)              /* spilt tea: hot, overdriven */
            x += drive * (0.55f * fm_tanhf(x * 4.0f) - x);
        if (crush > 0.001f) {            /* soil: grit, the sound in coarse grains */
            if (++fx.hold_n >= 6u) {
                fx.hold_n = 0;
                fx.hold = fm_floorf(x * 20.0f + 0.5f) * (1.0f / 20.0f);
            }
            x += crush * (fx.hold - x);
        }
        if (ring > 0.001f) {             /* keys: a metal jangle on every sound */
            fx.ring_ph += 1430.0f / SR;
            if (fx.ring_ph >= 1.0f)
                fx.ring_ph -= 1.0f;
            x += ring * 0.85f * (x * fm_sin_turns(fx.ring_ph) * 1.4f - x);
        }
        if (phone > 0.001f) {            /* phone: heard down a phone line, 400 to 3000 Hz */
            float y;
            fx.ph_lp += 0.35f * (x - fx.ph_lp);
            fx.ph_hp += 0.055f * (fx.ph_lp - fx.ph_hp);
            y = fm_clampf((fx.ph_lp - fx.ph_hp) * 2.2f, -0.6f, 0.6f);
            x += phone * (y - x);
        }
        {                                /* glass: shards, a thin echo that repeats */
            float d = fx.echo[(fx.ew - 7600u) & (ECHO_N - 1u)];
            fx.echo_hp += 0.08f * (d - fx.echo_hp);
            d -= fx.echo_hp;
            fx.echo[fx.ew++ & (ECHO_N - 1u)] = (x + 0.5f * d) * echo;
            x += 0.6f * d;
        }
        x += crash[i];
        /* the room */
        if (boxmix > 0.001f) {
            float s = 0.0f;
            for (k = 0; k < 3u; k++) {
                float y = fx.box[k][fx.bi[k]];
                fx.bf[k] += 0.45f * (y - fx.bf[k]);
                fx.box[k][fx.bi[k]] = x + 0.62f * fx.bf[k];
                if (++fx.bi[k] >= BOX_LEN[k])
                    fx.bi[k] = 0;
                s += y;
            }
            x += boxmix * (0.55f * x + 0.30f * s - x);
        }
        if (duvet > 0.001f) {
            svf_run(&fx.duv, x, &lp);
            x += duvet * (1.3f * lp - x);
        }
        fx.pre[fx.pw & (PRE_N - 1u)] = x;
        in = fx.pre[(fx.pw - pre_d) & (PRE_N - 1u)];
        l = r = dry * x + slap * fx.pre[(fx.pw - slap_d) & (PRE_N - 1u)];
        fx.pw++;
        if (wet > 0.0005f || fx.cf[0] != 0.0f) {
            in *= 0.11f;
            for (k = 0; k < 8u; k++) {
                float *b = fx.comb[k], y = b[fx.ci[k]];
                fx.cf[k] = fm_flush(y + damp * (fx.cf[k] - y));
                b[fx.ci[k]] = in + fb * fx.cf[k];
                if (++fx.ci[k] >= COMB_LEN[k])
                    fx.ci[k] = 0;
                if (k < 4u)
                    rl += y;
                else
                    rr += y;
            }
            for (k = 0; k < 4u; k++) {
                float *b = fx.ap[k], y = b[fx.ai[k]], *s = k < 2u ? &rl : &rr, o = y - *s;
                b[fx.ai[k]] = *s + 0.5f * y;
                if (++fx.ai[k] >= AP_LEN[k])
                    fx.ai[k] = 0;
                *s = o;
            }
            l += wet * rl * 3.0f;
            r += wet * rr * 3.0f;
        }
        /* the door between you and the cat, then a soft ceiling */
        fx.dz[0][0] += dc * (l - fx.dz[0][0]);
        fx.dz[0][1] += dc * (fx.dz[0][0] - fx.dz[0][1]);
        fx.dz[1][0] += dc * (r - fx.dz[1][0]);
        fx.dz[1][1] += dc * (fx.dz[1][0] - fx.dz[1][1]);
        l = fx.dz[0][1] * dg;
        r = fx.dz[1][1] * dg;
        l = fm_clampf(l, -1.5f, 1.5f);
        r = fm_clampf(r, -1.5f, 1.5f);
        l -= l * l * l * (4.0f / 27.0f);
        r -= r * r * r * (4.0f / 27.0f);
        lr[2u * i] = (int32_t)(l * gain);
        lr[2u * i + 1u] = (int32_t)(r * gain);
    }
    fx.dz[0][0] = fm_flush(fx.dz[0][0]);
    fx.dz[0][1] = fm_flush(fx.dz[0][1]);
    fx.dz[1][0] = fm_flush(fx.dz[1][0]);
    fx.dz[1][1] = fm_flush(fx.dz[1][1]);
}

/* -------------------------------------------------------------- the outside --- */
enum { EV_ON, EV_OFF, EV_KNOCK, EV_QUIET };
#define EVQ 32u
static volatile uint32_t ev_q[EVQ], ev_w, ev_r;
static void ev_put(uint32_t type, int a, int b)
{
    if (ev_w - ev_r < EVQ) {
        ev_q[ev_w % EVQ] = type | (uint32_t)(a & 0xFF) << 8 | (uint32_t)(b & 0xFF) << 16;
        ev_w = ev_w + 1u;
    }
}
void ce_note_on(int note, int vel) { ev_put(EV_ON, note, vel); }
void ce_note_off(int note) { ev_put(EV_OFF, note, 0); }
void ce_knock(int obj, int vel) { ev_put(EV_KNOCK, obj, vel); }
void ce_quiet(void) { ev_put(EV_QUIET, 0, 0); }
void ce_irq_note_on(int note, int vel) { voice_start(note, vel); }
void ce_irq_note_off(int note) { voice_stop(note); }
void ce_irq_knock(int obj, int vel) { crash_start(obj, vel); }
void ce_bend(float semitones) { bend_st = semitones; }
const ce_meter_t *ce_meter(void) { return &meter; }

void ce_set(const ce_params_t *p)
{
    uint32_t i;
    for (i = 0; i < sizeof P; i++)
        ((volatile uint8_t *)&P)[i] = ((const uint8_t *)p)[i];
}

void ce_panic(void)
{
    uint32_t i;
    for (i = 0; i < CE_VOICES; i++) {
        vo[i].on = 0;
        vo[i].amp = vo[i].amp_t = 0.0f;
    }
    cr[0].on = cr[1].on = 0;
}

void ce_render(int32_t *lr, uint32_t n, float gain)
{
    static float bus[CTL], crash[CTL];
    uint32_t i, k, done = 0;
    while (ev_r != ev_w) {
        uint32_t e = ev_q[ev_r % EVQ];
        int a = (int)(e >> 8 & 0xFFu), b = (int)(e >> 16 & 0xFFu);
        ev_r = ev_r + 1u;
        if ((e & 0xFFu) == EV_ON)
            voice_start(a, b);
        else if ((e & 0xFFu) == EV_OFF)
            voice_stop(a);
        else if ((e & 0xFFu) == EV_KNOCK)
            crash_start(a, b);
        else
            for (i = 0; i < CE_VOICES; i++)
                if (vo[i].on == 1u) {
                    vo[i].on = 2;
                    vo[i].trel = 0.0f;
                }
    }
    while (done < n) {
        uint32_t m = n - done < CTL ? n - done : CTL, sounding = 0;
        float mouth = 0.0f, purr = 0.0f, hiss = 0.0f, growl = 0.0f, chirp = 0.0f;
        uint8_t in = 0;
        for (i = 0; i < m; i++)
            bus[i] = crash[i] = 0.0f;
        who_blend();
        food_blend();
        room_ctl();
        for (k = 0; k < CE_VOICES; k++) {
            voice_t *v = &vo[k];
            if (!v->on && v->amp < 0.0005f) {
                v->amp = 0.0f;
                continue;
            }
            if (v->on)
                voice_ctl(v);
            voice_run(v, bus, m);
            sounding++;
            switch (v->call) {
            case CALL_PURR:
            case CALL_BEG:
                purr = fm_maxf(purr, v->amp * 1.6f);
                in |= v->br_in;
                mouth = fm_maxf(mouth, v->open * v->amp * 2.0f);
                break;
            case CALL_HISS:
            case CALL_SPIT:
                hiss = fm_maxf(hiss, v->amp * 1.5f + v->burst);
                break;
            case CALL_GROWL:
                growl = fm_maxf(growl, v->amp * 2.0f);
                break;
            case CALL_CHIRP:
            case CALL_TRILL:
            case CALL_CHATTER:
                chirp = fm_maxf(chirp, v->amp * 2.0f);
                mouth = fm_maxf(mouth, 0.5f * v->amp * 2.0f);
                break;
            default:
                mouth = fm_maxf(mouth, v->open * fm_minf(v->amp * 2.5f, 1.0f));
                break;
            }
        }
        for (k = 0; k < NCRASH; k++)
            if (cr[k].on) {
                crash_ctl(&cr[k]);
                crash_run(&cr[k], crash, m);
            }
        fx_run(bus, crash, lr + 2u * done, m, gain * 1.25f);
        meter.mouth = fm_minf(mouth, 1.0f);
        meter.purr = fm_minf(purr, 1.0f);
        meter.hiss = fm_minf(hiss, 1.0f);
        meter.growl = fm_minf(growl, 1.0f);
        meter.chirp = fm_minf(chirp, 1.0f);
        meter.breath_in = in;
        meter.voices = (uint8_t)sounding;
        done += m;
    }
}
