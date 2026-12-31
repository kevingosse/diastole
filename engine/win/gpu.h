/* Diastole's graphics on Windows: draws dia_frame with Direct3D 11, and is the dia_platform for text, the atlas and
 * images. Calls about one dia_gpu must come one at a time, so hold a lock around each of them:
 *  - font, font_metrics, shape, image and image_free of the platform may come from any thread;
 *  - everything else belongs to the thread of the window. */
#ifndef DIA_WIN_GPU_H
#define DIA_WIN_GPU_H
#include "dia_gpu.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct dia_gpu dia_gpu;

/* Draws into the window hwnd, on the graphics adapter of the monitor it is on. Any window will do, also a child of
 * another program's window. Create it with WS_EX_NOREDIRECTIONBITMAP, or Windows keeps a picture of it that is never
 * seen. hwnd NULL draws off screen, for tests and previews.
 * This returns at once, and never NULL. Loading the graphics driver can take a quarter of a second and goes on in the
 * background: call this first, then do what else has to be done for the first frame. Fonts, shaping and images work
 * meanwhile. The first begin_frame waits for the driver. If there is no Direct3D 11, not even in software,
 * dia_gpu_render says DIA_GPU_FAILED. */
dia_gpu* dia_gpu_create(void* hwnd, uint32_t width, uint32_t height);
void dia_gpu_destroy(dia_gpu*);

/* The window's new size in device pixels. Takes effect with the next frame, so it's cheap to call often.
 * Nothing is ever stretched. For a window that grows without showing its background, render at the new size in
 * WM_WINDOWPOSCHANGING, before Windows applies it: the part that doesn't fit yet is cut off. */
void dia_gpu_resize(dia_gpu*, uint32_t width, uint32_t height);

const dia_platform* dia_gpu_platform(dia_gpu*);

enum dia_gpu_result {
  DIA_GPU_FAILED = 0,   /* there is no working device, for instance while a driver is being installed. Try again later */
  DIA_GPU_DRAWN = 1,
  DIA_GPU_RESET = 2,    /* the device was replaced, because it was lost or because the window is on a monitor of another
                           adapter now. Nothing was drawn. The atlas is empty and atlas_generation has changed, images are
                           still valid: build the frame again. */
  DIA_GPU_LATE = 3      /* the screen hasn't taken the frame before yet, so this one was only drawn for dia_gpu_picture.
                           The window has missed it: draw everything as soon as dia_gpu_wait returns 1. */
};

/* Uploads, draws and presents. Presents even if nothing changed, because dia_gpu_wait depends on it. */
int dia_gpu_render(dia_gpu*, const dia_frame*);

/* Waits until it's time to start the next frame, so that it shows the newest state possible: when the screen has taken
 * the last one. Returns 1 then, and 0 after some time, or as soon as the event `other` is ready. That one can be NULL.
 * It's always time off screen, and for the first frame. While the monitors are off, the screen takes a few frames a second
 * at most. Frames mustn't queue up then: the graphics card would wait for a free buffer, and everybody else for the card. */
int dia_gpu_wait(dia_gpu*, void* other, uint32_t milliseconds);

/* Gives back memory that only drawing needs. For when nothing has moved for a while. The next frame takes longer. */
void dia_gpu_trim(dia_gpu*);

/* Returns 1 if there was no room for a glyph or a mask since the last call: something is missing in the picture. */
int dia_gpu_was_full(dia_gpu*);

/* A copy of the last frame. The graphics card may still be busy with it, or with other programs, so reading it can take
 * long. Do that on another thread, one at a time: it needs no lock, and works even after dia_gpu_destroy. NULL if there is
 * nothing to copy. */
typedef struct dia_picture dia_picture;
dia_picture* dia_gpu_picture(dia_gpu*);
void dia_picture_free(dia_picture*);
/* width * height * 4 bytes, premultiplied. Returns 0 if it can't be read. */
int dia_picture_read(dia_picture*, uint8_t* rgba);

/* ---------------------------------------------------------------- for tests and measurements */

/* The last frame, read at once. */
int dia_gpu_read_pixels(dia_gpu*, uint8_t* rgba);

/* Like dia_gpu_create, on the adapter with this number in Windows' list, and stays there. */
dia_gpu* dia_gpu_create_on_adapter(uint32_t adapter, void* hwnd, uint32_t width, uint32_t height);

typedef struct dia_gpu_info {
  char adapter[128];
  uint32_t software;                                    /* 1: no graphics hardware, Windows draws on the CPU */
  uint32_t draw_calls;                                  /* in the last frame */
  uint64_t atlas_bytes, layer_bytes, image_bytes;       /* memory of textures, without the window's */
  double gpu_ms;                                        /* of a recent frame, while measuring */
} dia_gpu_info;
void dia_gpu_get_info(dia_gpu*, dia_gpu_info*);
void dia_gpu_measure(dia_gpu*, int on);

/* The next frame behaves as if the device had been lost. */
void dia_gpu_lose_device(dia_gpu*);

/* Windows never says that the screen has taken the last frame. */
void dia_gpu_lose_frame(dia_gpu*);

#ifdef __cplusplus
}
#endif
#endif
