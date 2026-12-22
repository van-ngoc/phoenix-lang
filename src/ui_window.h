// src/ui_window.h
#ifndef UI_WINDOW_H
#define UI_WINDOW_H

typedef struct PhxNativeWindow PhxNativeWindow;

PhxNativeWindow* ui_window_create(const char* title, int width, int height);
void ui_window_set_gpu_info(PhxNativeWindow* win, const char* device, const char* memory);
void ui_window_set_vsync(PhxNativeWindow* win, int enabled);
void ui_window_render_layout(PhxNativeWindow* win, int layout_id);
int  ui_window_loop(PhxNativeWindow* win);
void ui_window_destroy(PhxNativeWindow* win);

// API 2D directe pour Phoenix Image Studio (phx_wl_open / phx_x11_open / phx_disp_*)
int  phx_studio_disp_open(const char* title, int width, int height);
void phx_studio_disp_clear(unsigned int argb);
void phx_studio_disp_rect(int x, int y, int w, int h, unsigned int argb);
void phx_studio_disp_text(int x, int y, const char* text, unsigned int argb, int scale);
void phx_studio_disp_text_wrap(int x, int y, int max_w, const char* text, unsigned int argb, int scale);
void phx_studio_disp_blit_rgba(int x, int y, int dst_w, int dst_h, const unsigned char* rgba, int src_w, int src_h);
void phx_studio_disp_swap(void);
int  phx_studio_disp_poll(int* running, int* mx, int* my, int* clicked);
int  phx_studio_disp_pop_key(void);
void phx_studio_disp_close(void);

#endif
