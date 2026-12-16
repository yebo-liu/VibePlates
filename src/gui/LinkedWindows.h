/* $Id$ */

/**
 * \file
 * Links the reconstruction time and/or the view (camera centre, orientation, zoom) of
 * running GPlates instances (separate processes).
 *
 * Each instance with a link turned on (Window > Link Time Across Windows / Link View Across
 * Windows) publishes its own changes to a small shared file
 *   <AppDataLocation>/linked-windows/time.json   { "pid", "seq", "time" }
 *   <AppDataLocation>/linked-windows/view.json   { "pid", "seq", "lat", "lon", "zoom",
 *                                                  "orientation": { "axis": [x,y,z], "angle" } }
 * ("orientation" only from a globe view) and watches that folder for the others' changes.
 * Instances without the link on neither write nor watch, so they are unaffected.
 *
 * - No feedback loops: a change received from another window is applied without being
 *   published again (and its delayed echoes are recognised and dropped).
 * - No storms: local changes are published at most every ~100 ms (time) / ~50 ms (view),
 *   always ending with the latest value; received changes are read once per burst.
 * - Turning a link on joins the others: if another running instance has the same link on, the
 *   shared time/view (which all linked windows follow) is adopted; otherwise this window
 *   publishes its own and the others join it.
 * - Instances that quit need no clean-up: files are written atomically, and a file left when no
 *   linked window is running any more is ignored when joining.
 *
 * The link state is per window (not saved) and is reported in the instance registry entry as
 * "link_time" / "link_view".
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

#include <boost/optional.hpp>

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include "maths/Rotation.h"


class QAction;
class QFileSystemWatcher;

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

		explicit
		LinkedWindows(
				GPlatesQtWidgets::ViewportWindow &viewport_window,
				QObject *parent_ = NULL);

		//! Checkable "Link Time Across Windows" action (for the Window menu).
		QAction *
		link_time_action() const
		{
			return d_link_time_action;
		}

		//! Checkable "Link View Across Windows" action (for the Window menu).
		QAction *
		link_view_action() const
		{
			return d_link_view_action;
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

	public Q_SLOTS:

		/**
		 * Turns the time link on or off in every running window (not just this one): the
		 * setting is written to the shared folder, which all windows watch, and is remembered
		 * for windows started later.
		 */
		void
		set_time_linked(
				bool linked);

		//! Turns the view link on or off in every running window (see @a set_time_linked).
		void
		set_view_linked(
				bool linked);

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

		//! Turns the time link on/off in this window only (eg, when another window changed it).
		void
		apply_time_link(
				bool linked);

		//! Turns the view link on/off in this window only.
		void
		apply_view_link(
				bool linked);

		//! Writes this window's link settings to the shared file (for all other windows).
		void
		write_links();

		//! Applies the shared link settings (if any) to this window - at startup.
		void
		read_initial_links();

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

		QAction *d_link_time_action;
		QAction *d_link_view_action;

		bool d_time_linked;
		bool d_view_linked;

		//! Empty if the shared folder could not be determined.
		QString d_shared_dir;
		//! Watches the shared folder (always, so link settings changed in another window arrive).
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
