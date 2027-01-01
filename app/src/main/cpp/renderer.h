#ifndef NATIVE_RUNTIME_RENDERER_H
#define NATIVE_RUNTIME_RENDERER_H

#ifdef __cplusplus
extern "C" {
#endif

/* Вызываются из GL-потока (GLSurfaceView.Renderer). */
void renderer_on_surface_created(void);
void renderer_on_surface_changed(int width, int height);
void renderer_on_draw_frame(void);

/* Вызываются из UI-потока: касания и lifecycle. */
void renderer_on_touch(int action, float x, float y, int width, int height);
void renderer_on_pause(void);
void renderer_on_resume(void);

#ifdef __cplusplus
}
#endif

#endif /* NATIVE_RUNTIME_RENDERER_H */
