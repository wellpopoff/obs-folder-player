/*
Folder Player - OBS Studio source plugin
Cyclically plays images and videos from a folder.

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include <obs-module.h>
#include <plugin-support.h>

#include <util/platform.h>
#include <util/dstr.h>
#include <util/threading.h>

#include <graphics/graphics.h>
#include <graphics/vec4.h>

#include <media-io/audio-io.h>

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "folder-player-internal.h"

#ifdef FP_WITH_DOCK
#include "dock.h"
#endif

/* Default settings */
#define FP_DEFAULT_IMAGE_SEC 10
#define FP_DEFAULT_RESCAN_SEC 30
#define FP_DEFAULT_WIDTH 1920
#define FP_DEFAULT_HEIGHT 1080
#define FP_MAX_RECURSION 64

enum fp_order { FP_ORDER_SEQUENTIAL = 0, FP_ORDER_RANDOM = 1 };

/* Supported file extensions (lower case) */
static const char *const fp_image_exts[] = {"jpg", "jpeg", "png", "gif", "bmp", "webp", "tiff", "tif"};
static const char *const fp_video_exts[] = {"mp4", "mov", "mkv", "avi", "webm", "m4v"};

#define FP_IMAGE_EXT_COUNT (sizeof(fp_image_exts) / sizeof(fp_image_exts[0]))
#define FP_VIDEO_EXT_COUNT (sizeof(fp_video_exts) / sizeof(fp_video_exts[0]))

typedef struct fp_entry {
	char *path;
	bool is_video;
} fp_entry;

typedef struct fp_settings {
	char *folder;
	int image_sec;
	int order;
	int rescan_sec;
} fp_settings;

typedef struct folder_player {
	obs_source_t *source;
	obs_source_t *media; /* "ffmpeg_source" child */
	obs_source_t *image; /* "image_source" child */

	/* settings in use (only written from video_tick) */
	char *folder;
	int image_sec;
	int order;
	int rescan_sec;
	volatile long canvas_w; /* atomic: read from any thread */
	volatile long canvas_h;

	/* settings requested by the UI thread (protected by settings_mutex) */
	pthread_mutex_t settings_mutex;
	fp_settings requested;
	bool requested_valid;

	/* Requests from the dock (UI thread), consumed by video_tick so that
	 * playback state is only ever mutated on the graphics thread. */
	volatile bool req_next;
	volatile bool req_prev;
	volatile bool req_settings;
	volatile bool req_rescan;

	/* playlist */
	fp_entry *entries;
	size_t count;
	size_t *order_arr; /* permutation of entry indices */
	size_t order_pos;  /* current position inside order_arr */

	/* current playback */
	bool has_current;
	bool current_is_video;
	uint64_t image_deadline_ns;
	bool video_ended;
	bool paused;                /* paused by the user (dock / hotkey) */
	volatile bool paused_req;   /* mirror readable from the UI thread */
	uint64_t pause_remaining_ns; /* remaining image time while paused */
	bool await_play;      /* PLAYING not yet observed for the current video */
	uint64_t video_start_ns;
	char *media_path; /* last local_file explicitly set on media */

	/* rescan */
	uint64_t next_scan_ns;

	/* render cache */
	gs_texrender_t *texrender;
	uint32_t tr_w;
	uint32_t tr_h;
} folder_player;

/* ------------------------------------------------------------------------- */
/* Live instance registry                                                    */
/* Only touched from the main thread: source create/destroy and the dock UI. */

static folder_player **fp_instances;
static size_t fp_instances_count;

static void fp_register_instance(folder_player *fp)
{
	fp_instances = brealloc(fp_instances, (fp_instances_count + 1) * sizeof(*fp_instances));
	fp_instances[fp_instances_count++] = fp;
}

