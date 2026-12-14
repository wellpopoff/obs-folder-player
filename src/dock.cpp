/*
Folder Player - OBS Studio source plugin
Dock panel (Qt) controlling the source and the day/night scene switcher.

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program; if not, see <https://www.gnu.org/licenses/>
*/

#include <obs-module.h>
#include <obs-frontend-api.h>

#include <util/bmem.h>
#include <util/platform.h>

#include <QtCore/QSignalBlocker>
#include <QtCore/QRect>
#include <QtCore/QTime>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDockWidget>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QTimeEdit>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidget>

#include "dock.h"
#include "folder-player-internal.h"
#include "plugin-support.h"

#include <cstring>
#include <map>
#include <string>
#include <vector>

/* The whole file intentionally avoids Q_OBJECT/moc: the UI is built from stock
 * Qt widgets and their signals are connected to lambdas. This keeps the
 * self-contained Linux build (no moc step) and the Windows build simple. */

namespace {

constexpr int kImageSecondsMin = 1;
constexpr int kImageSecondsMax = 3600;
constexpr int kCanvasMin = 16;
constexpr int kCanvasMax = 16384;

QWidget *g_dock = nullptr;

QComboBox *g_src_combo = nullptr;
QPushButton *g_refresh_btn = nullptr;
QLineEdit *g_folder = nullptr;
QPushButton *g_browse_btn = nullptr;
QSpinBox *g_duration = nullptr;
QComboBox *g_order = nullptr;
QSpinBox *g_rescan = nullptr;
QSpinBox *g_width = nullptr;
QSpinBox *g_height = nullptr;
QPushButton *g_prev_btn = nullptr;
QPushButton *g_next_btn = nullptr;
QPushButton *g_pause_btn = nullptr;
QPushButton *g_rescan_btn = nullptr;

QCheckBox *g_enabled = nullptr;
QComboBox *g_day_scene = nullptr;
QComboBox *g_night_scene = nullptr;
QTimeEdit *g_day_start = nullptr;
QTimeEdit *g_night_start = nullptr;
QPushButton *g_apply_now = nullptr;
QLabel *g_status = nullptr;
QTimer *g_timer = nullptr;
QTimer *g_flush_timer = nullptr;       /* safety-net flush of dock.json */
QTimer *g_project_save_timer = nullptr; /* debounced obs_frontend_save() */

bool g_updating = false;
bool g_dirty = false;
std::string g_saved_source;
std::string g_saved_source_uuid;
int g_last_state = 0; /* 0 = unknown, 1 = day, 2 = night */

/* Day/night switcher settings are stored per scene collection: scene names
 * (and even their UUIDs) belong to one collection, so a single global set
 * would silently break after switching collections. */
struct SwitcherSettings {
	bool enabled = false;
	std::string day_uuid;
	std::string day_name;
	std::string night_uuid;
	std::string night_name;
	int day_hour = 9;
	int day_minute = 0;
	int night_hour = 21;
	int night_minute = 0;
};

std::map<std::string, SwitcherSettings> g_switchers;
std::string g_collection;

constexpr int kUuidRole = Qt::UserRole + 1;

/* The frontend creates the QDockWidget itself and always starts it hidden
 * (OBSStudioAPI::obs_frontend_add_dock_by_id). Qt's restoreState() runs before
 * plugins add their docks, so OBS cannot restore our dock for us. We therefore
 * persist its visibility/floating state and restore it right after creation. */
QDockWidget *g_qdock = nullptr;
bool g_dock_visible = true;
bool g_dock_floating = false;
int g_dock_area = (int)Qt::RightDockWidgetArea;
QRect g_dock_rect;
bool g_dock_rect_valid = false;

void forget_widgets();

const char *T(const char *key)
{
	return obs_module_text(key);
}

/* ------------------------------------------------------------------------- */
/* Small helpers                                                             */

void save_settings();
void mark_dirty();

QString combo_uuid(QComboBox *combo)
{
	if (!combo || combo->currentIndex() < 0)
		return QString();
	return combo->itemData(combo->currentIndex(), kUuidRole).toString();
}

/* Prefer the stable UUID; fall back to the display name for settings written
 * by an older version of the dock. */
void select_by_uuid_or_name(QComboBox *combo, const QString &uuid, const QString &name)
{
	if (!combo)
		return;

	int index = -1;
	if (!uuid.isEmpty()) {
		for (int i = 0; i < combo->count(); i++) {
			if (combo->itemData(i, kUuidRole).toString() == uuid) {
				index = i;
				break;
			}
		}
	}
	if (index < 0 && !name.isEmpty())
		index = combo->findData(name);

	combo->setCurrentIndex(index);
}

std::string current_collection_name()
{
	char *name = obs_frontend_get_current_scene_collection();
	std::string result = name ? name : "";
	bfree(name);
	return result;
}

SwitcherSettings read_switcher_widgets()
{
	SwitcherSettings s;
	if (!g_enabled)
		return s;

	s.enabled = g_enabled->isChecked();
	s.day_uuid = combo_uuid(g_day_scene).toUtf8().constData();
	s.day_name = g_day_scene->currentData().toString().toUtf8().constData();
	s.night_uuid = combo_uuid(g_night_scene).toUtf8().constData();
	s.night_name = g_night_scene->currentData().toString().toUtf8().constData();
	if (g_day_start) {
		s.day_hour = g_day_start->time().hour();
		s.day_minute = g_day_start->time().minute();
	}
	if (g_night_start) {
		s.night_hour = g_night_start->time().hour();
		s.night_minute = g_night_start->time().minute();
	}
	return s;
}

void apply_switcher(const SwitcherSettings &s)
{
	if (!g_enabled)
		return;

	g_enabled->setChecked(s.enabled);
	select_by_uuid_or_name(g_day_scene, QString::fromStdString(s.day_uuid),
			       QString::fromStdString(s.day_name));
	select_by_uuid_or_name(g_night_scene, QString::fromStdString(s.night_uuid),
			       QString::fromStdString(s.night_name));
	if (g_day_start)
		g_day_start->setTime(QTime(s.day_hour, s.day_minute));
	if (g_night_start)
		g_night_start->setTime(QTime(s.night_hour, s.night_minute));
}

void mark_dirty()
{
	g_dirty = true;
}

/* OBS persists the source settings (folder, duration, order, rescan, canvas)
 * with the scene collection, but only when it saves it. Saving from the dock
 * used to rely on a clean exit, so a crash or a scene collection switch could
 * throw the changes away. Ask OBS to save a few seconds after the last edit. */
void schedule_project_save()
{
	if (g_project_save_timer)
		g_project_save_timer->start();
}

/* ------------------------------------------------------------------------- */
/* Settings (dock.json in the plugin config directory)                       */

std::string config_path()
{
	char *path = obs_module_config_path("dock.json");
	std::string result = path ? path : "";
	bfree(path);
	return result;
}

void save_settings()
{
	if (g_updating || !g_dock)
		return;

	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}

