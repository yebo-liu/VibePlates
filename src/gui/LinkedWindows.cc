/* $Id$ */

/**
 * \file
 * $Revision$
 * $Date$
 *
 * Copyright (C) 2026 Curtin University
 *
 * This file is part of GPlates.
 *
 * GPlates is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License, version 2, as published by
 * the Free Software Foundation.
 *
 * GPlates is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include <algorithm>
#include <cmath>

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMenu>
#include <QSaveFile>
#include <QStandardPaths>

#include "LinkedWindows.h"

#include "AnimationController.h"
#include "Globe.h"
#include "InstanceRegistry.h"
#include "MapTransform.h"
#include "SimpleGlobeOrientation.h"
#include "ViewportProjection.h"
#include "ViewportZoom.h"

#include "app-logic/ApplicationState.h"

#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/UnitQuaternion3D.h"
#include "maths/Vector3D.h"

#include "presentation/ViewState.h"

#include "qt-widgets/GlobeCanvas.h"
#include "qt-widgets/ReconstructionViewWidget.h"
#include "qt-widgets/SceneView.h"
#include "qt-widgets/ViewportWindow.h"


namespace
{
	const char *SHARED_SUBDIR = "linked-windows";
	const char *TIME_CHANNEL = "time";
	const char *VIEW_CHANNEL = "view";
	//! The link settings themselves (shared by all windows, remembered for windows started later).
	const char *LINKS_CHANNEL = "links";
	const char *LINK_TIME_REGISTRY_KEY = "link_time";
	const char *LINK_VIEW_REGISTRY_KEY = "link_view";

	//! Publish local changes at most this often (the first change at once, the last one always).
	const int PUBLISH_TIME_INTERVAL_MS = 100;
	const int PUBLISH_VIEW_INTERVAL_MS = 50;

	//! Gather the several folder notifications of one atomic write into one read.
	const int READ_DELAY_MS = 10;


	QString
	stamp_of(
			const QJsonObject &state)
	{
		return QString("%1:%2")
				.arg(static_cast<qint64>(state.value("pid").toDouble(-1)))
				.arg(static_cast<qint64>(state.value("seq").toDouble(-1)));
	}


	bool
	is_from_this_process(
			const QJsonObject &state)
	{
		return static_cast<qint64>(state.value("pid").toDouble(-1)) == QCoreApplication::applicationPid();
	}
}


GPlatesGui::LinkedWindows::LinkedWindows(
		GPlatesQtWidgets::ViewportWindow &viewport_window,
		QObject *parent_) :
	QObject(parent_),
	d_viewport_window(viewport_window),
	d_link_time_menu(new QMenu(tr("Link &Time"), &viewport_window)),
	d_link_view_menu(new QMenu(tr("Link &View"), &viewport_window)),
	d_time_linked(false),
	d_view_linked(false),
	d_watcher(NULL),
	d_applying_remote_change(false),
	d_seq(0),
	d_time_publish_pending(false),
	d_view_publish_pending(false)
{
	const QString base_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	if (!base_dir.isEmpty())
	{
		d_shared_dir = base_dir + QDir::separator() + SHARED_SUBDIR;
	}

	d_link_time_menu->setObjectName("menu_Link_Time");
	d_link_view_menu->setObjectName("menu_Link_View");
	d_link_time_menu->menuAction()->setStatusTip(tr(
			"Keep the reconstruction time the same in all windows, or in the windows you tick"));
	d_link_view_menu->menuAction()->setStatusTip(tr(
			"Keep the view (centre and zoom) the same in all windows, or in the windows you tick"));
	d_link_time_menu->setEnabled(!d_shared_dir.isEmpty());
	d_link_view_menu->setEnabled(!d_shared_dir.isEmpty());
	QObject::connect(d_link_time_menu, &QMenu::aboutToShow, this, [this]() { populate_menu(TIME); });
	QObject::connect(d_link_view_menu, &QMenu::aboutToShow, this, [this]() { populate_menu(VIEW); });
	refresh_menus();

	d_publish_time_timer.setSingleShot(true);
	d_publish_time_timer.setInterval(PUBLISH_TIME_INTERVAL_MS);
	QObject::connect(&d_publish_time_timer, &QTimer::timeout, this, &LinkedWindows::handle_publish_time_timeout);
	d_publish_view_timer.setSingleShot(true);
	d_publish_view_timer.setInterval(PUBLISH_VIEW_INTERVAL_MS);
	QObject::connect(&d_publish_view_timer, &QTimer::timeout, this, &LinkedWindows::handle_publish_view_timeout);
	d_read_timer.setSingleShot(true);
	d_read_timer.setInterval(READ_DELAY_MS);
	QObject::connect(&d_read_timer, &QTimer::timeout, this, &LinkedWindows::read_shared_state);

	// Local changes.
	GPlatesPresentation::ViewState &view_state = d_viewport_window.get_view_state();
	QObject::connect(
			&d_viewport_window.get_application_state(),
			&GPlatesAppLogic::ApplicationState::reconstruction_time_changed,
			this,
			[this]() { handle_local_time_changed(); });
	QObject::connect(
			&d_viewport_window.reconstruction_view_widget().globe_canvas().globe().orientation(),
			&GPlatesGui::SimpleGlobeOrientation::orientation_changed,
			this,
			&LinkedWindows::handle_local_view_changed);
	QObject::connect(
			&view_state.get_map_transform(),
			&GPlatesGui::MapTransform::transform_changed,
			this,
			[this]() { handle_local_view_changed(); });
	QObject::connect(
			&view_state.get_viewport_zoom(),
			&GPlatesGui::ViewportZoom::zoom_changed,
			this,
			&LinkedWindows::handle_local_view_changed);
	QObject::connect(
			&view_state.get_viewport_projection(),
			&GPlatesGui::ViewportProjection::projection_type_changed,
			this,
			[this]() { handle_local_view_changed(); });

	// Tell other tools (and windows) that this window's links are off. Written with the
	// next registry update (eg, when the agent channel records its state).
	GPlatesGui::InstanceRegistry::set_self_entry_field(LINK_TIME_REGISTRY_KEY, false, false/*write*/);
	GPlatesGui::InstanceRegistry::set_self_entry_field(LINK_VIEW_REGISTRY_KEY, false, false/*write*/);

	// Watch the shared folder all the time: a link turned on or off in any window applies to
	// every window.
	if (!d_shared_dir.isEmpty())
	{
		QDir().mkpath(d_shared_dir);
		d_watcher = new QFileSystemWatcher(this);
		d_watcher->addPath(d_shared_dir);
		QObject::connect(
				d_watcher,
				&QFileSystemWatcher::directoryChanged,
				this,
				[this]()
				{
					if (!d_read_timer.isActive())
					{
						d_read_timer.start();
					}
				});

		// Join the links that are on (once the main window is fully constructed).
		QTimer::singleShot(0, this, [this]() { read_links(true/*initial*/); });
	}
}