static void fp_unregister_instance(folder_player *fp)
{
	for (size_t i = 0; i < fp_instances_count; i++) {
		if (fp_instances[i] != fp)
			continue;
		fp_instances[i] = fp_instances[--fp_instances_count];
		if (fp_instances_count == 0) {
			bfree(fp_instances);
			fp_instances = NULL;
		}
		return;
	}
}

static folder_player *fp_find_instance(obs_source_t *source)
{
	for (size_t i = 0; i < fp_instances_count; i++) {
		if (fp_instances[i]->source == source)
			return fp_instances[i];
	}
	return NULL;
}

/* Forward declarations */
static void fp_update(void *data, obs_data_t *settings);

/* ------------------------------------------------------------------------- */
/* Small helpers                                                             */

static bool fp_ieq(const char *a, const char *b)
{
	while (*a && *b) {
		if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
			return false;
		a++;
		b++;
	}
	return *a == *b;
}

static bool fp_ext_match(const char *name, const char *const *exts, size_t count)
{
	const char *dot = strrchr(name, '.');
	if (!dot || !dot[1])
		return false;

	const char *ext = dot + 1;
	for (size_t i = 0; i < count; i++) {
		if (fp_ieq(ext, exts[i]))
			return true;
	}
	return false;
}

static void fp_shuffle(size_t *arr, size_t n)
{
	if (n < 2)
		return;

	for (size_t i = n - 1; i > 0; i--) {
		size_t j = (size_t)(rand() % (int)(i + 1));
		size_t tmp = arr[i];
		arr[i] = arr[j];
		arr[j] = tmp;
	}
}

/* ------------------------------------------------------------------------- */
/* Folder scanning                                                           */

static void fp_add_entry(folder_player *fp, const char *path, bool is_video, size_t *cap)
{
	if (fp->count == *cap) {
		size_t new_cap = *cap ? *cap * 2 : 64;
		fp->entries = brealloc(fp->entries, new_cap * sizeof(fp_entry));
		*cap = new_cap;
	}

	fp->entries[fp->count].path = bstrdup(path);
	fp->entries[fp->count].is_video = is_video;
	fp->count++;
}