	/* Remember the switcher state for the collection that is active right now
	 * and keep every other collection's entry untouched. */
	SwitcherSettings sw = read_switcher_widgets();
	if (!g_collection.empty())
		g_switchers[g_collection] = sw;

	obs_data_t *data = obs_data_create();

	QByteArray source_name;
	QByteArray source_uuid;
	if (g_src_combo) {
		source_name = g_src_combo->currentData().toString().toUtf8();
		source_uuid = combo_uuid(g_src_combo).toUtf8();
	}
	obs_data_set_string(data, "source", source_name.constData());
	obs_data_set_string(data, "source_uuid", source_uuid.constData());
	obs_data_set_string(data, "scene_collection", g_collection.c_str());

	/* Flat keys: the current collection, also readable by older builds. */
	obs_data_set_bool(data, "switcher_enabled", sw.enabled);
	obs_data_set_string(data, "scene_day", sw.day_name.c_str());
	obs_data_set_string(data, "scene_day_uuid", sw.day_uuid.c_str());
	obs_data_set_string(data, "scene_night", sw.night_name.c_str());
	obs_data_set_string(data, "scene_night_uuid", sw.night_uuid.c_str());
	obs_data_set_int(data, "day_hour", sw.day_hour);
	obs_data_set_int(data, "day_minute", sw.day_minute);
	obs_data_set_int(data, "night_hour", sw.night_hour);
	obs_data_set_int(data, "night_minute", sw.night_minute);

	/* One entry per scene collection. */
	obs_data_t *collections = obs_data_create();
	for (const auto &entry : g_switchers) {
		const SwitcherSettings &s = entry.second;
		obs_data_t *item = obs_data_create();
		obs_data_set_bool(item, "switcher_enabled", s.enabled);
		obs_data_set_string(item, "scene_day", s.day_name.c_str());
		obs_data_set_string(item, "scene_day_uuid", s.day_uuid.c_str());
		obs_data_set_string(item, "scene_night", s.night_name.c_str());
		obs_data_set_string(item, "scene_night_uuid", s.night_uuid.c_str());
		obs_data_set_int(item, "day_hour", s.day_hour);
		obs_data_set_int(item, "day_minute", s.day_minute);
		obs_data_set_int(item, "night_hour", s.night_hour);
		obs_data_set_int(item, "night_minute", s.night_minute);
		obs_data_set_obj(collections, entry.first.c_str(), item);
		obs_data_release(item);
	}
	obs_data_set_obj(data, "collections", collections);
	obs_data_release(collections);

	/* Dock state (see g_qdock comment above). */
	bool dock_floating = g_dock_floating;
	int dock_area = g_dock_area;
	if (g_qdock) {
		dock_floating = g_qdock->isFloating();
		QMainWindow *mw = qobject_cast<QMainWindow *>(g_qdock->parentWidget());
		if (!dock_floating && mw) {
			int area = (int)mw->dockWidgetArea(g_qdock);
			if (area != 0)
				dock_area = area;
		}
	}
	g_dock_floating = dock_floating;
	g_dock_area = dock_area;
	/* isHidden() (not isVisible()) so minimizing/closing the main window does
	 * not count as "the user closed the dock". */
	obs_data_set_bool(data, "dock_visible", g_qdock ? !g_qdock->isHidden() : g_dock_visible);
	obs_data_set_bool(data, "dock_floating", dock_floating);
	obs_data_set_int(data, "dock_area", dock_area);
	if (dock_floating && g_qdock) {
		QRect r = g_qdock->frameGeometry();
		obs_data_set_int(data, "dock_x", r.x());
		obs_data_set_int(data, "dock_y", r.y());
		obs_data_set_int(data, "dock_w", r.width());
		obs_data_set_int(data, "dock_h", r.height());
	}

	std::string path = config_path();
	if (path.empty()) {
		obs_data_release(data);
		return;
	}

	obs_data_save_json_safe(data, path.c_str(), "tmp", "bak");
	obs_data_release(data);

	if (os_file_exists(path.c_str())) {
		g_dirty = false;
		obs_log(LOG_INFO,
			"Settings saved: source='%s' (uuid=%s), switcher=%d, day='%s', night='%s', collection='%s'",
			source_name.constData(), source_uuid.constData(), sw.enabled ? 1 : 0,
			sw.day_name.c_str(), sw.night_name.c_str(), g_collection.c_str());
	} else {
		obs_log(LOG_WARNING, "Failed to save the dock settings to '%s'", path.c_str());
	}
}

/* Called from the widget handlers: write right away and keep the safety-net
 * timer armed in case the immediate write was skipped. */
