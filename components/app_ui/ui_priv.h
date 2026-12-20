// SPDX-License-Identifier: Apache-2.0
/* Shared between the app_ui source files only. Every function here runs with
 * the BSP display lock held (in the LVGL task or under bsp_display_lock()). */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "holiday_model.h"
#include "lvgl.h"

#define UI_SCREEN 480

/* Background tint and accent colour of a theme. */
uint32_t ui_theme_bg(hc_theme_t theme);
uint32_t ui_theme_accent(hc_theme_t theme);

/* Particle animation behind the text (ui_anim.c). parent is the screen;
 * symbol_font renders the ❄ ♥ ★ ✦ glyphs. */
void ui_anim_init(lv_obj_t *parent, const lv_font_t *symbol_font, const lv_font_t *symbol_small);

/* Switch the animation. celebrate = the day itself: busier and faster. */
void ui_anim_set(hc_theme_t theme, bool celebrate);