static void fp_scan_dir(folder_player *fp, const char *dir, size_t *cap, int depth)
{
	if (depth > FP_MAX_RECURSION)
		return;

	os_dir_t *odir = os_opendir(dir);
	if (!odir)
		return;

	struct os_dirent *ent;
	while ((ent = os_readdir(odir)) != NULL) {
		const char *name = ent->d_name;
		if (!name[0] || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
			continue;

		struct dstr full = {0};
		dstr_copy(&full, dir);
		if (full.len && full.array[full.len - 1] != '/' && full.array[full.len - 1] != '\\')
			dstr_cat_ch(&full, '/');
		dstr_cat(&full, name);

		if (ent->directory) {
			fp_scan_dir(fp, full.array, cap, depth + 1);
		} else if (fp_ext_match(name, fp_image_exts, FP_IMAGE_EXT_COUNT)) {
			fp_add_entry(fp, full.array, false, cap);
		} else if (fp_ext_match(name, fp_video_exts, FP_VIDEO_EXT_COUNT)) {
			fp_add_entry(fp, full.array, true, cap);
		}

		dstr_free(&full);
	}

	os_closedir(odir);
}

static int fp_cmp_entry(const void *a, const void *b)
{
	const fp_entry *ea = a;
	const fp_entry *eb = b;
	return strcmp(ea->path, eb->path);
}

static void fp_free_playlist(folder_player *fp)
{
	for (size_t i = 0; i < fp->count; i++)
		bfree(fp->entries[i].path);
	bfree(fp->entries);
	bfree(fp->order_arr);
	fp->entries = NULL;
	fp->order_arr = NULL;
	fp->count = 0;
}

/* Fully release the video file currently held open by the internal media source.
 * Setting local_file to "" makes ffmpeg_source destroy its media (and close the
 * OS file handle), so the file can be deleted/renamed in Explorer once it is no
 * longer the current item. */
static void fp_unload_media(folder_player *fp)
{
	if (!fp->media || !fp->media_path)
		return;

	obs_data_t *s = obs_data_create();
	obs_data_set_bool(s, "is_local_file", true);
	obs_data_set_string(s, "local_file", "");
	obs_data_set_bool(s, "looping", false);
	obs_data_set_bool(s, "restart_on_activate", false);
	obs_data_set_bool(s, "close_when_inactive", false);
	obs_data_set_bool(s, "clear_on_media_end", false);
	obs_source_update(fp->media, s);
	obs_data_release(s);

	bfree(fp->media_path);
	fp->media_path = NULL;
	fp->video_ended = false;
	fp->await_play = false;
	fp->video_start_ns = 0;
}

/* Rebuild the playlist from disk, preserving the currently playing file if it
 * still exists. Does not restart playback. */
static void fp_rescan(folder_player *fp)
{
	char *cur = NULL;
	if (fp->has_current && fp->count && fp->order_arr && fp->order_pos < fp->count)
		cur = bstrdup(fp->entries[fp->order_arr[fp->order_pos]].path);

	fp_free_playlist(fp);

	if (fp->folder && *fp->folder) {
		size_t cap = 0;
		fp_scan_dir(fp, fp->folder, &cap, 0);
	}

	if (fp->count > 1)
		qsort(fp->entries, fp->count, sizeof(fp_entry), fp_cmp_entry);

	if (fp->count == 0) {
		fp_unload_media(fp);
		fp->has_current = false;
		fp->order_pos = 0;
		bfree(cur);
		return;
	}

	fp->order_arr = bmalloc(fp->count * sizeof(size_t));
	for (size_t i = 0; i < fp->count; i++)
		fp->order_arr[i] = i;

	if (fp->order == FP_ORDER_RANDOM)
		fp_shuffle(fp->order_arr, fp->count);

	bool kept = false;
	if (cur) {
		size_t found = fp->count;
		for (size_t i = 0; i < fp->count; i++) {
			if (strcmp(fp->entries[i].path, cur) == 0) {
				found = i;
				break;
			}
		}

		if (found < fp->count) {
			fp->current_is_video = fp->entries[found].is_video;
			for (size_t i = 0; i < fp->count; i++) {
				if (fp->order_arr[i] == found) {
					fp->order_pos = i;
					break;
				}
			}
			kept = true;
		}
	}

	if (!kept) {
		fp_unload_media(fp);
		fp->has_current = false;
		fp->order_pos = 0;
	}

	bfree(cur);
}

/* Apply the settings most recently handed to fp_update(). Called from
 * video_tick only, so the playlist and the child sources are never touched
 * from the UI thread. */
static void fp_apply_requested(folder_player *fp)
{
	fp_settings req = {0};

	pthread_mutex_lock(&fp->settings_mutex);
	if (!fp->requested_valid) {
		pthread_mutex_unlock(&fp->settings_mutex);
		return;
	}
	req = fp->requested;
	fp->requested.folder = NULL;
	fp->requested_valid = false;
	pthread_mutex_unlock(&fp->settings_mutex);

	if (!req.folder)
		req.folder = bstrdup("");

	const bool folder_changed = !fp->folder || strcmp(fp->folder, req.folder) != 0;
	const bool list_changed = fp->order != req.order || fp->rescan_sec != req.rescan_sec ||
				  fp->image_sec != req.image_sec;

	if (folder_changed) {
		bfree(fp->folder);
		fp->folder = bstrdup(req.folder);
		/* Not playing a video from the old folder anymore. */
		fp_unload_media(fp);
		fp->has_current = false;
		fp->order_pos = 0;
		fp->next_scan_ns = 0;
		fp->paused = false;
		fp->pause_remaining_ns = 0;
		os_atomic_set_bool(&fp->paused_req, false);
	} else if (list_changed) {
		/* Rebuild the playlist (and its ordering) on the next tick. */
		fp->next_scan_ns = 0;
	}

	fp->image_sec = req.image_sec;
	fp->order = req.order;
	fp->rescan_sec = req.rescan_sec;

	if (folder_changed || list_changed) {
		obs_log(LOG_INFO,
			"Settings applied: folder='%s', image=%d s, order=%s, rescan=%d s, canvas=%ldx%ld",
			req.folder, fp->image_sec,
			fp->order == FP_ORDER_RANDOM ? "random" : "sequential", fp->rescan_sec,
			os_atomic_load_long(&fp->canvas_w), os_atomic_load_long(&fp->canvas_h));
	}

	bfree(req.folder);
}

/* ------------------------------------------------------------------------- */
/* Playback                                                                  */

static void fp_start_entry(folder_player *fp, size_t pos)
{
	if (fp->count == 0)
		return;

	fp->paused = false;
	fp->pause_remaining_ns = 0;
	os_atomic_set_bool(&fp->paused_req, false);

	fp->order_pos = pos % fp->count;
	size_t idx = fp->order_arr[fp->order_pos];
	fp_entry *entry = &fp->entries[idx];

	fp->has_current = true;
	fp->current_is_video = entry->is_video;
	fp->video_ended = false;
	obs_log(LOG_DEBUG, "Playing: %s", entry->path);

	if (entry->is_video) {
		if (!fp->media)
			return;

		fp->await_play = true;
		fp->video_start_ns = os_gettime_ns();

		if (fp->media_path && strcmp(fp->media_path, entry->path) == 0) {
			/* Same file as currently loaded: force a replay. */
			obs_source_media_restart(fp->media);
		} else {
			obs_data_t *s = obs_data_create();
			obs_data_set_bool(s, "is_local_file", true);
			obs_data_set_string(s, "local_file", entry->path);
			obs_data_set_bool(s, "looping", false);
			obs_data_set_bool(s, "restart_on_activate", false);
			obs_data_set_bool(s, "close_when_inactive", false);
			obs_data_set_bool(s, "clear_on_media_end", false);
			obs_source_update(fp->media, s);
			obs_data_release(s);

			bfree(fp->media_path);
			fp->media_path = bstrdup(entry->path);
		}
	} else {
		if (!fp->image)
			return;

		/* Not playing a video anymore: close its file handle. */
		fp_unload_media(fp);

		obs_data_t *s = obs_data_create();
		obs_data_set_string(s, "file", entry->path);
		obs_data_set_bool(s, "unload", false);
		obs_source_update(fp->image, s);
		obs_data_release(s);

		fp->image_deadline_ns = os_gettime_ns() + (uint64_t)fp->image_sec * 1000000000ULL;
	}
}

static void fp_advance(folder_player *fp)
{
	if (fp->count == 0) {
		fp->has_current = false;
		return;
	}

	fp_start_entry(fp, (fp->order_pos + 1) % fp->count);
}

/* Pause/resume the current entry. Images freeze their remaining display time,
 * videos use the media source's own pause. */
static void fp_set_paused(folder_player *fp, bool paused)
{
	if (fp->paused == paused) {
		os_atomic_set_bool(&fp->paused_req, paused);
		return;
	}

	fp->paused = paused;
	os_atomic_set_bool(&fp->paused_req, paused);

	if (!fp->has_current) {
		fp->pause_remaining_ns = 0;
		return;
	}

	if (fp->current_is_video) {
		if (fp->media)
			obs_source_media_play_pause(fp->media, paused);
	} else {
		uint64_t now = os_gettime_ns();
		if (paused) {
			fp->pause_remaining_ns =
				fp->image_deadline_ns > now ? fp->image_deadline_ns - now : 0;
		} else {
			fp->image_deadline_ns = now + fp->pause_remaining_ns;
			fp->pause_remaining_ns = 0;
		}
	}
}

/* ------------------------------------------------------------------------- */
/* Child source signals / audio                                              */

static void fp_on_media_ended(void *data, calldata_t *cd)
{
	UNUSED_PARAMETER(cd);
	folder_player *fp = data;
	fp->video_ended = true;
}

static void fp_on_audio(void *param, obs_source_t *source, const struct audio_data *audio, bool muted)
{
	UNUSED_PARAMETER(source);
	folder_player *fp = param;

	if (muted || !audio || !audio->data[0] || !fp->source)
		return;

	const struct audio_output_info *aoi = NULL;
	audio_t *audio_out = obs_get_audio();
	if (audio_out)
		aoi = audio_output_get_info(audio_out);
	if (!aoi)
		return;

	struct obs_source_audio out = {0};
	for (int i = 0; i < MAX_AV_PLANES; i++)
		out.data[i] = audio->data[i];
	out.frames = audio->frames;
	out.speakers = aoi->speakers;
	out.format = aoi->format;
	out.samples_per_sec = aoi->samples_per_sec;
	out.timestamp = audio->timestamp;

	obs_source_output_audio(fp->source, &out);
}

/* ------------------------------------------------------------------------- */
/* Rendering                                                                 */

static void fp_render_child(folder_player *fp, obs_source_t *child)
{
	if (!child)
		return;

	uint32_t sw = obs_source_get_width(child);
	uint32_t sh = obs_source_get_height(child);
	if (!sw || !sh)
		return;

	if (!fp->texrender || fp->tr_w != sw || fp->tr_h != sh) {
		if (fp->texrender)
			gs_texrender_destroy(fp->texrender);
		fp->texrender = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
		fp->tr_w = sw;
		fp->tr_h = sh;
	}
	if (!fp->texrender)
		return;

	gs_texrender_reset(fp->texrender);
	if (gs_texrender_begin(fp->texrender, sw, sh)) {
		struct vec4 clear_color;
		vec4_zero(&clear_color);
		gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
		gs_ortho(0.0f, (float)sw, 0.0f, (float)sh, -100.0f, 100.0f);
		obs_source_video_render(child);
		gs_texrender_end(fp->texrender);
	}

	gs_texture_t *tex = gs_texrender_get_texture(fp->texrender);
	if (!tex)
		return;

	float cw = (float)os_atomic_load_long(&fp->canvas_w);
	float ch = (float)os_atomic_load_long(&fp->canvas_h);
	float sx = cw / (float)sw;
	float sy = ch / (float)sh;
	float scale = sx < sy ? sx : sy;
	float dw = (float)sw * scale;
	float dh = (float)sh * scale;
	float dx = (cw - dw) * 0.5f;
	float dy = (ch - dh) * 0.5f;

	gs_effect_t *effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	if (!effect)
		return;

	gs_eparam_t *image = gs_effect_get_param_by_name(effect, "image");
	if (!image)
		return;
	gs_effect_set_texture(image, tex);

	gs_matrix_push();
	gs_matrix_translate3f(dx, dy, 0.0f);
	gs_matrix_scale3f(scale, scale, 1.0f);
	while (gs_effect_loop(effect, "Draw"))
		gs_draw_sprite(tex, 0, sw, sh);
	gs_matrix_pop();
}

/* ------------------------------------------------------------------------- */
/* Source callbacks                                                          */

static const char *fp_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FolderPlayer");
}