QString
GPlatesGui::LinkedWindows::mode_name(
		Mode mode)
{
	switch (mode)
	{
	case ALL:
		return "all";
	case SELECTED:
		return "selected";
	case OFF:
	default:
		break;
	}
	return "off";
}


boost::optional<GPlatesGui::LinkedWindows::Mode>
GPlatesGui::LinkedWindows::mode_from_name(
		const QString &name)
{
	for (const Mode mode : { OFF, ALL, SELECTED })
	{
		if (name == mode_name(mode))
		{
			return mode;
		}
	}
	return boost::none;
}


bool
GPlatesGui::LinkedWindows::is_member(
		const Setting &setting,
		qint64 pid)
{
	switch (setting.mode)
	{
	case ALL:
		return true;
	case SELECTED:
		return setting.members.count(pid) != 0;
	case OFF:
	default:
		break;
	}
	return false;
}


QJsonValue
GPlatesGui::LinkedWindows::setting_to_json(
		const Setting &setting)
{
	QJsonObject json;
	json["mode"] = mode_name(setting.mode);
	QJsonArray members;
	if (setting.mode == SELECTED)
	{
		for (const qint64 pid : setting.members)
		{
			members.append(static_cast<double>(pid));
		}
	}
	json["members"] = members;
	return json;
}


