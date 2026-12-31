/* Diastole: a UI that can be replaced while the app runs.
 *
 * Rules that apply to every function:
 *  - Text is UTF-8 and NUL-terminated. Pointers passed in are only read during the call.
 *  - Call everything from the thread that opened the view. That thread must run a message loop. On macOS it has to be the
 *    main thread.
 *    dia_set, dia_splice, dia_stream, dia_reply and dia_fail are the exceptions: any thread may call them.
 *  - Events arrive on the opening thread, from its message loop, never inside one of your own calls.
 *  - Functions that return int return 1 on success and 0 on failure. dia_last_error() says why.
 */
#ifndef DIASTOLE_H
#define DIASTOLE_H

#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#  ifdef DIA_BUILDING
#    define DIA_API __declspec(dllexport)
#  else
#    define DIA_API __declspec(dllimport)
#  endif
#else
#  define DIA_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dia_view dia_view;

typedef enum dia_event_type {
  DIA_EVENT_CALL = 1,        /* The UI called a command. name: the command. json: its arguments, an array.
                                call_id: not 0 if it expects dia_reply or dia_fail. */
  DIA_EVENT_SWAPPED = 2,     /* A new UI is on screen. name: package id. json: details. */
  DIA_EVENT_REJECTED = 3,    /* A new UI was refused, the running one is untouched. json: {"reason": "..."}. */
  DIA_EVENT_ROLLED_BACK = 4, /* The running UI failed or was undone, an earlier one is on screen.
                                name: package id of the UI now showing. json: {"reason": "..."}. */
  DIA_EVENT_LOG = 5          /* The UI logged something. name: "info", "warn" or "error". json: a string. */
} dia_event_type;

typedef struct dia_event {
  uint32_t struct_size;
  uint32_t type;             /* dia_event_type */
  uint64_t call_id;
  const char* name;
  const char* json;
} dia_event;

typedef void (*dia_event_fn)(void* user, dia_view* view, const dia_event* event);

enum {
  DIA_ALLOW_PUSH = 1u << 0,  /* Let the agent's tools push new UIs through the control pipe. */
  DIA_CHECK_DATA = 1u << 1,  /* Check everything passed to dia_set against the contract. For development. */
  DIA_FRESH_START = 1u << 2  /* Ignore the last pushed UI and start with the built-in one. */
};

typedef enum dia_backend {
  DIA_BACKEND_AUTO = 0,      /* The best one available. */
  DIA_BACKEND_WEB = 1,       /* The system's web view. */
  DIA_BACKEND_ENGINE = 2     /* Diastole's own engine. */
} dia_backend;

typedef struct dia_config {
  uint32_t struct_size;      /* sizeof(dia_config) */
  uint32_t flags;
  const char* app_id;        /* Like "com.example.player". Names the data folder and the control pipe. */
  const char* contract;      /* The JSON written by `diastole contract`. */
  const char* builtin_ui;    /* Path of the package shipped with the app: the UI of last resort. */
  const char* data_dir;      /* Where pushed UIs are kept. NULL: a per-user folder. */
  void* parent;              /* HWND on Windows, NSView* on macOS. */
  uint32_t background;       /* 0xRRGGBB, shown until the first UI is ready. */
  uint32_t backend;          /* dia_backend */
  dia_event_fn on_event;
  void* user;
} dia_config;

/* Opening and closing. The view starts empty-handed: call dia_set for every data member right after dia_open.
 * The first UI is loaded once the message loop runs. */
DIA_API dia_view* dia_open(const dia_config* config);
DIA_API void dia_close(dia_view* view);
DIA_API const char* dia_last_error(void);
DIA_API const char* dia_version(void);

/* Placement inside the parent, counted from its upper left corner, in the units the system has for windows: pixels on
 * Windows, points on macOS. */
DIA_API void dia_set_bounds(dia_view* view, int x, int y, int width, int height);
DIA_API void dia_set_visible(dia_view* view, int visible);
DIA_API void dia_focus(dia_view* view);

/* Data. path is a member name, or goes deeper: "tracks[3].liked". json is the new value. */
DIA_API int dia_set(dia_view* view, const char* path, const char* json);
/* Removes `remove` items of the array at path, starting at index, then inserts the items of json_array there. */
DIA_API int dia_splice(dia_view* view, const char* path, size_t index, size_t remove, const char* json_array);
/* Overwrites a stream. count must be the contract's length. Cheap enough to call on every frame. */
DIA_API int dia_stream(dia_view* view, const char* name, const float* values, size_t count);

/* Answers to commands that return something. */
DIA_API int dia_reply(dia_view* view, uint64_t call_id, const char* json);
DIA_API int dia_fail(dia_view* view, uint64_t call_id, const char* message);

/* Replacing the UI. All of these return at once; an event reports the outcome. */
DIA_API int dia_load(dia_view* view, const char* package_path);
DIA_API int dia_rollback(dia_view* view);
DIA_API int dia_reset(dia_view* view);

#ifdef __cplusplus
}
#endif
#endif