static void *fp_create(obs_data_t *settings, obs_source_t *source)
{
	folder_player *fp = bzalloc(sizeof(folder_player));
	fp->source = source;
	fp->image_sec = FP_DEFAULT_IMAGE_SEC;
	fp->rescan_sec = FP_DEFAULT_RESCAN_SEC;
	os_atomic_store_long(&fp->canvas_w, FP_DEFAULT_WIDTH);
	os_atomic_store_long(&fp->canvas_h, FP_DEFAULT_HEIGHT);
	fp->order = FP_ORDER_SEQUENTIAL;
	pthread_mutex_init(&fp->settings_mutex, NULL);

	fp->media = obs_source_create_private("ffmpeg_source", "FolderPlayerMedia", NULL);
	if (fp->media) {
		obs_data_t *ms = obs_data_create();
		obs_data_set_bool(ms, "is_local_file", true);
		obs_data_set_bool(ms, "looping", false);
		obs_data_set_bool(ms, "restart_on_activate", false);
		obs_data_set_bool(ms, "close_when_inactive", false);
		obs_data_set_bool(ms, "clear_on_media_end", false);
		obs_source_update(fp->media, ms);
		obs_data_release(ms);

		signal_handler_t *sh = obs_source_get_signal_handler(fp->media);
		if (sh)
			signal_handler_connect(sh, "media_ended", fp_on_media_ended, fp);

		obs_source_add_audio_capture_callback(fp->media, fp_on_audio, fp);

		/* Make the child "showing" so media controls (restart) work and
		 * so the image/media sources tick their own animation logic. */
		obs_source_inc_showing(fp->media);
	}

	fp->image = obs_source_create_private("image_source", "FolderPlayerImage", NULL);
	if (fp->image)
		obs_source_inc_showing(fp->image);

	fp_update(fp, settings);
	fp_register_instance(fp);
	return fp;
}