GPlatesGui::LinkedWindows::Setting
GPlatesGui::LinkedWindows::setting_from_json(
		const QJsonValue &json)
{
	Setting setting;

	// Before windows could be chosen, a link was a plain on/off for all windows.
	if (json.isBool())
	{
		setting.mode = json.toBool() ? ALL : OFF;
		return setting;
	}

	const QJsonObject object = json.toObject();
	const boost::optional<Mode> mode = mode_from_name(object.value("mode").toString());
	if (!mode)
	{
		return setting; // Off.
	}
	setting.mode = mode.get();
	if (setting.mode == SELECTED)
	{
		for (const QJsonValue member : object.value("members").toArray())
		{
			const qint64 pid = static_cast<qint64>(member.toDouble(-1));
			if (pid > 0)
			{
				setting.members.insert(pid);
			}
		}
		if (setting.members.empty())
		{
			setting.mode = OFF;
		}
	}
	return setting;
}


void
GPlatesGui::LinkedWindows::set_setting(
		Channel channel,
		Setting setting)
{
	if (setting.mode == SELECTED)
	{
		// Keep only windows that are running.
		std::set<qint64> running;
		for (const GPlatesGui::InstanceRegistry::InstanceInfo &instance :
			GPlatesGui::InstanceRegistry::list_running_instances())
		{
			running.insert(instance.pid);
		}
		running.insert(QCoreApplication::applicationPid());
		std::set<qint64> members;
		for (const qint64 pid : setting.members)
		{
			if (running.count(pid))
			{
				members.insert(pid);
			}
		}
		setting.members = members;
		if (setting.members.empty())
		{
			setting.mode = OFF;
		}
	}
	else
	{
		setting.members.clear();
	}

	(channel == TIME ? d_time_setting : d_view_setting) = setting;

	// Applied here before it is written, so a window that joins because of the file finds this
	// window's time/view already shared (when this window is linked).
	apply_settings();
	write_links();
}


void
GPlatesGui::LinkedWindows::toggle_window(
		Channel channel,
		qint64 pid)
{
	Setting setting = get_setting(channel);
	if (setting.mode != SELECTED)
	{
		// Start from the windows that are linked now (all running windows, or none).
		setting.members.clear();
		if (setting.mode == ALL)
		{
			for (const GPlatesGui::InstanceRegistry::InstanceInfo &instance :
				GPlatesGui::InstanceRegistry::list_running_instances())
			{
				setting.members.insert(instance.pid);
			}
		}
		setting.mode = SELECTED;
	}

	if (setting.members.count(pid))
	{
		setting.members.erase(pid);
	}
	else
	{
		setting.members.insert(pid);
	}

	set_setting(channel, setting);
}


void
GPlatesGui::LinkedWindows::apply_settings()
{
	const qint64 self = QCoreApplication::applicationPid();
	apply_time_link(is_member(d_time_setting, self));
	apply_view_link(is_member(d_view_setting, self));
}


void
GPlatesGui::LinkedWindows::write_links()
{
	QJsonObject state;
	state["time"] = setting_to_json(d_time_setting);
	state["view"] = setting_to_json(d_view_setting);
	write_state(LINKS_CHANNEL, state);
}


void
GPlatesGui::LinkedWindows::read_links(
		bool initial)
{
	const boost::optional<QJsonObject> links = read_state(LINKS_CHANNEL);
	if (!links)
	{
		return;
	}

	// Links start off: a setting left from windows that have all closed is not applied to the
	// first window started afterwards (it is cleared instead). Windows started while others are
	// running join what those use (that is what "All Windows ... also windows opened later" means).
	if (initial)
	{
		const qint64 self = QCoreApplication::applicationPid();
		bool others_running = false;
		for (const GPlatesGui::InstanceRegistry::InstanceInfo &instance :
				GPlatesGui::InstanceRegistry::list_running_instances())
		{
			if (instance.pid != self)
			{
				others_running = true;
				break;
			}
		}
		if (!others_running)
		{
			d_last_read_links_stamp = stamp_of(links.get());
			const Setting time_setting = setting_from_json(links->value("time"));
			const Setting view_setting = setting_from_json(links->value("view"));
			if (time_setting.mode != OFF || view_setting.mode != OFF)
			{
				d_time_setting = Setting();
				d_view_setting = Setting();
				write_links();
			}
			return;
		}
	}

	if (!initial && stamp_of(links.get()) == d_last_read_links_stamp)
	{
		return; // Already applied.
	}
	d_last_read_links_stamp = stamp_of(links.get());
	if (!initial && is_from_this_process(links.get()))
	{
		return; // Written (and applied) here.
	}

	d_time_setting = setting_from_json(links->value("time"));
	d_view_setting = setting_from_json(links->value("view"));
	apply_settings();
}


