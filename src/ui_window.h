// src/ui_window.h
#ifndef UI_WINDOW_H
#define UI_WINDOW_H

#include <stddef.h>

typedef struct PhxNativeWindow PhxNativeWindow;

typedef enum {
    PHX_W_PANEL = 0,
    PHX_W_SECTION = 1,
    PHX_W_LABEL = 2,
    PHX_W_BUTTON = 3,
    PHX_W_INPUT = 4,
    PHX_W_LIST = 5,
    PHX_W_DROPDOWN = 6,
    PHX_W_CHAT = 7
} PhxWidgetKind;

PhxNativeWindow* ui_window_create(const char* title, int width, int height);
void ui_window_set_gpu_info(PhxNativeWindow* win, const char* device, const char* memory);
void ui_window_set_vsync(PhxNativeWindow* win, int enabled);
void ui_window_clear_widgets(PhxNativeWindow* win);
void ui_window_add_widget(PhxNativeWindow* win, PhxWidgetKind kind, const char* text);
void ui_window_set_declarative_mode(PhxNativeWindow* win, int enabled);
int  ui_window_is_declarative_mode(const PhxNativeWindow* win);
int  ui_window_get_widget_count(const PhxNativeWindow* win);
void ui_window_render_layout(PhxNativeWindow* win, int layout_id);
int  ui_window_loop(PhxNativeWindow* win);
void ui_window_destroy(PhxNativeWindow* win);

// API 2D directe pour Phoenix Image Studio (phx_wl_open / phx_x11_open / phx_disp_*)
int  phx_studio_disp_open(const char* title, int width, int height);
void phx_studio_disp_size(int* width, int* height);
void phx_studio_disp_clear(unsigned int argb);
void phx_studio_disp_rect(int x, int y, int w, int h, unsigned int argb);
void phx_studio_disp_rounded_rect(int x, int y, int w, int h, int radius, unsigned int argb);
void phx_studio_disp_gradient_rect(int x, int y, int w, int h, unsigned int c1, unsigned int c2, int vertical);
void phx_studio_disp_shadow_rect(int x, int y, int w, int h, int radius, int blur_px, unsigned int argb);
void phx_studio_disp_circle(int cx, int cy, int radius, unsigned int argb);
void phx_studio_disp_line(int x1, int y1, int x2, int y2, int thickness, unsigned int argb);
void phx_studio_disp_ring(int cx, int cy, int radius, int thickness, unsigned int argb);
int  phx_studio_disp_time_ms(void);
void phx_studio_disp_set_cursor(int cursor_kind);
int  phx_studio_disp_text_width(const char* text, int scale);
void phx_studio_disp_clip_push(int x, int y, int w, int h);
void phx_studio_disp_clip_pop(void);
int  phx_studio_disp_scroll_y(void);
void phx_studio_disp_text(int x, int y, const char* text, unsigned int argb, int scale);
void phx_studio_disp_text_wrap(int x, int y, int max_w, const char* text, unsigned int argb, int scale);
void phx_studio_disp_blit_rgba(int x, int y, int dst_w, int dst_h, const unsigned char* rgba, int src_w, int src_h);
void phx_studio_disp_swap(void);
int  phx_studio_disp_poll(int* running, int* mx, int* my, int* clicked);
int  phx_studio_disp_clicked(void);
int  phx_studio_disp_rclick(void);
int  phx_studio_disp_mouse_down(void);
int  phx_studio_disp_mx(void);
int  phx_studio_disp_my(void);
int  phx_studio_disp_clipboard_set(const char* text);
const char* phx_studio_disp_clipboard_get(void);
int  phx_studio_disp_pick_image(char* out_path, size_t out_sz);
int  phx_studio_disp_load_wallpaper(const char* path);
int  phx_studio_disp_load_wallpaper_max(const char* path, int max_w, int max_h);
int  phx_studio_disp_draw_wallpaper(int x, int y, int w, int h);
const char* phx_studio_disp_wallpaper_path(void);
int  phx_studio_disp_wallpaper_width(void);
int  phx_studio_disp_wallpaper_height(void);
int  phx_studio_disp_clear_wallpaper(void);
int  phx_studio_disp_pop_key(void);
void phx_studio_disp_close(void);

#endif