static void fp_destroy(void *data)
{
	folder_player *fp = data;

	fp_unregister_instance(fp);

	if (fp->media) {
		signal_handler_t *sh = obs_source_get_signal_handler(fp->media);
		if (sh)
			signal_handler_disconnect(sh, "media_ended", fp_on_media_ended, fp);

		obs_source_remove_audio_capture_callback(fp->media, fp_on_audio, fp);
		obs_source_dec_showing(fp->media);
		obs_source_release(fp->media);
	}

	if (fp->image) {
		obs_source_dec_showing(fp->image);
		obs_source_release(fp->image);
	}

	for (size_t i = 0; i < fp->count; i++)
		bfree(fp->entries[i].path);
	bfree(fp->entries);
	bfree(fp->order_arr);
	bfree(fp->folder);
	bfree(fp->media_path);

	pthread_mutex_lock(&fp->settings_mutex);
	bfree(fp->requested.folder);
	fp->requested.folder = NULL;
	pthread_mutex_unlock(&fp->settings_mutex);
	pthread_mutex_destroy(&fp->settings_mutex);

	if (fp->texrender) {
		obs_enter_graphics();
		gs_texrender_destroy(fp->texrender);
		obs_leave_graphics();
	}

	bfree(fp);
}

static void fp_update(void *data, obs_data_t *settings)
{
	folder_player *fp = data;

	const char *folder = obs_data_get_string(settings, "folder");
	if (!folder)
		folder = "";
	int image_sec = (int)obs_data_get_int(settings, "image_duration");
	int order = (int)obs_data_get_int(settings, "order");
	int rescan = (int)obs_data_get_int(settings, "rescan_interval");
	int width = (int)obs_data_get_int(settings, "width");
	int height = (int)obs_data_get_int(settings, "height");

	/* The canvas size is only read, so publish it right away. */
	os_atomic_store_long(&fp->canvas_w, width < 16 ? 16 : (long)width);
	os_atomic_store_long(&fp->canvas_h, height < 16 ? 16 : (long)height);

	/* Everything else is applied from video_tick: this callback runs on the
	 * UI thread, while the playlist is owned by the graphics thread. */
	pthread_mutex_lock(&fp->settings_mutex);
	bfree(fp->requested.folder);
	fp->requested.folder = bstrdup(folder);
	fp->requested.image_sec = image_sec > 0 ? image_sec : FP_DEFAULT_IMAGE_SEC;
	fp->requested.order = order == FP_ORDER_RANDOM ? FP_ORDER_RANDOM : FP_ORDER_SEQUENTIAL;
	fp->requested.rescan_sec = rescan > 0 ? rescan : FP_DEFAULT_RESCAN_SEC;
	fp->requested_valid = true;
	pthread_mutex_unlock(&fp->settings_mutex);

	os_atomic_set_bool(&fp->req_settings, true);
}