void request_save()
{
	mark_dirty();
	if (g_flush_timer)
		g_flush_timer->start();
	save_settings();
}

void load_settings()
{
	std::string path = config_path();
	g_collection = current_collection_name();

	obs_data_t *data = path.empty() ? nullptr : obs_data_create_from_json_file(path.c_str());
	if (!data) {
		obs_log(LOG_INFO, "No dock settings at '%s'; using defaults", path.c_str());
		g_saved_source.clear();
		g_saved_source_uuid.clear();
		return;
	}

	g_saved_source = obs_data_get_string(data, "source");
	g_saved_source_uuid = obs_data_get_string(data, "source_uuid");
	if (g_saved_source.empty() && g_src_combo)
		g_saved_source = g_src_combo->currentData().toString().toUtf8().constData();

	/* All per-collection entries. */
	obs_data_t *collections = obs_data_get_obj(data, "collections");
	if (collections) {
		for (obs_data_item_t *item = obs_data_first(collections); item;
		     obs_data_item_next(&item)) {
			const char *name = obs_data_item_get_name(item);
			obs_data_t *entry = obs_data_item_get_obj(item);
			if (!name || !entry) {
				if (entry)
					obs_data_release(entry);
				continue;
			}

			SwitcherSettings s;
			s.enabled = obs_data_get_bool(entry, "switcher_enabled");
			s.day_name = obs_data_get_string(entry, "scene_day");
			s.day_uuid = obs_data_get_string(entry, "scene_day_uuid");
			s.night_name = obs_data_get_string(entry, "scene_night");
			s.night_uuid = obs_data_get_string(entry, "scene_night_uuid");
			s.day_hour = (int)obs_data_get_int(entry, "day_hour");
			s.day_minute = (int)obs_data_get_int(entry, "day_minute");
			s.night_hour = (int)obs_data_get_int(entry, "night_hour");
			s.night_minute = (int)obs_data_get_int(entry, "night_minute");
			g_switchers[name] = s;
			obs_data_release(entry);
		}
		obs_data_release(collections);
	}

	auto it = g_switchers.find(g_collection);
	if (it != g_switchers.end()) {
		apply_switcher(it->second);
	} else {
		/* No entry for this collection yet: take the flat keys written by an
		 * older version (or by the first run) as the starting point. */
		SwitcherSettings s;
		s.enabled = obs_data_get_bool(data, "switcher_enabled");
		s.day_name = obs_data_get_string(data, "scene_day");
		s.day_uuid = obs_data_get_string(data, "scene_day_uuid");
		s.night_name = obs_data_get_string(data, "scene_night");
		s.night_uuid = obs_data_get_string(data, "scene_night_uuid");
		s.day_hour = (int)obs_data_get_int(data, "day_hour");
		s.day_minute = (int)obs_data_get_int(data, "day_minute");
		s.night_hour = (int)obs_data_get_int(data, "night_hour");
		s.night_minute = (int)obs_data_get_int(data, "night_minute");
		apply_switcher(s);
		g_switchers[g_collection] = s;
	}

	if (obs_data_has_user_value(data, "dock_visible"))
		g_dock_visible = obs_data_get_bool(data, "dock_visible");
	if (obs_data_has_user_value(data, "dock_floating"))
		g_dock_floating = obs_data_get_bool(data, "dock_floating");
	if (obs_data_has_user_value(data, "dock_area")) {
		int area = (int)obs_data_get_int(data, "dock_area");
		if (area != 0)
			g_dock_area = area;
	}
	if (obs_data_has_user_value(data, "dock_x")) {
		QRect r((int)obs_data_get_int(data, "dock_x"), (int)obs_data_get_int(data, "dock_y"),
			(int)obs_data_get_int(data, "dock_w"), (int)obs_data_get_int(data, "dock_h"));
		if (r.width() > 0 && r.height() > 0) {
			g_dock_rect = r;
			g_dock_rect_valid = true;
		}
	}

	obs_log(LOG_INFO,
		"Settings loaded: source='%s' (uuid=%s), switcher=%d, day='%s', night='%s', collection='%s'",
		g_saved_source.c_str(), g_saved_source_uuid.c_str(),
		g_enabled && g_enabled->isChecked() ? 1 : 0,
		g_day_scene ? g_day_scene->currentData().toString().toUtf8().constData() : "",
		g_night_scene ? g_night_scene->currentData().toString().toUtf8().constData() : "",
		g_collection.c_str());

	obs_data_release(data);
}

/* ------------------------------------------------------------------------- */
/* Folder Player source helpers                                              */

struct NamedSource {
	std::string name;
	std::string uuid;
};

bool enum_folder_player_sources(void *param, obs_source_t *source)
{
	auto *sources = static_cast<std::vector<NamedSource> *>(param);
	if (std::strcmp(obs_source_get_id(source), "folder-player") == 0) {
		NamedSource entry;
		entry.name = obs_source_get_name(source);
		const char *uuid = obs_source_get_uuid(source);
		entry.uuid = uuid ? uuid : "";
		sources->push_back(entry);
	}
	return true;
}

std::vector<NamedSource> folder_player_sources()
{
	std::vector<NamedSource> sources;
	obs_enum_sources(enum_folder_player_sources, &sources);
	return sources;
}

std::vector<NamedSource> scene_names()
{
	std::vector<NamedSource> names;
	struct obs_frontend_source_list scenes = {};
	obs_frontend_get_scenes(&scenes);
	for (size_t i = 0; i < scenes.sources.num; i++) {
		NamedSource entry;
		entry.name = obs_source_get_name(scenes.sources.array[i]);
		const char *uuid = obs_source_get_uuid(scenes.sources.array[i]);
		entry.uuid = uuid ? uuid : "";
		names.push_back(entry);
	}
	obs_frontend_source_list_free(&scenes);
	return names;
}

