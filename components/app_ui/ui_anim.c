// SPDX-License-Identifier: Apache-2.0
/* Holiday animations: a small particle system behind the countdown.
 * One lv_timer moves up to P_MAX plain objects (dots, boxes or glyph labels);
 * the objects are recreated only when the theme changes. */
#include <math.h>
#include <string.h>

#include "ui_priv.h"

#define P_MAX 40
#define FRAME_MS 33
#define SYM_SNOW "\xE2\x9D\x84"   /* ❄ */
#define SYM_HEART "\xE2\x99\xA5"  /* ♥ */
#define SYM_STAR "\xE2\x98\x85"   /* ★ */
#define SYM_SPARK "\xE2\x9C\xA6"  /* ✦ */
#define SYM_FLOWER "\xE2\x9C\xBF" /* ✿ */

typedef struct {
    lv_obj_t *o;
    float x, y, vx, vy;
    float phase, speed; /* sway / twinkle phase and rate */
    int w, h;           /* current size (for colour puffs) */
    int t, life;        /* frame counter, lifetime (bursts, puffs) */
    int lx, ly;         /* last position written */
    uint8_t opa;
} part_t;

static struct {
    lv_obj_t *layer;
    const lv_font_t *sym, *sym_small;
    lv_timer_t *timer;
    hc_theme_t theme;
    bool celebrate;
    bool built;
    part_t p[P_MAX];
    int n;
    float pace; /* 1.0 normally, faster on the day */
    /* fireworks: burst centres */
    float bx[4], by[4];
    uint32_t bcolor[4];
    int bdelay[4];
} s_a;

static const uint32_t k_confetti[] = {0xf43f5e, 0xf59e0b, 0x22c55e, 0x3b82f6, 0xa855f7, 0x06b6d4, 0xfacc15};
static const uint32_t k_leaves[] = {0xea580c, 0xdc2626, 0xf59e0b, 0xb45309, 0xca8a04};
static const uint32_t k_pastel[] = {0xf9a8d4, 0xa5f3fc, 0xfde68a, 0xc4b5fd, 0xbbf7d0, 0xfecaca};
static const uint32_t k_holi[] = {0xec4899, 0xfacc15, 0x22c55e, 0x3b82f6, 0xf97316, 0xa855f7};
static const uint32_t k_fire[] = {0xfacc15, 0xf43f5e, 0x60a5fa, 0x4ade80, 0xf472b6, 0xffffff};

#define PICK(arr) (arr[lv_rand(0, sizeof(arr) / sizeof(arr[0]) - 1)])

uint32_t ui_theme_bg(hc_theme_t theme)
{
    switch (theme) {
    case HC_THEME_SNOW: return 0x0a1830;
    case HC_THEME_FIREWORKS: return 0x070a1a;
    case HC_THEME_LANTERNS: return 0x260808;
    case HC_THEME_LEAVES: return 0x1c1108;
    case HC_THEME_EGGS: return 0x0e2426;
    case HC_THEME_LAMPS: return 0x1a0e04;
    case HC_THEME_COLORS: return 0x180a22;
    case HC_THEME_CRESCENT: return 0x041a1e;
    case HC_THEME_STARS: return 0x0a0e18;
    case HC_THEME_HEARTS: return 0x240a18;
    default: return 0x0f1424;
    }
}

uint32_t ui_theme_accent(hc_theme_t theme)
{
    switch (theme) {
    case HC_THEME_SNOW: return 0xf87171;
    case HC_THEME_FIREWORKS: return 0xfacc15;
    case HC_THEME_LANTERNS: return 0xfbbf24;
    case HC_THEME_LEAVES: return 0xfb923c;
    case HC_THEME_EGGS: return 0xf9a8d4;
    case HC_THEME_LAMPS: return 0xfbbf24;
    case HC_THEME_COLORS: return 0xf472b6;
    case HC_THEME_CRESCENT: return 0xfcd34d;
    case HC_THEME_STARS: return 0xcbd5e1;
    case HC_THEME_HEARTS: return 0xfb7185;
    default: return 0x38bdf8;
    }
}