static void fp_get_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "folder", "");
	obs_data_set_default_int(settings, "image_duration", FP_DEFAULT_IMAGE_SEC);
	obs_data_set_default_int(settings, "order", FP_ORDER_SEQUENTIAL);
	obs_data_set_default_int(settings, "rescan_interval", FP_DEFAULT_RESCAN_SEC);
	obs_data_set_default_int(settings, "width", FP_DEFAULT_WIDTH);
	obs_data_set_default_int(settings, "height", FP_DEFAULT_HEIGHT);
}

static obs_properties_t *fp_get_properties(void *data)
{
	UNUSED_PARAMETER(data);

	obs_properties_t *props = obs_properties_create();

	obs_properties_add_path(props, "folder", obs_module_text("FolderPath"), OBS_PATH_DIRECTORY, NULL, NULL);

	obs_properties_add_int(props, "image_duration", obs_module_text("ImageDuration"), 1, 3600, 1);

	obs_property_t *order = obs_properties_add_list(props, "order", obs_module_text("Order"),
							OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(order, obs_module_text("Order.Sequential"), FP_ORDER_SEQUENTIAL);
	obs_property_list_add_int(order, obs_module_text("Order.Random"), FP_ORDER_RANDOM);

	obs_properties_add_int(props, "rescan_interval", obs_module_text("RescanInterval"), 1, 3600, 1);

	obs_properties_add_int(props, "width", obs_module_text("CanvasWidth"), 16, 16384, 1);
	obs_properties_add_int(props, "height", obs_module_text("CanvasHeight"), 16, 16384, 1);

	return props;
}

static uint32_t fp_get_width(void *data)
{
	folder_player *fp = data;
	return (uint32_t)os_atomic_load_long(&fp->canvas_w);
}

static uint32_t fp_get_height(void *data)
{
	folder_player *fp = data;
	return (uint32_t)os_atomic_load_long(&fp->canvas_h);
}

static uint64_t fp_scan_interval_ns(const folder_player *fp)
{
	int sec = fp->rescan_sec > 0 ? fp->rescan_sec : FP_DEFAULT_RESCAN_SEC;
	return (uint64_t)sec * 1000000000ULL;
}

static void fp_video_tick(void *data, float seconds)
{
	UNUSED_PARAMETER(seconds);
	folder_player *fp = data;
	uint64_t now = os_gettime_ns();

	/* Requests from the dock arrive on the UI thread; consume them here so
	 * that every playback change happens on the graphics thread only. */
	if (os_atomic_exchange_bool(&fp->req_settings, false))
		fp_apply_requested(fp);

	if (os_atomic_exchange_bool(&fp->req_next, false))
		fp_advance(fp);

	if (os_atomic_exchange_bool(&fp->req_prev, false)) {
		if (fp->count > 0) {
			if (!fp->has_current)
				fp_start_entry(fp, 0);
			else
				fp_start_entry(fp, (fp->order_pos + fp->count - 1) % fp->count);
		}
	}

	bool want_paused = os_atomic_load_bool(&fp->paused_req);
	if (want_paused != fp->paused)
		fp_set_paused(fp, want_paused);

	if (os_atomic_exchange_bool(&fp->req_rescan, false)) {
		obs_log(LOG_DEBUG, "Manual rescan requested");
		fp_rescan(fp);
		fp->next_scan_ns = now + fp_scan_interval_ns(fp);
	}

	if (now >= fp->next_scan_ns) {
		fp_rescan(fp);
		fp->next_scan_ns = now + fp_scan_interval_ns(fp);
	}

	if (fp->count == 0) {
		fp->has_current = false;
		return;
	}

	if (!fp->has_current) {
		fp_start_entry(fp, fp->order_pos);
		return;
	}

	if (fp->current_is_video) {
		enum obs_media_state state = fp->media ? obs_source_media_get_state(fp->media)
						       : OBS_MEDIA_STATE_NONE;

		if (state == OBS_MEDIA_STATE_PLAYING) {
			fp->await_play = false;
			fp->video_ended = false;
		}

		bool ended = (state == OBS_MEDIA_STATE_ENDED) || fp->video_ended;
		bool failed = (state == OBS_MEDIA_STATE_ERROR);
		if (ended || failed) {
			/* Ignore a stale ENDED from the previously loaded file until
			 * playback of the new one has actually started. */
			if (!fp->await_play || now - fp->video_start_ns > 1500000000ULL) {
				fp->video_ended = false;
				fp_advance(fp);
			}
		}
	} else {
		if (!fp->paused && now >= fp->image_deadline_ns)
			fp_advance(fp);
	}
}

static void fp_video_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	folder_player *fp = data;

	if (!fp->has_current)
		return;

	if (fp->current_is_video)
		fp_render_child(fp, fp->media);
	else
		fp_render_child(fp, fp->image);
}