obs_source_t *current_source()
{
	if (!g_src_combo)
		return nullptr;

	/* UUID first: renaming the source in OBS must not lose the selection. */
	QByteArray uuid = combo_uuid(g_src_combo).toUtf8();
	if (!uuid.isEmpty()) {
		obs_source_t *source = obs_get_source_by_uuid(uuid.constData()); /* caller releases */
		if (source)
			return source;
	}

	QByteArray name = g_src_combo->currentData().toString().toUtf8();
	if (name.isEmpty())
		return nullptr;
	return obs_get_source_by_name(name.constData()); /* caller releases */
}

void load_source_settings()
{
	if (!g_dock)
		return;

	const bool was_updating = g_updating;
	g_updating = true;

	obs_source_t *source = current_source();
	if (source) {
		obs_data_t *settings = obs_source_get_settings(source);

		g_folder->setText(QString::fromUtf8(obs_data_get_string(settings, "folder")));
		g_duration->setValue((int)obs_data_get_int(settings, "image_duration"));
		int order = (int)obs_data_get_int(settings, "order");
		int order_index = g_order->findData(order);
		g_order->setCurrentIndex(order_index >= 0 ? order_index : 0);
		g_rescan->setValue((int)obs_data_get_int(settings, "rescan_interval"));
		g_width->setValue((int)obs_data_get_int(settings, "width"));
		g_height->setValue((int)obs_data_get_int(settings, "height"));

		obs_log(LOG_INFO,
			"Dock fields loaded for '%s': folder='%s', image=%d s, order=%d, rescan=%d s, canvas=%dx%d",
			obs_source_get_name(source), obs_data_get_string(settings, "folder"),
			(int)obs_data_get_int(settings, "image_duration"),
			(int)obs_data_get_int(settings, "order"),
			(int)obs_data_get_int(settings, "rescan_interval"),
			(int)obs_data_get_int(settings, "width"), (int)obs_data_get_int(settings, "height"));

		obs_data_release(settings);
		obs_source_release(source);
	} else {
		g_folder->clear();
		g_duration->setValue(kImageSecondsMin);
		g_order->setCurrentIndex(0);
		g_rescan->setValue(30);
		g_width->setValue(1920);
		g_height->setValue(1080);
	}

	g_updating = was_updating;
}

void update_pause_button()
{
	if (!g_pause_btn)
		return;

	bool paused = false;
	obs_source_t *source = current_source();
	if (source) {
		paused = fp_action_is_paused(source);
		obs_source_release(source);
	}
	g_pause_btn->setText(T(paused ? "Dock.Resume" : "Dock.Pause"));
}

void set_controls_enabled(bool enabled)
{
	for (QWidget *widget : {static_cast<QWidget *>(g_folder), static_cast<QWidget *>(g_browse_btn),
				static_cast<QWidget *>(g_duration), static_cast<QWidget *>(g_order),
				static_cast<QWidget *>(g_rescan), static_cast<QWidget *>(g_width),
				static_cast<QWidget *>(g_height), static_cast<QWidget *>(g_prev_btn),
				static_cast<QWidget *>(g_next_btn), static_cast<QWidget *>(g_pause_btn),
				static_cast<QWidget *>(g_rescan_btn)}) {
		if (widget)
			widget->setEnabled(enabled);
	}
}

/* Write a single setting from the dock. Writing all fields on every change
 * used to clobber values the dock had not loaded yet (or values edited in the
 * source properties in the meantime), so each widget only writes its own key. */
void apply_source_int(const char *key, int value)
{
	if (g_updating || !g_dock)
		return;

	obs_source_t *source = current_source();
	if (!source)
		return;

	obs_data_t *settings = obs_source_get_settings(source);
	obs_data_set_int(settings, key, value);
	obs_source_update(source, settings);
	obs_data_release(settings);
	obs_source_release(source);

	update_pause_button();

	/* OBS saves the source settings with the scene collection; do not wait for
	 * a clean exit, otherwise a crash or a collection switch loses them. */
	schedule_project_save();
}

void apply_source_folder()
{
	if (g_updating || !g_dock)
		return;

	obs_source_t *source = current_source();
	if (!source)
		return;

	obs_data_t *settings = obs_source_get_settings(source);
	QByteArray folder = g_folder->text().toUtf8();
	obs_data_set_string(settings, "folder", folder.constData());
	obs_source_update(source, settings);
	obs_data_release(settings);
	obs_source_release(source);

	schedule_project_save();
}

void reload_sources(bool force_load)
{
	if (!g_src_combo || g_updating)
		return;

	QString previous = g_src_combo->currentData().toString();
	QString previous_uuid = combo_uuid(g_src_combo);
	if (previous.isEmpty())
		previous = QString::fromStdString(g_saved_source);
	if (previous_uuid.isEmpty())
		previous_uuid = QString::fromStdString(g_saved_source_uuid);

	std::vector<NamedSource> sources = folder_player_sources();

	const bool blocked = g_src_combo->blockSignals(true);
	g_src_combo->clear();
	for (const NamedSource &entry : sources) {
		QString qname = QString::fromUtf8(entry.name.c_str());
		int index = g_src_combo->count();
		g_src_combo->addItem(qname, qname);
		g_src_combo->setItemData(index, QString::fromUtf8(entry.uuid.c_str()), kUuidRole);
	}
	if (g_src_combo->count() == 0) {
		g_src_combo->addItem(T("Dock.NoSource"), QString());
	} else {
		select_by_uuid_or_name(g_src_combo, previous_uuid, previous);
		if (g_src_combo->currentIndex() < 0)
			g_src_combo->setCurrentIndex(0);
	}
	g_src_combo->blockSignals(blocked);

	QString current = g_src_combo->currentData().toString();
	QString current_uuid = combo_uuid(g_src_combo);
	set_controls_enabled(!current.isEmpty());
	if (force_load || current != previous || current_uuid != previous_uuid)
		load_source_settings();
	update_pause_button();
}