static float frand(float a, float b)
{
    return a + (b - a) * (float)lv_rand(0, 10000) / 10000.0f;
}

static lv_obj_t *mk_dot(int w, int h, uint32_t color, int radius)
{
    lv_obj_t *o = lv_obj_create(s_a.layer);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *mk_sym(const char *sym, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *o = lv_label_create(s_a.layer);
    lv_obj_set_style_text_font(o, font, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(color), 0);
    lv_label_set_text_static(o, sym);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void set_opa(part_t *p, int opa)
{
    opa = opa < 0 ? 0 : opa > 255 ? 255 : opa;
    if (p->opa != opa) {
        p->opa = (uint8_t)opa;
        lv_obj_set_style_opa(p->o, (lv_opa_t)opa, 0);
    }
}

static void place(part_t *p, float x, float y)
{
    int ix = (int)x, iy = (int)y;
    if (ix != p->lx || iy != p->ly) {
        p->lx = ix;
        p->ly = iy;
        lv_obj_set_pos(p->o, ix, iy);
    }
}

/* ---------- per-theme setup ---------- */

static void add(lv_obj_t *o, float x, float y, float vx, float vy)
{
    if (s_a.n >= P_MAX) {
        lv_obj_delete(o);
        return;
    }
    part_t *p = &s_a.p[s_a.n++];
    memset(p, 0, sizeof(*p));
    p->o = o;
    p->x = x;
    p->y = y;
    p->vx = vx;
    p->vy = vy;
    p->phase = frand(0, 6.28f);
    p->speed = frand(0.02f, 0.06f);
    p->lx = p->ly = -9999;
    p->opa = 255;
}

static void new_burst(int b)
{
    s_a.bx[b] = frand(90, 390);
    s_a.by[b] = frand(70, 230);
    s_a.bcolor[b] = PICK(k_fire);
}

static void build(void)
{
    hc_theme_t th = s_a.theme;
    bool busy = s_a.celebrate;
    switch (th) {
    case HC_THEME_SNOW:
        for (int i = 0; i < (busy ? 36 : 28); i++) {
            lv_obj_t *o = i % 3 == 0 ? mk_sym(SYM_SNOW, i % 2 ? s_a.sym : s_a.sym_small, 0xe0f2fe)
                          : mk_dot(lv_rand(4, 9), 0, 0xffffff, LV_RADIUS_CIRCLE);
            if (i % 3) {
                lv_obj_set_height(o, lv_obj_get_width(o));
            }
            add(o, frand(0, UI_SCREEN), frand(-40, UI_SCREEN), 0, frand(0.5f, 1.4f));
            set_opa(&s_a.p[s_a.n - 1], lv_rand(150, 240));
        }
        break;
    case HC_THEME_FIREWORKS:
        for (int b = 0; b < 3; b++) {
            new_burst(b);
            for (int k = 0; k < 12; k++) {
                add(mk_dot(6, 6, s_a.bcolor[b], LV_RADIUS_CIRCLE), 0, 0, 0, 0);
                part_t *p = &s_a.p[s_a.n - 1];
                float ang = (float)k * 6.2832f / 12.0f;
                float sp = frand(2.0f, 2.8f);
                p->vx = cosf(ang) * sp;
                p->vy = sinf(ang) * sp;
                p->life = 60;
                p->t = -b * 22; /* staggered */
                p->w = b;       /* burst index */
                set_opa(p, 0);
            }
        }
        break;
    case HC_THEME_LANTERNS:
        for (int i = 0; i < (busy ? 14 : 10); i++) {
            int w = lv_rand(18, 26);
            lv_obj_t *o = mk_dot(w, w * 4 / 3, i % 4 ? 0xdc2626 : 0xf97316, w / 2);
            lv_obj_set_style_border_width(o, 2, 0);
            lv_obj_set_style_border_color(o, lv_color_hex(0xfbbf24), 0);
            lv_obj_set_style_shadow_width(o, 14, 0);
            lv_obj_set_style_shadow_color(o, lv_color_hex(0xf59e0b), 0);
            lv_obj_set_style_shadow_opa(o, LV_OPA_50, 0);
            add(o, frand(20, UI_SCREEN - 40), frand(0, UI_SCREEN + 60), 0, -frand(0.35f, 0.8f));
        }
        for (int i = 0; i < 12; i++) {
            add(mk_sym(SYM_SPARK, s_a.sym_small, 0xfde68a), frand(30, 450), frand(30, 450), 0, 0);
            s_a.p[s_a.n - 1].life = -1; /* twinkle in place */
        }
        break;
    case HC_THEME_LEAVES:
        for (int i = 0; i < (busy ? 30 : 22); i++) {
            int w = lv_rand(12, 18);
            add(mk_dot(w, w * 2 / 3, PICK(k_leaves), w / 2), frand(0, UI_SCREEN), frand(-40, UI_SCREEN),
                0, frand(0.6f, 1.3f));
            s_a.p[s_a.n - 1].speed = frand(0.03f, 0.07f);
        }
        break;
    case HC_THEME_EGGS:
        for (int i = 0; i < (busy ? 16 : 11); i++) {
            int w = lv_rand(18, 26);
            lv_obj_t *o = mk_dot(w, w * 5 / 4, PICK(k_pastel), LV_RADIUS_CIRCLE);
            lv_obj_set_style_border_width(o, 3, 0);
            lv_obj_set_style_border_color(o, lv_color_hex(PICK(k_pastel)), 0);
            /* Eggs bob along the bottom and drift sideways. */
            add(o, frand(70, 390), frand(392, 418), frand(-0.4f, 0.4f), 0);
            s_a.p[s_a.n - 1].life = (int)s_a.p[s_a.n - 1].y;
        }
        for (int i = 0; i < 10; i++) {
            add(mk_sym(SYM_FLOWER, s_a.sym_small, PICK(k_pastel)), frand(40, 440), frand(40, 440), 0, 0);
            s_a.p[s_a.n - 1].life = -1;
        }
        break;
    case HC_THEME_LAMPS:
        for (int i = 0; i < (busy ? 18 : 14); i++) {
            lv_obj_t *o = mk_dot(10, 10, 0xfde047, LV_RADIUS_CIRCLE);
            lv_obj_set_style_shadow_width(o, 22, 0);
            lv_obj_set_style_shadow_spread(o, 3, 0);
            lv_obj_set_style_shadow_color(o, lv_color_hex(0xf97316), 0);
            lv_obj_set_style_shadow_opa(o, LV_OPA_70, 0);
            add(o, frand(30, 440), frand(0, UI_SCREEN + 40), frand(-0.1f, 0.1f), -frand(0.3f, 0.7f));
            s_a.p[s_a.n - 1].speed = frand(0.15f, 0.3f); /* flicker */
        }
        for (int i = 0; i < 12; i++) {
            add(mk_sym(SYM_SPARK, s_a.sym_small, 0xfcd34d), frand(30, 450), frand(30, 450), 0, 0);
            s_a.p[s_a.n - 1].life = -1;
        }
        break;
    case HC_THEME_COLORS:
        for (int i = 0; i < (busy ? 16 : 12); i++) {
            add(mk_dot(20, 20, PICK(k_holi), LV_RADIUS_CIRCLE), frand(40, 440), frand(40, 440), 0, 0);
            part_t *p = &s_a.p[s_a.n - 1];
            p->life = lv_rand(70, 120);
            p->t = -lv_rand(0, 90);
            set_opa(p, 0);
        }
        break;
    case HC_THEME_CRESCENT: {
        lv_obj_t *moon = mk_dot(86, 86, 0xfcd34d, LV_RADIUS_CIRCLE);
        lv_obj_set_style_shadow_width(moon, 30, 0);
        lv_obj_set_style_shadow_color(moon, lv_color_hex(0xfcd34d), 0);
        lv_obj_set_style_shadow_opa(moon, LV_OPA_40, 0);
        add(moon, 300, 62, 0, 0);
        s_a.p[s_a.n - 1].life = -2; /* fixed */
        add(mk_dot(80, 80, ui_theme_bg(HC_THEME_CRESCENT), LV_RADIUS_CIRCLE), 326, 50, 0, 0);
        s_a.p[s_a.n - 1].life = -2;
        for (int i = 0; i < (busy ? 26 : 20); i++) {
            lv_obj_t *o = i % 2 ? mk_sym(i % 4 == 1 ? SYM_STAR : SYM_SPARK, s_a.sym_small, 0xfef3c7)
                          : mk_dot(4, 4, 0xffffff, LV_RADIUS_CIRCLE);
            add(o, frand(30, 450), frand(30, 450), 0, 0);
            s_a.p[s_a.n - 1].life = -1;
        }
        break;
    }
    case HC_THEME_STARS:
        for (int i = 0; i < 26; i++) {
            lv_obj_t *o = i % 3 == 0 ? mk_sym(SYM_SPARK, s_a.sym_small, 0xe2e8f0)
                          : mk_dot(lv_rand(2, 4), 0, 0xf8fafc, LV_RADIUS_CIRCLE);
            if (i % 3) {
                lv_obj_set_height(o, lv_obj_get_width(o));
            }
            add(o, frand(30, 450), frand(30, 450), 0, 0);
            s_a.p[s_a.n - 1].life = -1;
            s_a.p[s_a.n - 1].speed = frand(0.01f, 0.03f); /* slow, calm */
        }
        break;
    case HC_THEME_HEARTS:
        for (int i = 0; i < (busy ? 22 : 16); i++) {
            add(mk_sym(SYM_HEART, i % 3 ? s_a.sym_small : s_a.sym, i % 2 ? 0xfb7185 : 0xf472b6),
                frand(20, 440), frand(0, UI_SCREEN + 40), 0, -frand(0.5f, 1.1f));
        }
        break;
    default: /* confetti */
        for (int i = 0; i < (busy ? 38 : 28); i++) {
            bool tall = lv_rand(0, 1);
            add(mk_dot(tall ? 6 : 11, tall ? 11 : 6, PICK(k_confetti), 2), frand(0, UI_SCREEN),
                frand(-40, UI_SCREEN), 0, frand(1.0f, 2.0f));
        }
        break;
    }
}

/* ---------- per-frame motion ---------- */

static void step_fall(part_t *p, float sway)
{
    p->phase += p->speed * s_a.pace;
    p->x += (p->vx + sinf(p->phase) * sway) * s_a.pace;
    p->y += p->vy * s_a.pace;
    if (p->y > UI_SCREEN + 10) {
        p->y = -30;
        p->x = frand(0, UI_SCREEN);
    }
    place(p, p->x, p->y);
}

static void step_rise(part_t *p, float sway)
{
    p->phase += p->speed * 0.5f * s_a.pace;
    p->x += sinf(p->phase) * sway * s_a.pace;
    p->y += p->vy * s_a.pace;
    if (p->y < -40) {
        p->y = UI_SCREEN + 10;
        p->x = frand(30, UI_SCREEN - 50);
    }
    /* fade in from the bottom edge and out at the top */
    int opa = p->y < 80 ? (int)(p->y * 3) + 15 : p->y > 400 ? (int)((UI_SCREEN - p->y) * 3) : 255;
    set_opa(p, opa);
    place(p, p->x, p->y);
}

static void step_twinkle(part_t *p)
{
    p->phase += p->speed * 2.0f * s_a.pace;
    set_opa(p, 60 + (int)(195.0f * (0.5f + 0.5f * sinf(p->phase))));
    place(p, p->x, p->y);
}

static void step_burst(part_t *p)
{
    int b = p->w;
    p->t++;
    if (p->t <= 0) {
        return;
    }
    if (p->t > p->life) {
        if (p == &s_a.p[b * 12]) { /* first spark of the burst starts the next one */
            new_burst(b);
            s_a.bdelay[b] = (int)lv_rand(10, 40);
        }
        p->t = -s_a.bdelay[b]; /* the whole burst restarts together */
        lv_obj_set_style_bg_color(p->o, lv_color_hex(s_a.bcolor[b]), 0);
        set_opa(p, 0);
        return;
    }
    if (p->t == 1) {
        lv_obj_set_style_bg_color(p->o, lv_color_hex(s_a.bcolor[b]), 0);
    }
    float t = (float)p->t;
    float x = s_a.bx[b] + p->vx * t * (1.0f - t / 150.0f);
    float y = s_a.by[b] + p->vy * t * (1.0f - t / 150.0f) + 0.02f * t * t;
    set_opa(p, 255 - p->t * 255 / p->life);
    place(p, x, y);
}

static void step_puff(part_t *p)
{
    p->t++;
    if (p->t <= 0) {
        return;
    }
    if (p->t > p->life) {
        p->t = -(int)lv_rand(5, 40);
        p->x = frand(40, 440);
        p->y = frand(40, 440);
        lv_obj_set_style_bg_color(p->o, lv_color_hex(PICK(k_holi)), 0);
        set_opa(p, 0);
        return;
    }
    float k = (float)p->t / (float)p->life;
    int size = 16 + (int)(k * 70.0f);
    if (size != p->w) {
        p->w = size;
        lv_obj_set_size(p->o, size, size);
    }
    set_opa(p, (int)(170.0f * (k < 0.2f ? k * 5.0f : (1.0f - k) * 1.25f)));
    place(p, p->x - size / 2, p->y - size / 2);
}

static void step_egg(part_t *p)
{
    p->phase += 0.08f * s_a.pace;
    p->x += p->vx * s_a.pace;
    if (p->x < 60 || p->x > 400) {
        p->vx = -p->vx;
    }
    place(p, p->x, (float)p->life - fabsf(sinf(p->phase)) * (s_a.celebrate ? 22.0f : 10.0f));
}

static void tick(lv_timer_t *t)
{
    (void)t;
    for (int i = 0; i < s_a.n; i++) {
        part_t *p = &s_a.p[i];
        if (p->life == -2) {
            place(p, p->x, p->y);
            continue;
        }
        if (p->life == -1) {
            step_twinkle(p);
            continue;
        }
        switch (s_a.theme) {
        case HC_THEME_SNOW: step_fall(p, 0.6f); break;
        case HC_THEME_LEAVES: step_fall(p, 1.6f); break;
        case HC_THEME_FIREWORKS: step_burst(p); break;
        case HC_THEME_COLORS: step_puff(p); break;
        case HC_THEME_EGGS: step_egg(p); break;
        case HC_THEME_LANTERNS: step_rise(p, 0.5f); break;
        case HC_THEME_HEARTS: step_rise(p, 0.8f); break;
        case HC_THEME_LAMPS:
            step_rise(p, 0.3f);
            p->phase += p->speed;
            set_opa(p, p->opa * (180 + (int)(75.0f * sinf(p->phase * 3.0f))) / 255);
            break;
        default: step_fall(p, 0.9f); break;
        }
    }
}

void ui_anim_init(lv_obj_t *parent, const lv_font_t *symbol_font, const lv_font_t *symbol_small)
{
    s_a.sym = symbol_font;
    s_a.sym_small = symbol_small;
    s_a.layer = lv_obj_create(parent);
    lv_obj_remove_style_all(s_a.layer);
    lv_obj_set_size(s_a.layer, UI_SCREEN, UI_SCREEN);
    lv_obj_remove_flag(s_a.layer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_move_to_index(s_a.layer, 0); /* behind the text */
    s_a.timer = lv_timer_create(tick, FRAME_MS, NULL);
}

void ui_anim_set(hc_theme_t theme, bool celebrate)
{
    if (s_a.built && s_a.theme == theme && s_a.celebrate == celebrate) {
        return;
    }
    lv_obj_clean(s_a.layer);
    s_a.n = 0;
    s_a.theme = theme;
    s_a.celebrate = celebrate;
    s_a.pace = celebrate && theme != HC_THEME_STARS ? 1.6f : 1.0f;
    s_a.built = true;
    build();
}
