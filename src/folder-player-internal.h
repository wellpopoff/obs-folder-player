#pragma once

#include <obs.h>

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Internal actions used by the dock panel (src/dock.cpp).
 *
 * Each function takes the public folder-player source and is a no-op when the
 * source is not a live folder-player instance. All calls must be made from the
 * main thread (the same thread that creates/destroys sources and runs the Qt
 * event loop). */

void fp_action_next(obs_source_t *source);
void fp_action_prev(obs_source_t *source);
void fp_action_toggle_pause(obs_source_t *source);
bool fp_action_is_paused(obs_source_t *source);
void fp_action_rescan(obs_source_t *source);

#ifdef __cplusplus
}
#endif
