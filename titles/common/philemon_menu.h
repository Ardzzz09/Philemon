/* philemon_menu.h -- hooks other plugins may use with the in-game menu. */
#ifndef PHILEMON_MENU_H
#define PHILEMON_MENU_H
#ifdef __cplusplus
extern "C" {
#endif
/* fn runs on the main thread after the player changes a control. */
void philemon_on_bindings_changed(void (*fn)(void));
#ifdef __cplusplus
}
#endif
#endif