void
GPlatesGui::LinkedWindows::refresh_menus()
{
	populate_menu(TIME);
	populate_menu(VIEW);
}


void
GPlatesGui::LinkedWindows::populate_menu(
		Channel channel)
{
	QMenu *menu = (channel == TIME) ? d_link_time_menu : d_link_view_menu;
	const Setting &setting = get_setting(channel);

	// Rebuilt each time it is shown: the running windows change.
	menu->clear();

	// The command palette leaves out actions with this property: there, a check mark already says
	// what is on, so "Off" and the "Only the Ticked Windows:" heading would only be noise.
	const char *const PALETTE_HIDDEN_PROPERTY = "vibeplates_palette_hidden";

	QAction *off_action = menu->addAction(tr("Off"));
	off_action->setCheckable(true);
	off_action->setChecked(setting.mode == OFF);
	off_action->setProperty(PALETTE_HIDDEN_PROPERTY, true);
	QObject::connect(off_action, &QAction::triggered, this,
			[this, channel]() { set_setting(channel, Setting()); });

	// A check box: choosing it while it is on turns the link off (so the palette can do that too).
	QAction *all_action = menu->addAction(tr("All Windows"));
	all_action->setCheckable(true);
	all_action->setChecked(setting.mode == ALL);
	all_action->setStatusTip(tr("Link every window, including windows opened later"));
	QObject::connect(all_action, &QAction::triggered, this,
			[this, channel]()
			{
				Setting new_setting;
				if (get_setting(channel).mode != ALL)
				{
					new_setting.mode = ALL;
				}
				set_setting(channel, new_setting);
			});

	menu->addSeparator();
	QAction *label_action = menu->addAction(tr("Only the Ticked Windows:"));
	label_action->setEnabled(false);
	label_action->setProperty(PALETTE_HIDDEN_PROPERTY, true);

	const qint64 self = QCoreApplication::applicationPid();
	const std::vector<GPlatesGui::InstanceRegistry::InstanceInfo> instances =
			GPlatesGui::InstanceRegistry::list_running_instances();
	for (std::size_t i = 0; i < instances.size(); ++i)
	{
		const GPlatesGui::InstanceRegistry::InstanceInfo &instance = instances[i];

		QString name = instance.project_path
				? QFileInfo(instance.project_path.get()).completeBaseName()
				: tr("no project");
		QString text = QString("[%1/%2]  %3").arg(i + 1).arg(instances.size()).arg(name);
		if (instance.pid == self)
		{
			text += tr("  (this window)");
		}

		QAction *window_action = menu->addAction(text);
		window_action->setCheckable(true);
		window_action->setChecked(is_member(setting, instance.pid));
		const qint64 pid = instance.pid;
		QObject::connect(window_action, &QAction::triggered, this,
				[this, channel, pid]() { toggle_window(channel, pid); });
	}
}


void
GPlatesGui::LinkedWindows::apply_time_link(
		bool linked)
{
	if (linked && d_shared_dir.isEmpty())
	{
		linked = false; // Nowhere to share the time.
	}
	if (linked == d_time_linked)
	{
		return;
	}

	d_time_linked = linked;
	GPlatesGui::InstanceRegistry::set_self_entry_field(LINK_TIME_REGISTRY_KEY, linked);

	if (linked)
	{
		// Join the windows already linked, or lead with our own time.
		if (!join(TIME_CHANNEL, LINK_TIME_REGISTRY_KEY))
		{
			publish_time();
		}
	}
	else
	{
		d_publish_time_timer.stop();
		d_time_publish_pending = false;
		d_last_received_time = boost::none;
	}
}