/* ------------------------------------------------------------------------- */
/* Day/night scene switcher                                                  */

void switch_to_scene(const QString &uuid, const QString &name)
{
	if (uuid.isEmpty() && name.isEmpty())
		return;

	struct obs_frontend_source_list scenes = {};
	obs_frontend_get_scenes(&scenes);

	obs_source_t *match = nullptr;
	if (!uuid.isEmpty()) {
		for (size_t i = 0; i < scenes.sources.num; i++) {
			obs_source_t *scene = scenes.sources.array[i];
			const char *scene_uuid = obs_source_get_uuid(scene);
			if (scene_uuid && uuid == QString::fromUtf8(scene_uuid)) {
				match = scene;
				break;
			}
		}
	}
	if (!match && !name.isEmpty()) {
		QByteArray utf8 = name.toUtf8();
		for (size_t i = 0; i < scenes.sources.num; i++) {
			obs_source_t *scene = scenes.sources.array[i];
			if (std::strcmp(obs_source_get_name(scene), utf8.constData()) == 0) {
				match = scene;
				break;
			}
		}
	}

	if (match)
		obs_frontend_set_current_scene(match);

	obs_frontend_source_list_free(&scenes);
}

void switcher_check(bool force)
{
	if (!g_dock || !g_enabled)
		return;

	if (!g_enabled->isChecked()) {
		g_last_state = 0;
		return;
	}

	QString day = g_day_scene->currentData().toString();
	QString night = g_night_scene->currentData().toString();
	if (day.isEmpty() || night.isEmpty())
		return;
	QString day_uuid = combo_uuid(g_day_scene);
	QString night_uuid = combo_uuid(g_night_scene);

	QTime now = QTime::currentTime();
	const int current = now.hour() * 60 + now.minute();
	const int day_start = g_day_start->time().hour() * 60 + g_day_start->time().minute();
	const int night_start = g_night_start->time().hour() * 60 + g_night_start->time().minute();

	int state;
	if (day_start < night_start)
		state = (current >= day_start && current < night_start) ? 1 : 2;
	else if (day_start > night_start)
		state = (current >= day_start || current < night_start) ? 1 : 2;
	else
		state = 1;

	if (!force && state == g_last_state)
		return;

	g_last_state = state;
	switch_to_scene(state == 1 ? day_uuid : night_uuid, state == 1 ? day : night);
	QByteArray chosen = (state == 1 ? day : night).toUtf8();
	obs_log(LOG_INFO, "Switcher: switched to '%s'", chosen.constData());
	if (g_status)
		g_status->setText(T(state == 1 ? "Dock.DayActive" : "Dock.NightActive"));
}

/* ------------------------------------------------------------------------- */
/* UI construction                                                           */

void reload_scenes()
{
	std::vector<NamedSource> names = scene_names();

	auto fill = [&names](QComboBox *combo) {
		if (!combo)
			return;

		QString previous = combo->currentData().toString();
		QString previous_uuid = combo_uuid(combo);

		const bool blocked = combo->blockSignals(true);
		combo->clear();
		for (const NamedSource &entry : names) {
			QString qname = QString::fromUtf8(entry.name.c_str());
			int index = combo->count();
			combo->addItem(qname, qname);
			combo->setItemData(index, QString::fromUtf8(entry.uuid.c_str()), kUuidRole);
		}
		select_by_uuid_or_name(combo, previous_uuid, previous);
		combo->blockSignals(blocked);
	};
	fill(g_day_scene);
	fill(g_night_scene);
}

#ifdef FP_DOCK_SELFTEST
/* Test-only build hook (-DFP_DOCK_SELFTEST): clicks the real dock buttons so
 * the UI wiring and the underlying actions can be verified automatically.
 * Not compiled into release builds. */
void selftest_log_state(const char *step)
{
	bool paused = false;
	obs_source_t *source = current_source();
	if (source) {
		paused = fp_action_is_paused(source);
		obs_source_release(source);
	}
	obs_log(LOG_INFO, "SELFTEST %s: paused=%d", step, paused);
}

void dock_selftest()
{
	const bool has_source = g_src_combo && !g_src_combo->currentData().toString().isEmpty();
	obs_log(LOG_INFO, "SELFTEST start: source=%s", has_source ? "yes" : "no");
	if (!has_source) {
		obs_log(LOG_INFO, "SELFTEST no source");
		return;
	}

	g_src_combo->setCurrentIndex(0);
	selftest_log_state("selected");

	/* One 100 ms timer drives the steps (QTimer::singleShot with a functor is
	 * avoided: it takes a std::chrono argument, which would cross the
	 * libc++/libstdc++ ABI boundary of the Qt library). */
	QTimer *timer = new QTimer(g_dock);
	QObject::connect(timer, &QTimer::timeout, [timer]() {
		static int step = 0;
		step++;
		switch (step) {
		case 8:
			g_next_btn->click();
			obs_log(LOG_INFO, "SELFTEST click next");
			break;
		case 14:
			selftest_log_state("after next");
			break;
		case 20:
			g_pause_btn->click();
			obs_log(LOG_INFO, "SELFTEST click pause");
			break;
		case 24:
			selftest_log_state("after pause");
			break;
		case 50:
			selftest_log_state("pause window end");
			break;
		case 52:
			g_next_btn->click();
			obs_log(LOG_INFO, "SELFTEST click next while paused");
			break;
		case 56:
			selftest_log_state("after next while paused");
			break;
		case 62:
			g_pause_btn->click();
			obs_log(LOG_INFO, "SELFTEST click pause again");
			break;
		case 66:
			selftest_log_state("resumed");
			break;
		case 70:
			g_pause_btn->click();
			obs_log(LOG_INFO, "SELFTEST click pause to resume");
			break;
		case 72:
			selftest_log_state("final resume");
			break;
		case 76:
			g_rescan_btn->click();
			obs_log(LOG_INFO, "SELFTEST click rescan");
			break;
		case 82:
			g_refresh_btn->click();
			obs_log(LOG_INFO, "SELFTEST click refresh");
			break;
		case 88:
			obs_log(LOG_INFO, "SELFTEST save settings");
			save_settings();
			break;
		case 100:
			obs_log(LOG_INFO, "SELFTEST done");
			timer->stop();
			timer->deleteLater();
			break;
		default:
			break;
		}
	});
	timer->start(100);
}
#endif

