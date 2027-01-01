#ifndef ANDROID_VIEWPORT_H
#define ANDROID_VIEWPORT_H

typedef struct {
    int surface_w;
    int surface_h;
    int virtual_w;
    int virtual_h;
    int vp_x;
    int vp_y;
    int vp_w;
    int vp_h;
    float scale;
} AndroidViewport;

int android_viewport_compute(int surface_w, int surface_h, int virtual_w,
                            int virtual_h, AndroidViewport *out);
int android_viewport_screen_to_virtual(const AndroidViewport *vp, float sx,
                                       float sy, float *out_vx, float *out_vy);
int android_viewport_gl_rect(const AndroidViewport *vp, int *out_x, int *out_y,
                             int *out_w, int *out_h);

#endif