void
GPlatesGui::LinkedWindows::apply_view_link(
		bool linked)
{
	if (linked && d_shared_dir.isEmpty())
	{
		linked = false; // Nowhere to share the view.
	}
	if (linked == d_view_linked)
	{
		return;
	}

	d_view_linked = linked;
	GPlatesGui::InstanceRegistry::set_self_entry_field(LINK_VIEW_REGISTRY_KEY, linked);

	if (linked)
	{
		if (!join(VIEW_CHANNEL, LINK_VIEW_REGISTRY_KEY))
		{
			publish_view();
		}
	}
	else
	{
		d_publish_view_timer.stop();
		d_view_publish_pending = false;
		d_last_received_view = boost::none;
	}
}


void
GPlatesGui::LinkedWindows::handle_local_time_changed()
{
	if (!d_time_linked || d_applying_remote_change)
	{
		return;
	}

	const double time = d_viewport_window.get_application_state().get_current_reconstruction_time();
	if (d_last_received_time)
	{
		if (GPlatesMaths::are_geo_times_approximately_equal(d_last_received_time.get(), time))
		{
			return; // A delayed echo of the change we received - don't send it back.
		}
		d_last_received_time = boost::none;
	}

	if (d_publish_time_timer.isActive())
	{
		d_time_publish_pending = true; // Sent when the interval ends.
		return;
	}
	publish_time();
	d_publish_time_timer.start();
}


void
GPlatesGui::LinkedWindows::handle_publish_time_timeout()
{
	if (d_time_publish_pending)
	{
		d_time_publish_pending = false;
		publish_time();
		d_publish_time_timer.start();
	}
}


void
GPlatesGui::LinkedWindows::handle_local_view_changed()
{
	if (!d_view_linked || d_applying_remote_change)
	{
		return;
	}

	if (d_last_received_view)
	{
		if (are_views_equal(d_last_received_view.get(), get_view_snapshot()))
		{
			return; // A delayed echo of the change we received - don't send it back.
		}
		d_last_received_view = boost::none;
	}

	if (d_publish_view_timer.isActive())
	{
		d_view_publish_pending = true; // Sent when the interval ends.
		return;
	}
	publish_view();
	d_publish_view_timer.start();
}


void
GPlatesGui::LinkedWindows::handle_publish_view_timeout()
{
	if (d_view_publish_pending)
	{
		d_view_publish_pending = false;
		publish_view();
		d_publish_view_timer.start();
	}
}


void
GPlatesGui::LinkedWindows::publish_time()
{
	if (!d_time_linked)
	{
		return;
	}

	const double time = d_viewport_window.get_application_state().get_current_reconstruction_time();
	if (d_last_received_time &&
		GPlatesMaths::are_geo_times_approximately_equal(d_last_received_time.get(), time))
	{
		return; // Another window's time arrived meanwhile - it is already shared.
	}

	QJsonObject state;
	state["time"] = time;
	write_state(TIME_CHANNEL, state);
}


void
GPlatesGui::LinkedWindows::publish_view()
{
	if (!d_view_linked)
	{
		return;
	}

	const ViewSnapshot view = get_view_snapshot();
	if (!view.orientation && !(view.lat && view.lon))
	{
		return; // Map centre is off the map - nothing to share.
	}
	if (d_last_received_view && are_views_equal(d_last_received_view.get(), view))
	{
		return; // Another window's view arrived meanwhile - it is already shared.
	}

	QJsonObject state;
	state["zoom"] = view.zoom;
	if (view.lat && view.lon)
	{
		state["lat"] = view.lat.get();
		state["lon"] = view.lon.get();
	}
	if (view.orientation)
	{
		const GPlatesMaths::UnitVector3D &axis = view.orientation->axis();
		QJsonObject orientation;
		orientation["axis"] = QJsonArray() << axis.x().dval() << axis.y().dval() << axis.z().dval();
		orientation["angle"] = view.orientation->angle().dval();
		state["orientation"] = orientation;
	}
	write_state(VIEW_CHANNEL, state);
}