/* Saved geometry may belong to a monitor that is no longer connected, or have
 * been written while part of the dock was off-screen (e.g. the old
 * "y = -116" state, where the title bar cannot be grabbed). Keep the whole
 * floating dock inside the best matching screen. */
QRect clamp_dock_rect(const QRect &rect, bool *was_offscreen)
{
	QRect best_avail;
	int best_area = 0;
	for (QScreen *screen : QGuiApplication::screens()) {
		QRect avail = screen->availableGeometry();
		QRect inter = avail.intersected(rect);
		const int area = inter.width() > 0 && inter.height() > 0 ? inter.width() * inter.height() : 0;
		if (area > best_area) {
			best_area = area;
			best_avail = avail;
		}
	}

	if (best_avail.isNull()) {
		QScreen *primary = QGuiApplication::primaryScreen();
		best_avail = primary ? primary->availableGeometry() : QRect(0, 0, 1280, 720);
	}

	QRect result = rect;
	result.setWidth(qBound(320, rect.width() > 0 ? rect.width() : 480, best_avail.width()));
	result.setHeight(qBound(240, rect.height() > 0 ? rect.height() : 600, best_avail.height()));
	result.moveTopLeft(QPoint(qBound(best_avail.left(), rect.x(), best_avail.right() - result.width()),
				  qBound(best_avail.top(), rect.y(),
					 best_avail.bottom() - result.height())));

	if (was_offscreen)
		*was_offscreen = (result != rect);

	return result;
}

