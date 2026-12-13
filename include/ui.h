#ifndef PS3_ARDUINO_STUDIO_UI_H
#define PS3_ARDUINO_STUDIO_UI_H
int ui_init(void);
void ui_draw(void);
void ui_set_mouse(int x, int y, int visible, int buttons, int wheel);
void ui_open_settings(void);
void ui_set_keyboard(int connected, int keyCode);
void ui_handle_key(int code, int raw);
int ui_handle_escape(void);
void ui_set_modifiers(int ctrlDown,int shiftDown,int altGrDown);
void ui_shutdown(void);
void ui_handle_input(int triangle,int left,int right,int up,int down,int l1,int r1,int circle,int start);
#endif
