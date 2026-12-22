/**
 * \file
 * Shows the user what an AI agent is doing in this window, and who is in control.
 *
 * Modelled on agent browsers: while an agent works, a bar at the top of the window says what
 * it is doing ("Agent: adding the Peru trench to Nazca") with Stop and Take Over buttons, and an
 * agent cursor with the same caption marks the place on the globe or map. Control is either the
 * agent's or the user's:
 *  - the agent "hands off" when it needs the user to do something (the bar shows its message and
 *    a Hand Back button), and waits;
 *  - the user can take over (or stop the agent) at any time; editing commands from the agent are
 *    then refused until the user hands control back.
 * Commands that only look (snapshot, info, screenshots) work in either state.
 *
 * Agent commands: "say" {text, lat?, lon?}, "hand_off" {message}, "control" (report),
 * "agent_done" (clears the bar and cursor).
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

#ifndef GPLATES_QTWIDGETS_AGENTPRESENCE_H
#define GPLATES_QTWIDGETS_AGENTPRESENCE_H

#include <boost/optional.hpp>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include "maths/LatLonPoint.h"

#include "view-operations/RenderedGeometryCollection.h"


class QLabel;
class QPushButton;
class QToolBar;

namespace GPlatesQtWidgets
{
	class ViewportWindow;

	class AgentPresence :
			public QObject
	{
		Q_OBJECT

	public:

		enum Control
		{
			AGENT,
			USER
		};

		/**
		 * Creates the presence for @a viewport_window and registers its agent commands.
		 */
		static
		AgentPresence *
		install(
				ViewportWindow &viewport_window);

		//! The presence of the (one) main window, if installed.
		static
		AgentPresence *
		instance();

		Control
		get_control() const
		{
			return d_control;
		}

		/**
		 * Fills @a result with an error and returns false if the user has control (so an
		 * editing command must not run); otherwise returns true.
		 */
		bool
		check_agent_has_control(
				QJsonObject &result) const;

		/**
		 * Shows @a caption in the agent bar, and the agent cursor at @a position (if given).
		 */
		void
		say(
				const QString &caption,
				const boost::optional<GPlatesMaths::LatLonPoint> &position = boost::none);

		//! Gives control to the user with @a message (what the agent needs them to do).
		void
		hand_off(
				const QString &message);

		//! Hides the bar and the cursor (the agent has finished).
		void
		done();

	private Q_SLOTS:

		void
		handle_stop();

		void
		handle_take_over();

		void
		handle_hand_back();

	private:

		explicit
		AgentPresence(
				ViewportWindow &viewport_window);

		void
		create_bar();

		void
		update_bar();

		void
		draw_cursor();

		void
		register_commands();

		ViewportWindow &d_viewport_window;

		Control d_control;
		//! Why the user has control: "hand_off" (the agent asked), "take_over" or "stop".
		QString d_user_control_reason;
		QString d_caption;
		QString d_hand_off_message;
		boost::optional<GPlatesMaths::LatLonPoint> d_cursor_position;

		QToolBar *d_bar;
		QLabel *d_bar_label;
		QPushButton *d_stop_button;
		QPushButton *d_take_over_button;
		QPushButton *d_hand_back_button;

		GPlatesViewOperations::RenderedGeometryCollection::child_layer_owner_ptr_type d_cursor_layer;
	};
}

#endif // GPLATES_QTWIDGETS_AGENTPRESENCE_H