struct obs_source_info folder_player_info = {
	.id = "folder-player",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_AUDIO | OBS_SOURCE_CUSTOM_DRAW,
	.get_name = fp_get_name,
	.create = fp_create,
	.destroy = fp_destroy,
	.update = fp_update,
	.get_defaults = fp_get_defaults,
	.get_properties = fp_get_properties,
	.get_width = fp_get_width,
	.get_height = fp_get_height,
	.video_tick = fp_video_tick,
	.video_render = fp_video_render,
	.icon_type = OBS_ICON_TYPE_SLIDESHOW,
};

/* ------------------------------------------------------------------------- */
/* Actions for the dock panel                                                */

/* The dock runs on the UI thread: it only publishes requests here. The actual
 * work happens in fp_video_tick (graphics thread), see the fields above. */
void fp_action_next(obs_source_t *source)
{
	folder_player *fp = fp_find_instance(source);
	if (!fp)
		return;

	os_atomic_set_bool(&fp->paused_req, false);
	os_atomic_set_bool(&fp->req_next, true);
}

void fp_action_prev(obs_source_t *source)
{
	folder_player *fp = fp_find_instance(source);
	if (!fp)
		return;

	os_atomic_set_bool(&fp->paused_req, false);
	os_atomic_set_bool(&fp->req_prev, true);
}

