#include "android_viewport.h"

#include <math.h>
#include <stddef.h>

static int valid_size(int value) {
    return value > 0;
}

int android_viewport_compute(int surface_w, int surface_h, int virtual_w,
                            int virtual_h, AndroidViewport *out) {
    if (out == NULL || !valid_size(surface_w) || !valid_size(surface_h) ||
        !valid_size(virtual_w) || !valid_size(virtual_h)) {
        return -1;
    }

    float scale_w = (float)surface_w / (float)virtual_w;
    float scale_h = (float)surface_h / (float)virtual_h;
    float scale = scale_w < scale_h ? scale_w : scale_h;

    int vp_w = (int)((float)virtual_w * scale);
    int vp_h = (int)((float)virtual_h * scale);
    if (vp_w < 1) {
        vp_w = 1;
    }
    if (vp_h < 1) {
        vp_h = 1;
    }
    if (vp_w > surface_w) {
        vp_w = surface_w;
    }
    if (vp_h > surface_h) {
        vp_h = surface_h;
    }

    out->surface_w = surface_w;
    out->surface_h = surface_h;
    out->virtual_w = virtual_w;
    out->virtual_h = virtual_h;
    out->vp_w = vp_w;
    out->vp_h = vp_h;
    out->vp_x = (surface_w - vp_w) / 2;
    out->vp_y = (surface_h - vp_h) / 2;
    out->scale = scale;
    return 0;
}

int android_viewport_screen_to_virtual(const AndroidViewport *vp, float sx,
                                       float sy, float *out_vx, float *out_vy) {
    if (vp == NULL || out_vx == NULL || out_vy == NULL) {
        return -1;
    }
    if (!valid_size(vp->surface_w) || !valid_size(vp->surface_h) ||
        !valid_size(vp->virtual_w) || !valid_size(vp->virtual_h) ||
        !valid_size(vp->vp_w) || !valid_size(vp->vp_h)) {
        return -1;
    }
    if (!isfinite(sx) || !isfinite(sy)) {
        return -1;
    }

    if (sx < (float)vp->vp_x || sx > (float)(vp->vp_x + vp->vp_w) ||
        sy < (float)vp->vp_y || sy > (float)(vp->vp_y + vp->vp_h)) {
        return 0;
    }

    float local_x = sx - (float)vp->vp_x;
    float local_y = sy - (float)vp->vp_y;
    *out_vx = (local_x / (float)vp->vp_w) * (float)vp->virtual_w;
    *out_vy = (local_y / (float)vp->vp_h) * (float)vp->virtual_h;

    if (*out_vx < 0.0f) {
        *out_vx = 0.0f;
    }
    if (*out_vx > (float)vp->virtual_w) {
        *out_vx = (float)vp->virtual_w;
    }
    if (*out_vy < 0.0f) {
        *out_vy = 0.0f;
    }
    if (*out_vy > (float)vp->virtual_h) {
        *out_vy = (float)vp->virtual_h;
    }
    return 1;
}

int android_viewport_gl_rect(const AndroidViewport *vp, int *out_x, int *out_y,
                             int *out_w, int *out_h) {
    if (vp == NULL || out_x == NULL || out_y == NULL || out_w == NULL ||
        out_h == NULL) {
        return -1;
    }
    if (!valid_size(vp->surface_w) || !valid_size(vp->surface_h) ||
        !valid_size(vp->vp_w) || !valid_size(vp->vp_h) ||
        vp->vp_x < 0 || vp->vp_y < 0 ||
        vp->vp_x + vp->vp_w > vp->surface_w ||
        vp->vp_y + vp->vp_h > vp->surface_h) {
        return -1;
    }

    *out_x = vp->vp_x;
    *out_y = vp->surface_h - (vp->vp_y + vp->vp_h);
    *out_w = vp->vp_w;
    *out_h = vp->vp_h;
    return 0;
}