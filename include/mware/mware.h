/* libmware: the OpenMware engine as a library, for the launchers (SwiftUI on iOS/macOS, Compose on Android).
 * Strings are UTF-8. Call from the main thread. */
#ifndef MWARE_H
#define MWARE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define MW_API __declspec(dllexport)
#else
#define MW_API __attribute__((visibility("default")))
#endif

typedef struct mw_options {
	const char* game_dir;    /* folder with the game's .npk archives */
	const char* keys_file;   /* text file with the NPK keys (one hex key per line) */
	const char* data_dir;    /* where save/ and temp/ live; created if missing; the working directory while playing */
	const char* shaders_dir; /* folder with the precompiled shaders (.metallib / .msl / .spv / .dxil) */
	const char* window_title; /* may be NULL */
} mw_options;

/* Plays the game in its own window and returns when it is closed. 0 on success; otherwise non-zero and, when `error`
 * is not NULL, a message (truncated to `error_size`). */
MW_API int mw_run(const mw_options* options, char* error, size_t error_size);

/* Starts an iOS game in a UIKit window scene and returns to UIKit's event loop. A non-zero return reports a startup
 * error and never calls completion. Otherwise completion runs on the main thread after the window closes. */
typedef void (*mw_run_completion)(void* context, const char* error);
MW_API int mw_start_ios(const mw_options* options, void* window_scene, mw_run_completion completion, void* context,
                        char* error, size_t error_size);

/* As mw_start_ios, with native stdout and stderr captured in the UTF-8 log path for this run. */
MW_API int mw_start_ios_with_log(const mw_options* options, void* window_scene, mw_run_completion completion, void* context,
                                 const char* log_file, char* error, size_t error_size);

typedef struct mw_probe_result {
	int ok;           /* 1 when the archives open with the keys and the boot script is present */
	int archives;     /* number of archives found */
	char message[256]; /* why not ok, or an empty string */
} mw_probe_result;

/* Checks a game folder and keys file without starting the game. Returns result->ok. */
MW_API int mw_probe(const char* game_dir, const char* keys_file, mw_probe_result* result);

MW_API const char* mw_version(void);

#ifdef __cplusplus
}
#endif

#endif