void fp_action_toggle_pause(obs_source_t *source)
{
	folder_player *fp = fp_find_instance(source);
	if (!fp)
		return;

	bool paused = os_atomic_load_bool(&fp->paused_req);
	os_atomic_set_bool(&fp->paused_req, !paused);
}

bool fp_action_is_paused(obs_source_t *source)
{
	folder_player *fp = fp_find_instance(source);
	return fp ? os_atomic_load_bool(&fp->paused_req) : false;
}

void fp_action_rescan(obs_source_t *source)
{
	folder_player *fp = fp_find_instance(source);
	if (!fp)
		return;

	os_atomic_set_bool(&fp->req_rescan, true);
}

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return obs_module_text("Description");
}

MODULE_EXPORT const char *obs_module_name(void)
{
	return "Folder Player";
}

bool obs_module_load(void)
{
	/* Seed rand() so the "Random" order differs between OBS sessions. */
	srand((unsigned int)(os_gettime_ns() ^ (uint64_t)(uintptr_t)&folder_player_info));

	obs_register_source(&folder_player_info);
#ifdef FP_WITH_DOCK
	fp_dock_init();
#endif
	obs_log(LOG_INFO, "Folder Player loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
#ifdef FP_WITH_DOCK
	fp_dock_shutdown();
#endif
	obs_log(LOG_INFO, "Folder Player unloaded");
}
