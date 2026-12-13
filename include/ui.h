#ifndef PS3_ARDUINO_STUDIO_UI_H
#define PS3_ARDUINO_STUDIO_UI_H
int ui_init(void);
void ui_draw(void);\nvoid ui_set_mouse(int x, int y, int visible);\nvoid ui_set_keyboard(int connected, int keyCode);
void ui_shutdown(void);
void ui_handle_input(int triangle,int left,int right,int up,int down,int l1,int r1,int circle);
#endif
