#include "knock_ui.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

/* 360×360 圆屏上的敲击场景：木鱼摆在中下方，木槌从右上方抡下来。 */
#define FISH_CENTER_X  170
#define FISH_CENTER_Y  215
#define FISH_WIDTH     132
#define FISH_HEIGHT    104
#define FISH_RADIUS    44
#define FISH_BOTTOM    (FISH_CENTER_Y + FISH_HEIGHT / 2)
#define FISH_SLIT_SIZE 92

/* 木槌固定在一个方框里画，方框不接收触摸，只负责把木柄和槌头框住。 */
#define MALLET_BOX_X        196
#define MALLET_BOX_Y        56
#define MALLET_BOX_WIDTH    132
#define MALLET_BOX_HEIGHT   140
#define MALLET_PIVOT_X      318
#define MALLET_PIVOT_Y      120
#define MALLET_REACH        96
#define MALLET_HEAD_SIZE    40
#define MALLET_HANDLE_WIDTH 10

/* 木槌摆角，单位 0.1 度：0 指向屏幕右侧，顺时针增大。 */
#define SWING_REST 1860
#define SWING_LIFT 2020
#define SWING_HIT  1530

#define SWING_LIFT_MS   60
#define SWING_STRIKE_MS 90
#define SWING_BACK_MS   260

/* 槌头落在木鱼右上角，涟漪从接触点散开。 */
#define IMPACT_X      216
#define IMPACT_Y      180
#define RIPPLE_COUNT  2
#define RIPPLE_MS     300
#define RIPPLE_GAP_MS 80

#define COUNTER_X 52
#define COUNTER_Y 64

static lv_obj_t *counter;
static lv_obj_t *fish_body;
static lv_obj_t *fish_slit;
static lv_obj_t *fish_gloss;
static lv_obj_t *mallet_handle;
static lv_obj_t *mallet_outline;
static lv_obj_t *mallet_head;
static lv_obj_t *ripples[RIPPLE_COUNT];
static lv_point_t handle_points[2];

static knock_ui_hit_cb hit_callback;
static unsigned long knocks;
static int32_t swing_angle = SWING_REST;
static int32_t squash_level;
static bool hit_pending;

static void mallet_apply(void *var, int32_t angle);

