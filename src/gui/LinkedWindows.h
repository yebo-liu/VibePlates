/* $Id$ */

/**
 * \file
 * Links the reconstruction time and/or the view (camera centre, orientation, zoom) of
 * running VibePlates instances (separate processes).
 *
 * Window > Link Time / Link View (submenus) choose, for each of the two, which windows are
 * linked: Off, All Windows (also windows started later), or only the ticked windows. The choice is
 * shared by every window:
 *   <AppDataLocation>/linked-windows/links.json  { "pid", "seq",
 *       "time": { "mode": "off"|"all"|"selected", "members": [pid, ...] }, "view": { ... } }
 * written by the window where it was changed and watched by all of them (and read at startup).
 * Each linked window publishes its own changes to a small shared file
 *   <AppDataLocation>/linked-windows/time.json   { "pid", "seq", "time" }
 *   <AppDataLocation>/linked-windows/view.json   { "pid", "seq", "lat", "lon", "zoom",
 *                                                  "orientation": { "axis": [x,y,z], "angle" } }
 * ("orientation" only from a globe view), and follows the others' changes. Windows that are not
 * linked ignore those files.
 *
 * - No feedback loops: a change received from another window is applied without being
 *   published again (and its delayed echoes are recognised and dropped).
 * - No storms: local changes are published at once, then at most every ~100 ms (time) / ~50 ms
 *   (view), always ending with the latest value; received changes are read once per burst.
 * - Joining: a window that becomes linked adopts the shared time/view if another running window
 *   has the same link on; otherwise it publishes its own and the others join it.
 * - Instances that quit need no clean-up: files are written atomically, a file left when no
 *   linked window is running any more is ignored when joining, and members that are no longer
 *   running are dropped when the choice is next written.
 *
 * Whether this window is linked is reported in the instance registry entry as "link_time" /
 * "link_view".
 *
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

#ifndef GPLATES_GUI_LINKEDWINDOWS_H
#define GPLATES_GUI_LINKEDWINDOWS_H

#include <set>
#include <boost/optional.hpp>

#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>
#include <QTimer>

#include "maths/Rotation.h"


class QFileSystemWatcher;
class QMenu;

namespace GPlatesQtWidgets
{
	class ViewportWindow;
}

namespace GPlatesGui
{
	class LinkedWindows :
			public QObject
	{
		Q_OBJECT

	public:

		//! What can be linked.
		enum Channel
		{
			TIME,
			VIEW
		};

		//! Which windows a channel links.
		enum Mode
		{
			OFF,
			ALL,      //!< Every running window, and windows started later.
			SELECTED  //!< Only the member windows.
		};

		struct Setting
		{
			Setting() :
				mode(OFF)
			{  }

			Mode mode;
			std::set<qint64> members; //!< PIDs (SELECTED only).
		};


		explicit
		LinkedWindows(
				GPlatesQtWidgets::ViewportWindow &viewport_window,
				QObject *parent_ = NULL);

		//! The Window > Link Time submenu (Off, All Windows, one item per running window).
		QMenu *
		link_time_menu() const
		{
			return d_link_time_menu;
		}

		//! The Window > Link View submenu.
		QMenu *
		link_view_menu() const
		{
			return d_link_view_menu;
		}

		//! Rebuilds both submenus from the running windows (they are also rebuilt when shown).
		void
		refresh_menus();

		//! Whether this window is linked (follows and publishes) for the channel.
		bool
		is_linked(
				Channel channel) const
		{
			return channel == TIME ? d_time_linked : d_view_linked;
		}

		bool
		is_time_linked() const
		{
			return d_time_linked;
		}

		bool
		is_view_linked() const
		{
			return d_view_linked;
		}

		//! The channel's setting (shared by all windows).
		const Setting &
		get_setting(
				Channel channel) const
		{
			return channel == TIME ? d_time_setting : d_view_setting;
		}

		/**
		 * Changes the channel's setting for every window: applied here, then written to the
		 * shared folder for the others. Members that are not running are dropped; SELECTED with
		 * no members is OFF.
		 */
		void
		set_setting(
				Channel channel,
				Setting setting);

		//! Ticks/unticks a window in the channel's selection (from ALL: all running windows but it).
		void
		toggle_window(
				Channel channel,
				qint64 pid);

		static
		QString
		mode_name(
				Mode mode);

		static
		boost::optional<Mode>
		mode_from_name(
				const QString &name);

	private Q_SLOTS:

		void
		handle_local_time_changed();

		void
		handle_local_view_changed();

		void
		handle_publish_time_timeout();

		void
		handle_publish_view_timeout();

		void
		read_shared_state();

	private:

		//! A snapshot of the active view (globe or map).
		struct ViewSnapshot
		{
			boost::optional<double> lat, lon;
			double zoom;
			boost::optional<GPlatesMaths::Rotation> orientation; // Globe view only.
		};

		ViewSnapshot
		get_view_snapshot() const;

		static
		bool
		are_views_equal(
				const ViewSnapshot &a,
				const ViewSnapshot &b);

		static
		bool
		is_member(
				const Setting &setting,
				qint64 pid);

		static
		QJsonValue
		setting_to_json(
				const Setting &setting);

		static
		Setting
		setting_from_json(
				const QJsonValue &json);

		void
		populate_menu(
				Channel channel);

		//! Links/unlinks this window according to the current settings.
		void
		apply_settings();

		//! Turns the time link on/off in this window only.
		void
		apply_time_link(
				bool linked);

		//! Turns the view link on/off in this window only.
		void
		apply_view_link(
				bool linked);

		//! Writes the settings to the shared file (for all other windows).
		void
		write_links();

		//! Reads the shared settings (if any) and applies them to this window.
		void
		read_links(
				bool initial);

		void
		publish_time();

		void
		publish_view();

		void
		apply_time(
				const QJsonObject &state);

		void
		apply_view(
				const QJsonObject &state);

		void
		write_state(
				const QString &channel,
				QJsonObject state);

		boost::optional<QJsonObject>
		read_state(
				const QString &channel) const;

		bool
		join(
				const QString &channel,
				const QString &registry_key);


		GPlatesQtWidgets::ViewportWindow &d_viewport_window;

		QMenu *d_link_time_menu;
		QMenu *d_link_view_menu;

		//! The shared settings, as last read or written.
		Setting d_time_setting;
		Setting d_view_setting;

		//! Whether this window is linked (from the settings).
		bool d_time_linked;
		bool d_view_linked;

		//! Empty if the shared folder could not be determined.
		QString d_shared_dir;
		//! Watches the shared folder (always, so settings changed in another window arrive).
		QFileSystemWatcher *d_watcher;

		//! True while applying a change received from another window (so it is not re-published).
		bool d_applying_remote_change;

		//! The time/view as it was right after applying the last received change (echo detection).
		boost::optional<double> d_last_received_time;
		boost::optional<ViewSnapshot> d_last_received_view;

		//! The last (pid, seq) read from each shared file, so each change is applied once.
		QString d_last_read_time_stamp;
		QString d_last_read_view_stamp;
		QString d_last_read_links_stamp;

		//! Per-process counter put in every published state.
		qint64 d_seq;

		//! Publishing is throttled: the first change is sent at once, later ones at most once per
		//! interval (while the timer runs), and the last one is always sent when it expires.
		QTimer d_publish_time_timer;
		QTimer d_publish_view_timer;
		bool d_time_publish_pending;
		bool d_view_publish_pending;
		QTimer d_read_timer;
	};
}

#endif // GPLATES_GUI_LINKEDWINDOWS_H