void create_dock()
{
	if (g_dock)
		return;

	QWidget *dock = new QWidget();
	QVBoxLayout *root = new QVBoxLayout(dock);
	root->setContentsMargins(6, 6, 6, 6);
	root->setSpacing(6);

	/* ---------------- Folder Player ---------------- */
	QGroupBox *player_box = new QGroupBox(T("Dock.Player"), dock);
	QVBoxLayout *player_layout = new QVBoxLayout(player_box);

	QHBoxLayout *source_row = new QHBoxLayout();
	source_row->addWidget(new QLabel(T("Dock.Source"), player_box));
	g_src_combo = new QComboBox(player_box);
	g_src_combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	source_row->addWidget(g_src_combo, 1);
	g_refresh_btn = new QPushButton(T("Dock.Refresh"), player_box);
	source_row->addWidget(g_refresh_btn);
	player_layout->addLayout(source_row);

	QHBoxLayout *folder_row = new QHBoxLayout();
	folder_row->addWidget(new QLabel(T("Dock.Folder"), player_box));
	g_folder = new QLineEdit(player_box);
	g_folder->setPlaceholderText(T("Dock.FolderPlaceholder"));
	folder_row->addWidget(g_folder, 1);
	g_browse_btn = new QPushButton(T("Dock.Browse"), player_box);
	folder_row->addWidget(g_browse_btn);
	player_layout->addLayout(folder_row);

	QFormLayout *player_form = new QFormLayout();
	g_duration = new QSpinBox(player_box);
	g_duration->setRange(kImageSecondsMin, kImageSecondsMax);
	g_duration->setSuffix(T("Dock.SecondsSuffix"));
	player_form->addRow(T("Dock.ImageDuration"), g_duration);

	g_order = new QComboBox(player_box);
	g_order->addItem(T("Order.Sequential"), 0);
	g_order->addItem(T("Order.Random"), 1);
	player_form->addRow(T("Dock.Order"), g_order);

	g_rescan = new QSpinBox(player_box);
	g_rescan->setRange(kImageSecondsMin, kImageSecondsMax);
	g_rescan->setSuffix(T("Dock.SecondsSuffix"));
	player_form->addRow(T("Dock.Rescan"), g_rescan);

	QHBoxLayout *canvas_row = new QHBoxLayout();
	g_width = new QSpinBox(player_box);
	g_width->setRange(kCanvasMin, kCanvasMax);
	g_height = new QSpinBox(player_box);
	g_height->setRange(kCanvasMin, kCanvasMax);
	canvas_row->addWidget(g_width, 1);
	canvas_row->addWidget(new QLabel(QStringLiteral("\u00d7"), player_box));
	canvas_row->addWidget(g_height, 1);
	player_form->addRow(T("Dock.Canvas"), canvas_row);
	player_layout->addLayout(player_form);

	QHBoxLayout *button_row = new QHBoxLayout();
	g_prev_btn = new QPushButton(T("Dock.Prev"), player_box);
	g_next_btn = new QPushButton(T("Dock.Next"), player_box);
	g_pause_btn = new QPushButton(T("Dock.Pause"), player_box);
	g_rescan_btn = new QPushButton(T("Dock.RescanNow"), player_box);
	button_row->addWidget(g_prev_btn);
	button_row->addWidget(g_next_btn);
	button_row->addWidget(g_pause_btn);
	button_row->addWidget(g_rescan_btn);
	player_layout->addLayout(button_row);

	root->addWidget(player_box);

	/* ---------------- Scene switcher ---------------- */
	QGroupBox *switch_box = new QGroupBox(T("Dock.Switcher"), dock);
	QVBoxLayout *switch_layout = new QVBoxLayout(switch_box);

	g_enabled = new QCheckBox(T("Dock.Enabled"), switch_box);
	switch_layout->addWidget(g_enabled);

	QFormLayout *switch_form = new QFormLayout();
	g_day_scene = new QComboBox(switch_box);
	switch_form->addRow(T("Dock.DayScene"), g_day_scene);
	g_day_start = new QTimeEdit(switch_box);
	g_day_start->setDisplayFormat(QStringLiteral("HH:mm"));
	switch_form->addRow(T("Dock.DayStart"), g_day_start);
	g_night_scene = new QComboBox(switch_box);
	switch_form->addRow(T("Dock.NightScene"), g_night_scene);
	g_night_start = new QTimeEdit(switch_box);
	g_night_start->setDisplayFormat(QStringLiteral("HH:mm"));
	switch_form->addRow(T("Dock.NightStart"), g_night_start);
	switch_layout->addLayout(switch_form);

	g_apply_now = new QPushButton(T("Dock.ApplyNow"), switch_box);
	switch_layout->addWidget(g_apply_now);

	g_status = new QLabel(QString(), switch_box);
	switch_layout->addWidget(g_status);

	root->addWidget(switch_box);
	root->addStretch(1);

	/* ---------------- timers ---------------- */
	/* Flush dock.json if an immediate save was skipped, and let OBS persist the
	 * scene collection shortly after the last edit made in the dock. */
	g_flush_timer = new QTimer(dock);
	g_flush_timer->setSingleShot(true);
	g_flush_timer->setInterval(2000);
	QObject::connect(g_flush_timer, &QTimer::timeout, [] {
		if (g_dirty)
			save_settings();
	});

	g_project_save_timer = new QTimer(dock);
	g_project_save_timer->setSingleShot(true);
	g_project_save_timer->setInterval(3000);
	QObject::connect(g_project_save_timer, &QTimer::timeout, [] {
		obs_log(LOG_INFO, "Saving the scene collection after dock changes");
		obs_frontend_save();
	});

	/* ---------------- connections ---------------- */
	QObject::connect(g_refresh_btn, &QPushButton::clicked, [] { reload_sources(true); });

	QObject::connect(g_src_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), [](int) {
		if (g_updating)
			return;
		load_source_settings();
		update_pause_button();
		request_save();
	});

	QObject::connect(g_folder, &QLineEdit::editingFinished, [] { apply_source_folder(); });

	QObject::connect(g_browse_btn, &QPushButton::clicked, [] {
		QString dir = QFileDialog::getExistingDirectory(g_dock, T("Dock.ChooseFolder"),
								g_folder->text());
		if (!dir.isEmpty()) {
			g_folder->setText(dir);
			apply_source_folder();
		}
	});

	QObject::connect(g_duration, QOverload<int>::of(&QSpinBox::valueChanged), [](int value) {
		apply_source_int("image_duration", value);
	});
	QObject::connect(g_rescan, QOverload<int>::of(&QSpinBox::valueChanged), [](int value) {
		apply_source_int("rescan_interval", value);
	});
	QObject::connect(g_width, QOverload<int>::of(&QSpinBox::valueChanged), [](int value) {
		apply_source_int("width", value);
	});
	QObject::connect(g_height, QOverload<int>::of(&QSpinBox::valueChanged), [](int value) {
		apply_source_int("height", value);
	});

	QObject::connect(g_order, QOverload<int>::of(&QComboBox::currentIndexChanged), [](int) {
		apply_source_int("order", g_order->currentData().toInt());
	});

	QObject::connect(g_prev_btn, &QPushButton::clicked, [] {
		obs_source_t *source = current_source();
		if (source) {
			fp_action_prev(source);
			obs_source_release(source);
		}
		update_pause_button();
	});

	QObject::connect(g_next_btn, &QPushButton::clicked, [] {
		obs_source_t *source = current_source();
		if (source) {
			fp_action_next(source);
			obs_source_release(source);
		}
		update_pause_button();
	});

	QObject::connect(g_pause_btn, &QPushButton::clicked, [] {
		obs_source_t *source = current_source();
		if (source) {
			fp_action_toggle_pause(source);
			obs_source_release(source);
		}
		update_pause_button();
	});

	QObject::connect(g_rescan_btn, &QPushButton::clicked, [] {
		obs_source_t *source = current_source();
		if (source) {
			fp_action_rescan(source);
			obs_source_release(source);
		}
	});

	QObject::connect(g_enabled, &QCheckBox::toggled, [](bool checked) {
		request_save();
		if (checked)
			switcher_check(true);
		else
			g_last_state = 0;
	});
	for (QComboBox *combo : {g_day_scene, g_night_scene})
		QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), [](int) {
			request_save();
		});
	for (QTimeEdit *edit : {g_day_start, g_night_start})
		QObject::connect(edit, &QTimeEdit::timeChanged, [](const QTime &) { request_save(); });

	QObject::connect(g_apply_now, &QPushButton::clicked, [] { switcher_check(true); });

	/* ---------------- defaults and state ---------------- */
	/* Mark the dock as created before loading the source settings: the load
	 * helpers bail out when g_dock is null (they also run while the dock is
	 * being torn down). Without this the widgets kept their constructor values
	 * (empty folder, 1 s, 16x16) and the next edit wrote those into the source. */
	g_dock = dock;

	g_updating = true;
	reload_scenes();
	g_day_start->setTime(QTime(9, 0));
	g_night_start->setTime(QTime(21, 0));
	load_settings();
	g_updating = false;

	reload_sources(true);

	g_timer = new QTimer(dock);
	QObject::connect(g_timer, &QTimer::timeout, [] { switcher_check(false); });
	g_timer->start(1000);

	if (!obs_frontend_add_dock_by_id("folder-player-dock", T("Dock.Title"), dock)) {
		obs_log(LOG_WARNING, "Failed to add the dock panel");
		forget_widgets();
		delete dock;
		return;
	}

	/* OBS created the dock hidden and floating; restore the state saved on the
	 * previous exit (first run: visible and docked on the right). */
	QMainWindow *main_window = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (main_window)
		g_qdock = main_window->findChild<QDockWidget *>(QStringLiteral("folder-player-dock"));
	if (g_qdock) {
		if (g_dock_floating) {
			g_qdock->setFloating(true);
			if (g_dock_rect_valid) {
				bool offscreen = false;
				QRect rect = clamp_dock_rect(g_dock_rect, &offscreen);
				g_qdock->setGeometry(rect);
				if (offscreen) {
					obs_log(LOG_INFO,
						"Saved dock position (%d,%d %dx%d) was off-screen; clamped to (%d,%d %dx%d)",
						g_dock_rect.x(), g_dock_rect.y(), g_dock_rect.width(),
						g_dock_rect.height(), rect.x(), rect.y(), rect.width(),
						rect.height());
				}
				g_dock_rect = rect;
			}
		} else {
			main_window->addDockWidget(static_cast<Qt::DockWidgetArea>(g_dock_area), g_qdock);
			/* OBS calls setFloating(true) right after creating the dock;
			 * addDockWidget alone does not always undo that while the dock is
			 * hidden, so force the docked state explicitly. */
			g_qdock->setFloating(false);
		}
		g_qdock->setVisible(g_dock_visible);
		obs_log(LOG_INFO, "Dock panel added (visible=%s, floating=%s)",
			g_qdock->isVisible() ? "yes" : "no", g_qdock->isFloating() ? "yes" : "no");
	} else {
		obs_log(LOG_WARNING, "Dock panel added, but its QDockWidget was not found");
	}