void
GPlatesGui::LinkedWindows::read_shared_state()
{
	// Links changed in another window.
	read_links(false/*initial*/);

	if (d_time_linked)
	{
		const boost::optional<QJsonObject> state = read_state(TIME_CHANNEL);
		if (state && stamp_of(state.get()) != d_last_read_time_stamp)
		{
			d_last_read_time_stamp = stamp_of(state.get());
			if (!is_from_this_process(state.get()))
			{
				apply_time(state.get());
			}
		}
	}

	if (d_view_linked)
	{
		const boost::optional<QJsonObject> state = read_state(VIEW_CHANNEL);
		if (state && stamp_of(state.get()) != d_last_read_view_stamp)
		{
			d_last_read_view_stamp = stamp_of(state.get());
			if (!is_from_this_process(state.get()))
			{
				apply_view(state.get());
			}
		}
	}
}


bool
GPlatesGui::LinkedWindows::join(
		const QString &channel,
		const QString &registry_key)
{
	const boost::optional<QJsonObject> state = read_state(channel);
	if (!state)
	{
		return false;
	}

	// Whatever happens, this state has now been seen.
	if (channel == TIME_CHANNEL)
	{
		d_last_read_time_stamp = stamp_of(state.get());
	}
	else
	{
		d_last_read_view_stamp = stamp_of(state.get());
	}

	if (is_from_this_process(state.get()))
	{
		return false;
	}

	// Every linked window follows the shared file, so it holds the group's current time/view as
	// long as some other running window still has the link on (even if the window that wrote it
	// has quit since). Otherwise it is stale and this window leads instead.
	bool another_window_is_linked = false;
	for (const GPlatesGui::InstanceRegistry::InstanceInfo &instance :
		GPlatesGui::InstanceRegistry::list_running_instances())
	{
		if (instance.pid == QCoreApplication::applicationPid())
		{
			continue;
		}
		const boost::optional<QJsonObject> entry = GPlatesGui::InstanceRegistry::read_entry(instance.pid);
		if (entry && entry->value(registry_key).toBool(false))
		{
			another_window_is_linked = true;
			break;
		}
	}
	if (!another_window_is_linked)
	{
		return false;
	}

	if (channel == TIME_CHANNEL)
	{
		apply_time(state.get());
	}
	else
	{
		apply_view(state.get());
	}
	return true;
}


void
GPlatesGui::LinkedWindows::apply_time(
		const QJsonObject &state)
{
	const double time = state.value("time").toDouble(-1);
	if (!GPlatesGui::AnimationController::is_valid_reconstruction_time(time))
	{
		return;
	}

	d_applying_remote_change = true;
	d_viewport_window.get_view_state().get_animation_controller().set_view_time(time);
	d_applying_remote_change = false;

	d_last_received_time = d_viewport_window.get_application_state().get_current_reconstruction_time();
}


