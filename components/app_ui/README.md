# app_ui

LVGL countdown screen (DejaVu TrueType fonts at any size via Tiny TTF).

- `app_ui.c` — layout, the 1 s countdown timer, tap (browse later holidays)
  and long press (preview the greeting).
- `ui_anim.c` — particle animation behind the text, one per theme: snow,
  fireworks, lanterns, leaves, eggs, lamps, Holi colours, crescent moon,
  stars, hearts and confetti. Busier on the holiday itself.

All functions in `app_ui.h` lock the display and may be called from any task.
