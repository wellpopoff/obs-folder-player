#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Registers the Folder Player dock panel with the OBS frontend. Called from
 * obs_module_load(); the widget itself is created once the frontend signals
 * OBS_FRONTEND_EVENT_FINISHED_LOADING. */
void fp_dock_init(void);

/* Removes the frontend event callback. The dock widget itself is owned by the
 * OBS main window and is destroyed together with it. */
void fp_dock_shutdown(void);

#ifdef __cplusplus
}
#endif