#ifdef FP_DOCK_SELFTEST
	QTimer *selftest_start = new QTimer(dock);
	QObject::connect(selftest_start, &QTimer::timeout, [selftest_start]() {
		selftest_start->stop();
		selftest_start->deleteLater();
		dock_selftest();
	});
	selftest_start->start(3000);
#endif
}

/* Called from OBS_FRONTEND_EVENT_EXIT: the widgets still exist here, but will
 * be deleted by the frontend right after. */
void forget_widgets()
{
	if (g_timer) {
		g_timer->stop();
		g_timer = nullptr;
	}
	if (g_flush_timer) {
		g_flush_timer->stop();
		g_flush_timer = nullptr;
	}
	if (g_project_save_timer) {
		g_project_save_timer->stop();
		g_project_save_timer = nullptr;
	}
	g_dock = nullptr;
	g_qdock = nullptr;
	g_src_combo = nullptr;
	g_refresh_btn = nullptr;
	g_folder = nullptr;
	g_browse_btn = nullptr;
	g_duration = nullptr;
	g_order = nullptr;
	g_rescan = nullptr;
	g_width = nullptr;
	g_height = nullptr;
	g_prev_btn = nullptr;
	g_next_btn = nullptr;
	g_pause_btn = nullptr;
	g_rescan_btn = nullptr;
	g_enabled = nullptr;
	g_day_scene = nullptr;
	g_night_scene = nullptr;
	g_day_start = nullptr;
	g_night_start = nullptr;
	g_apply_now = nullptr;
	g_status = nullptr;
}

/* The switcher settings (scene UUIDs and times) belong to one scene
 * collection. Keep them per collection and restore the matching set. */
void handle_collection_changed()
{
	if (!g_dock)
		return;

	if (!g_collection.empty())
		g_switchers[g_collection] = read_switcher_widgets();

	std::string previous = g_collection;
	g_collection = current_collection_name();

	const bool was_updating = g_updating;
	g_updating = true;
	reload_scenes();
	auto it = g_switchers.find(g_collection);
	apply_switcher(it != g_switchers.end() ? it->second : SwitcherSettings());
	g_updating = was_updating;

	g_last_state = 0;
	reload_sources(true);
	request_save();

	obs_log(LOG_INFO, "Scene collection changed: '%s' -> '%s' (switcher settings %s)",
		previous.c_str(), g_collection.c_str(),
		it != g_switchers.end() ? "restored" : "reset");
}

void frontend_event(enum obs_frontend_event event, void *data)
{
	UNUSED_PARAMETER(data);

	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		create_dock();
		break;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
		if (g_dock)
			reload_sources(false);
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		handle_collection_changed();
		break;
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
		/* Fired before OBS clears the scene data: the dock widgets and the
		 * sources are still alive here, which makes it the best moment to
		 * remember the settings. */
		save_settings();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		/* The main window is still visible here, so this is the right moment
		 * to remember whether the dock was shown/docked. */
		save_settings();
		forget_widgets();
		break;
	default:
		break;
	}
}

/* OBS fires this when the project (scene collection) is saved, both from the
 * menu and on exit. Persist the dock settings together with it. */
void on_project_save(obs_data_t *save_data, bool saving, void *private_data)
{
	UNUSED_PARAMETER(save_data);
	UNUSED_PARAMETER(private_data);
	if (saving)
		save_settings();
}

} /* namespace */

extern "C" void fp_dock_init(void)
{
	obs_frontend_add_event_callback(frontend_event, nullptr);
	obs_frontend_add_save_callback(on_project_save, nullptr);
}

extern "C" void fp_dock_shutdown(void)
{
	obs_frontend_remove_save_callback(on_project_save, nullptr);
	obs_frontend_remove_event_callback(frontend_event, nullptr);
}