void
GPlatesGui::LinkedWindows::apply_view(
		const QJsonObject &state)
{
	GPlatesPresentation::ViewState &view_state = d_viewport_window.get_view_state();
	GPlatesQtWidgets::ReconstructionViewWidget &reconstruction_view_widget =
			d_viewport_window.reconstruction_view_widget();

	boost::optional<GPlatesMaths::LatLonPoint> centre;
	if (state.value("lat").isDouble() && state.value("lon").isDouble())
	{
		const double lat = state.value("lat").toDouble();
		const double lon = state.value("lon").toDouble();
		if (GPlatesMaths::LatLonPoint::is_valid_latitude(lat) &&
			GPlatesMaths::LatLonPoint::is_valid_longitude(lon))
		{
			centre = GPlatesMaths::LatLonPoint(lat, lon);
		}
	}

	boost::optional<GPlatesMaths::Rotation> orientation;
	const QJsonObject orientation_json = state.value("orientation").toObject();
	const QJsonArray axis_json = orientation_json.value("axis").toArray();
	if (axis_json.size() == 3 && orientation_json.value("angle").isDouble())
	{
		const GPlatesMaths::Vector3D axis(axis_json[0].toDouble(), axis_json[1].toDouble(), axis_json[2].toDouble());
		const double angle = orientation_json.value("angle").toDouble();
		orientation = (axis.magSqrd().dval() > 1e-24)
				? GPlatesMaths::Rotation::create(axis.get_normalisation(), angle)
				: GPlatesMaths::Rotation::create_identity_rotation();
	}

	d_applying_remote_change = true;

	const double zoom = state.value("zoom").toDouble(-1);
	if (zoom >= GPlatesGui::ViewportZoom::s_min_zoom_percent &&
		zoom <= GPlatesGui::ViewportZoom::s_max_zoom_percent &&
		std::fabs(zoom - view_state.get_viewport_zoom().zoom_percent()) > 1e-9 * zoom)
	{
		view_state.get_viewport_zoom().set_zoom_percent(zoom);
	}

	// Globe to globe: copy the orientation exactly (it includes any rotation about the view
	// direction). Otherwise centre on the same position.
	if (reconstruction_view_widget.globe_is_active() && orientation)
	{
		reconstruction_view_widget.globe_canvas().set_orientation(orientation.get());
	}
	else if (centre)
	{
		reconstruction_view_widget.active_view().set_camera_viewpoint(centre.get());
	}

	d_applying_remote_change = false;

	d_last_received_view = get_view_snapshot();
}


GPlatesGui::LinkedWindows::ViewSnapshot
GPlatesGui::LinkedWindows::get_view_snapshot() const
{
	GPlatesQtWidgets::ReconstructionViewWidget &reconstruction_view_widget =
			d_viewport_window.reconstruction_view_widget();

	ViewSnapshot view;
	view.zoom = d_viewport_window.get_view_state().get_viewport_zoom().zoom_percent();

	const boost::optional<GPlatesMaths::LatLonPoint> centre = reconstruction_view_widget.camera_llp();
	if (centre)
	{
		view.lat = centre->latitude();
		view.lon = centre->longitude();
	}

	if (reconstruction_view_widget.globe_is_active())
	{
		view.orientation = reconstruction_view_widget.globe_canvas().orientation();
	}

	return view;
}


bool
GPlatesGui::LinkedWindows::are_views_equal(
		const ViewSnapshot &a,
		const ViewSnapshot &b)
{
	if (std::fabs(a.zoom - b.zoom) > 1e-9 * std::max(1.0, a.zoom))
	{
		return false;
	}

	if (bool(a.orientation) != bool(b.orientation))
	{
		return false;
	}
	if (a.orientation &&
		std::fabs(GPlatesMaths::dot(a.orientation->quat(), b.orientation->quat()).dval()) < 1 - 1e-12)
	{
		return false;
	}

	if (bool(a.lat) != bool(b.lat))
	{
		return false;
	}
	if (a.lat &&
		(std::fabs(a.lat.get() - b.lat.get()) > 1e-7 || std::fabs(a.lon.get() - b.lon.get()) > 1e-7))
	{
		return false;
	}

	return true;
}


void
GPlatesGui::LinkedWindows::write_state(
		const QString &channel,
		QJsonObject state)
{
	if (d_shared_dir.isEmpty())
	{
		return;
	}

	state["pid"] = static_cast<double>(QCoreApplication::applicationPid());
	state["seq"] = static_cast<double>(++d_seq);

	// QSaveFile writes a temporary file and renames it, so readers never see a partial file
	// (and the rename is what wakes the other windows' folder watchers).
	QDir().mkpath(d_shared_dir);
	QSaveFile file(d_shared_dir + QDir::separator() + channel + ".json");
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		return;
	}
	file.write(QJsonDocument(state).toJson(QJsonDocument::Compact));
	file.commit();
}


boost::optional<QJsonObject>
GPlatesGui::LinkedWindows::read_state(
		const QString &channel) const
{
	if (d_shared_dir.isEmpty())
	{
		return boost::none;
	}

	QFile file(d_shared_dir + QDir::separator() + channel + ".json");
	if (!file.open(QIODevice::ReadOnly))
	{
		return boost::none;
	}
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
	if (!document.isObject())
	{
		return boost::none;
	}
	return document.object();
}