/* 场景里的图形只负责画面，触摸统一交给底下的敲击区。 */
static lv_obj_t *make_shape(lv_obj_t *parent)
{
    lv_obj_t *shape = lv_obj_create(parent);
    lv_obj_clear_flag(shape, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(shape, 0, 0);
    return shape;
}

static void make_fish(lv_obj_t *parent)
{
    lv_obj_t *shadow = make_shape(parent);
    lv_obj_set_size(shadow, 140, 18);
    lv_obj_set_pos(shadow, FISH_CENTER_X - 70, FISH_BOTTOM - 9);
    lv_obj_set_style_radius(shadow, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(shadow, lv_color_hex(0x0D0805), 0);
    lv_obj_set_style_bg_opa(shadow, LV_OPA_50, 0);
    lv_obj_set_style_border_width(shadow, 0, 0);
    lv_obj_set_style_shadow_width(shadow, 0, 0);

    fish_body = make_shape(parent);
    lv_obj_set_size(fish_body, FISH_WIDTH, FISH_HEIGHT);
    lv_obj_set_pos(fish_body, FISH_CENTER_X - FISH_WIDTH / 2, FISH_BOTTOM - FISH_HEIGHT);
    lv_obj_set_style_radius(fish_body, FISH_RADIUS, 0);
    lv_obj_set_style_bg_color(fish_body, lv_color_hex(0xB46F3C), 0);
    lv_obj_set_style_bg_grad_color(fish_body, lv_color_hex(0x6B391B), 0);
    lv_obj_set_style_bg_grad_dir(fish_body, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_width(fish_body, 2, 0);
    lv_obj_set_style_border_color(fish_body, lv_color_hex(0x4C2712), 0);
    lv_obj_set_style_shadow_width(fish_body, 14, 0);
    lv_obj_set_style_shadow_color(fish_body, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(fish_body, LV_OPA_30, 0);
    lv_obj_set_style_shadow_ofs_y(fish_body, 5, 0);

    /* 木鱼身上的口子做成一段圆头弧线，从底部一直划到左侧。 */
    fish_slit = lv_arc_create(fish_body);
    lv_obj_clear_flag(fish_slit, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(fish_slit, FISH_SLIT_SIZE, FISH_SLIT_SIZE);
    lv_obj_align(fish_slit, LV_ALIGN_BOTTOM_MID, -14, -10);
    lv_obj_set_style_arc_opa(fish_slit, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(fish_slit, 9, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(fish_slit, lv_color_hex(0x35200F), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(fish_slit, true, LV_PART_INDICATOR);
    lv_obj_remove_style(fish_slit, NULL, LV_PART_KNOB);
    lv_arc_set_bg_angles(fish_slit, 0, 360);
    lv_arc_set_angles(fish_slit, 104, 176);

    fish_gloss = make_shape(fish_body);
    lv_obj_set_size(fish_gloss, 42, 18);
    lv_obj_align(fish_gloss, LV_ALIGN_TOP_LEFT, 22, 16);
    lv_obj_set_style_radius(fish_gloss, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(fish_gloss, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(fish_gloss, LV_OPA_10, 0);
    lv_obj_set_style_border_width(fish_gloss, 0, 0);
    lv_obj_set_style_shadow_width(fish_gloss, 0, 0);
}

static void make_mallet(lv_obj_t *parent)
{
    lv_obj_t *box = make_shape(parent);
    lv_obj_set_size(box, MALLET_BOX_WIDTH, MALLET_BOX_HEIGHT);
    lv_obj_set_pos(box, MALLET_BOX_X, MALLET_BOX_Y);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_shadow_width(box, 0, 0);

    handle_points[0].x = MALLET_PIVOT_X - MALLET_BOX_X;
    handle_points[0].y = MALLET_PIVOT_Y - MALLET_BOX_Y;
    handle_points[1] = handle_points[0];

    /* 深色描边加木色本体两条线，木柄看起来才有厚度。线的尺寸固定成方框，
     * 改端点时不会牵动自身布局。 */
    mallet_outline = lv_line_create(box);
    lv_obj_set_size(mallet_outline, MALLET_BOX_WIDTH, MALLET_BOX_HEIGHT);
    lv_obj_set_style_line_width(mallet_outline, MALLET_HANDLE_WIDTH + 4, 0);
    lv_obj_set_style_line_color(mallet_outline, lv_color_hex(0x4A2A14), 0);
    lv_obj_set_style_line_rounded(mallet_outline, true, 0);
    lv_line_set_points(mallet_outline, handle_points, 2);

    mallet_handle = lv_line_create(box);
    lv_obj_set_size(mallet_handle, MALLET_BOX_WIDTH, MALLET_BOX_HEIGHT);
    lv_obj_set_style_line_width(mallet_handle, MALLET_HANDLE_WIDTH, 0);
    lv_obj_set_style_line_color(mallet_handle, lv_color_hex(0xA9713F), 0);
    lv_obj_set_style_line_rounded(mallet_handle, true, 0);
    lv_line_set_points(mallet_handle, handle_points, 2);

    mallet_head = make_shape(box);
    lv_obj_set_size(mallet_head, MALLET_HEAD_SIZE, MALLET_HEAD_SIZE);
    lv_obj_set_style_radius(mallet_head, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(mallet_head, lv_color_hex(0xD89C62), 0);
    lv_obj_set_style_bg_grad_color(mallet_head, lv_color_hex(0x8A5124), 0);
    lv_obj_set_style_bg_grad_dir(mallet_head, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_width(mallet_head, 2, 0);
    lv_obj_set_style_border_color(mallet_head, lv_color_hex(0x5A3116), 0);
    lv_obj_set_style_shadow_width(mallet_head, 8, 0);
    lv_obj_set_style_shadow_color(mallet_head, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(mallet_head, LV_OPA_30, 0);
    lv_obj_set_style_shadow_ofs_y(mallet_head, 3, 0);

    lv_obj_t *shine = make_shape(mallet_head);
    lv_obj_set_size(shine, 14, 8);
    lv_obj_align(shine, LV_ALIGN_TOP_LEFT, 7, 7);
    lv_obj_set_style_radius(shine, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(shine, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(shine, LV_OPA_40, 0);
    lv_obj_set_style_border_width(shine, 0, 0);
    lv_obj_set_style_shadow_width(shine, 0, 0);

    mallet_apply(NULL, SWING_REST);
}

/* 槌头绕着握柄端点画圆，木柄两端跟着重算。 */
static void mallet_apply(void *var, int32_t angle)
{
    (void)var;
    float radians = angle * 0.1f * (float)M_PI / 180.0f;
    lv_coord_t head_x = MALLET_PIVOT_X + (lv_coord_t)lroundf(cosf(radians) * MALLET_REACH);
    lv_coord_t head_y = MALLET_PIVOT_Y + (lv_coord_t)lroundf(sinf(radians) * MALLET_REACH);

    handle_points[1].x = head_x - MALLET_BOX_X;
    handle_points[1].y = head_y - MALLET_BOX_Y;
    lv_line_set_points(mallet_outline, handle_points, 2);
    lv_line_set_points(mallet_handle, handle_points, 2);

    lv_obj_set_pos(mallet_head, head_x - MALLET_BOX_X - MALLET_HEAD_SIZE / 2,
                   head_y - MALLET_BOX_Y - MALLET_HEAD_SIZE / 2);
}

static void ripple_apply(void *var, int32_t progress)
{
    lv_obj_t *ring = var;
    lv_coord_t size = 16 + 48 * progress / 100;

    lv_obj_set_size(ring, size, size);
    lv_obj_set_pos(ring, IMPACT_X - size / 2, IMPACT_Y - size / 2);
    lv_obj_set_style_border_opa(ring, (lv_opa_t)(LV_OPA_60 * (100 - progress) / 100), 0);
}

static void ripple_start(lv_obj_t *ring, uint32_t delay)
{
    lv_anim_del(ring, ripple_apply);
    ripple_apply(ring, 0);

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, ring);
    lv_anim_set_exec_cb(&anim, ripple_apply);
    lv_anim_set_values(&anim, 0, 100);
    lv_anim_set_time(&anim, RIPPLE_MS);
    lv_anim_set_delay(&anim, delay);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

static void make_ripples(lv_obj_t *parent)
{
    for (unsigned int i = 0; i < RIPPLE_COUNT; ++i) {
        lv_obj_t *ring = make_shape(parent);
        lv_obj_set_size(ring, 16, 16);
        lv_obj_set_pos(ring, IMPACT_X - 8, IMPACT_Y - 8);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(ring, 2, 0);
        lv_obj_set_style_border_color(ring, lv_color_hex(0xFFC57A), 0);
        lv_obj_set_style_border_opa(ring, LV_OPA_TRANSP, 0);
        ripples[i] = ring;
    }
}

/* 落槌时木鱼被压扁一点，底边贴着地面不动。 */
static void squash_apply(void *var, int32_t amount)
{
    (void)var;
    squash_level = amount;
    lv_coord_t width = FISH_WIDTH + amount * 12 / 100;
    lv_coord_t height = FISH_HEIGHT - amount * 14 / 100;

    lv_obj_set_size(fish_body, width, height);
    lv_obj_set_pos(fish_body, FISH_CENTER_X - width / 2, FISH_BOTTOM - height);
    lv_obj_align(fish_slit, LV_ALIGN_BOTTOM_MID, -14, -10);
    lv_obj_align(fish_gloss, LV_ALIGN_TOP_LEFT, 22, 16);
}

static void squash_recover(lv_anim_t *anim)
{
    (void)anim;
    lv_anim_t back;
    lv_anim_init(&back);
    lv_anim_set_var(&back, &squash_level);
    lv_anim_set_exec_cb(&back, squash_apply);
    lv_anim_set_values(&back, squash_level, 0);
    lv_anim_set_time(&back, 220);
    lv_anim_set_path_cb(&back, lv_anim_path_ease_out);
    lv_anim_start(&back);
}

static void fish_squash(void)
{
    lv_anim_del(&squash_level, squash_apply);

    lv_anim_t squash;
    lv_anim_init(&squash);
    lv_anim_set_var(&squash, &squash_level);
    lv_anim_set_exec_cb(&squash, squash_apply);
    lv_anim_set_values(&squash, squash_level, 100);
    lv_anim_set_time(&squash, 50);
    lv_anim_set_path_cb(&squash, lv_anim_path_ease_out);
    lv_anim_set_ready_cb(&squash, squash_recover);
    lv_anim_start(&squash);
}

static void counter_apply(void *var, int32_t rise)
{
    (void)var;
    lv_obj_set_y(counter, COUNTER_Y - rise * 7 / 100);
}

static void counter_settle(lv_anim_t *anim)
{
    (void)anim;
    lv_anim_t back;
    lv_anim_init(&back);
    lv_anim_set_var(&back, counter);
    lv_anim_set_exec_cb(&back, counter_apply);
    lv_anim_set_values(&back, 100, 0);
    lv_anim_set_time(&back, 200);
    lv_anim_set_path_cb(&back, lv_anim_path_ease_out);
    lv_anim_start(&back);
}

static void counter_pop(void)
{
    lv_anim_del(counter, counter_apply);

    lv_anim_t pop;
    lv_anim_init(&pop);
    lv_anim_set_var(&pop, counter);
    lv_anim_set_exec_cb(&pop, counter_apply);
    lv_anim_set_values(&pop, 0, 100);
    lv_anim_set_time(&pop, 70);
    lv_anim_set_path_cb(&pop, lv_anim_path_ease_out);
    lv_anim_set_ready_cb(&pop, counter_settle);
    lv_anim_start(&pop);
}

static void make_counter(lv_obj_t *parent)
{
    counter = lv_label_create(parent);
    lv_label_set_text(counter, "0");
    lv_obj_set_style_text_font(counter, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(counter, lv_color_hex(0xFFE9C9), 0);
    lv_obj_align(counter, LV_ALIGN_TOP_LEFT, COUNTER_X, COUNTER_Y);
}

/* 一锤真正落地：数字、音效、木鱼和涟漪都在这一下一起出来。 */
static void knock_land(void)
{
    hit_pending = false;
    lv_label_set_text_fmt(counter, "%lu", ++knocks);
    counter_pop();
    fish_squash();
    ripple_start(ripples[0], 0);
    ripple_start(ripples[1], RIPPLE_GAP_MS);
    if (hit_callback)
        hit_callback();
}

static void swing_recover(lv_anim_t *anim)
{
    (void)anim;
    lv_anim_t back;
    lv_anim_init(&back);
    lv_anim_set_var(&back, &swing_angle);
    lv_anim_set_exec_cb(&back, mallet_apply);
    lv_anim_set_values(&back, swing_angle, SWING_REST);
    lv_anim_set_time(&back, SWING_BACK_MS);
    lv_anim_set_path_cb(&back, lv_anim_path_overshoot);
    lv_anim_start(&back);
}

static void swing_hit(lv_anim_t *anim)
{
    (void)anim;
    knock_land();
    swing_recover(NULL);
}

static void swing_strike(lv_anim_t *anim)
{
    (void)anim;
    lv_anim_t strike;
    lv_anim_init(&strike);
    lv_anim_set_var(&strike, &swing_angle);
    lv_anim_set_exec_cb(&strike, mallet_apply);
    lv_anim_set_values(&strike, swing_angle, SWING_HIT);
    lv_anim_set_time(&strike, SWING_STRIKE_MS);
    lv_anim_set_path_cb(&strike, lv_anim_path_ease_in);
    lv_anim_set_ready_cb(&strike, swing_hit);
    lv_anim_start(&strike);
}

/* 先小抬一下再猛地落下，回弹交给 swing_hit 之后的那段。 */
static void swing_begin(void)
{
    lv_anim_del(&swing_angle, mallet_apply);

    lv_anim_t lift;
    lv_anim_init(&lift);
    lv_anim_set_var(&lift, &swing_angle);
    lv_anim_set_exec_cb(&lift, mallet_apply);
    lv_anim_set_values(&lift, swing_angle, SWING_LIFT);
    lv_anim_set_time(&lift, SWING_LIFT_MS);
    lv_anim_set_path_cb(&lift, lv_anim_path_ease_out);
    lv_anim_set_ready_cb(&lift, swing_strike);
    lv_anim_start(&lift);
}

static void knock_pressed(lv_event_t *event)
{
    (void)event;
    /* 连点太快时上一锤还在半空：先把它结算掉，计数一次都不会少。 */
    if (hit_pending)
        knock_land();
    hit_pending = true;
    swing_begin();
}

/* 木鱼加木槌占住屏幕中间一大块，点到哪都算敲。 */
static void make_touch_area(lv_obj_t *parent)
{
    lv_obj_t *area = lv_obj_create(parent);
    lv_obj_clear_flag(area, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(area, 288, 198);
    lv_obj_set_pos(area, 58, 82);
    lv_obj_set_style_pad_all(area, 0, 0);
    lv_obj_set_style_bg_opa(area, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(area, 0, 0);
    lv_obj_set_style_shadow_width(area, 0, 0);
    lv_obj_add_event_cb(area, knock_pressed, LV_EVENT_PRESSED, NULL);
}

void knock_ui_create(lv_obj_t *parent, knock_ui_hit_cb on_hit)
{
    hit_callback = on_hit;
    make_touch_area(parent);
    make_fish(parent);
    make_mallet(parent);
    make_ripples(parent);
    make_counter(parent);
}
