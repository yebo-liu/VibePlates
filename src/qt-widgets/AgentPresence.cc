/**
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

#include <QAction>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolBar>
#include <QWidget>

#include "AgentPresence.h"

#include "ViewportWindow.h"

#include "gui/AgentCommandServer.h"
#include "gui/Colour.h"

#include "maths/LatLonPoint.h"
#include "maths/PointOnSphere.h"

#include "presentation/ViewState.h"

#include "view-operations/RenderedGeometryFactory.h"


namespace
{
	GPlatesQtWidgets::AgentPresence *s_instance = NULL;

	const GPlatesGui::Colour CURSOR_COLOUR(1.0f, 0.42f, 0.0f, 1.0f);    // orange
	const GPlatesGui::Colour CAPTION_SHADOW(0.0f, 0.0f, 0.0f, 1.0f);

	boost::optional<GPlatesMaths::LatLonPoint>
	get_position(
			const QJsonObject &command)
	{
		if (!command.value("lat").isDouble() || !command.value("lon").isDouble())
		{
			return boost::none;
		}
		const double lat = command.value("lat").toDouble();
		const double lon = command.value("lon").toDouble();
		if (!GPlatesMaths::LatLonPoint::is_valid_latitude(lat) ||
			!GPlatesMaths::LatLonPoint::is_valid_longitude(lon))
		{
			return boost::none;
		}
		return GPlatesMaths::LatLonPoint(lat, lon);
	}
}


GPlatesQtWidgets::AgentPresence *
GPlatesQtWidgets::AgentPresence::install(
		ViewportWindow &viewport_window)
{
	AgentPresence *presence = new AgentPresence(viewport_window);
	s_instance = presence;
	presence->register_commands();
	return presence;
}


GPlatesQtWidgets::AgentPresence *
GPlatesQtWidgets::AgentPresence::instance()
{
	return s_instance;
}


GPlatesQtWidgets::AgentPresence::AgentPresence(
		ViewportWindow &viewport_window) :
	QObject(&viewport_window),
	d_viewport_window(viewport_window),
	d_control(AGENT),
	d_bar(NULL),
	d_bar_label(NULL),
	d_stop_button(NULL),
	d_take_over_button(NULL),
	d_hand_back_button(NULL)
{
	d_cursor_layer = viewport_window.get_view_state().get_rendered_geometry_collection()
			.create_child_rendered_layer_and_transfer_ownership(
					GPlatesViewOperations::RenderedGeometryCollection::OVERLAY_LAYER);
	d_cursor_layer->set_active(false);
}


bool
GPlatesQtWidgets::AgentPresence::check_agent_has_control(
		QJsonObject &result) const
{
	if (d_control == AGENT)
	{
		return true;
	}
	result["ok"] = false;
	result["control"] = "user";
	result["error"] = (d_user_control_reason == "hand_off")
			? "Waiting for the user (hand-off): poll \"control\" until it is \"agent\"."
			: (d_user_control_reason == "stop")
					? "The user stopped the agent. Stop working and tell the user; do not retry."
					: "The user has taken over. Stop editing until the user hands control back.";
	return false;
}


void
GPlatesQtWidgets::AgentPresence::say(
		const QString &caption,
		const boost::optional<GPlatesMaths::LatLonPoint> &position)
{
	d_caption = caption;
	if (position)
	{
		d_cursor_position = position;
	}
	update_bar();
	draw_cursor();
}


void
GPlatesQtWidgets::AgentPresence::hand_off(
		const QString &message)
{
	d_control = USER;
	d_user_control_reason = "hand_off";
	d_hand_off_message = message;
	update_bar();
}


void
GPlatesQtWidgets::AgentPresence::done()
{
	d_caption.clear();
	d_hand_off_message.clear();
	d_cursor_position = boost::none;
	if (d_control == USER && d_user_control_reason == "hand_off")
	{
		d_control = AGENT;
		d_user_control_reason.clear();
	}
	if (d_bar)
	{
		d_bar->hide();
	}
	draw_cursor();
}


void
GPlatesQtWidgets::AgentPresence::handle_stop()
{
	d_control = USER;
	d_user_control_reason = "stop";
	d_hand_off_message.clear();
	update_bar();
}


void
GPlatesQtWidgets::AgentPresence::handle_take_over()
{
	d_control = USER;
	d_user_control_reason = "take_over";
	d_hand_off_message.clear();
	update_bar();
}


void
GPlatesQtWidgets::AgentPresence::handle_hand_back()
{
	d_control = AGENT;
	d_user_control_reason.clear();
	d_hand_off_message.clear();
	update_bar();
}


void
GPlatesQtWidgets::AgentPresence::create_bar()
{
	d_bar = new QToolBar(tr("AI Agent"), &d_viewport_window);
	d_bar->setObjectName("AgentPresenceBar");
	d_bar->setMovable(false);
	d_bar->setFloatable(false);
	d_bar->setContextMenuPolicy(Qt::PreventContextMenu);
	d_bar->toggleViewAction()->setVisible(false);

	QWidget *content = new QWidget(d_bar);
	content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	QHBoxLayout *layout = new QHBoxLayout(content);
	layout->setContentsMargins(6, 1, 4, 1);
	layout->setSpacing(6);

	d_bar_label = new QLabel(content);
	d_bar_label->setTextFormat(Qt::RichText);
	d_bar_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	layout->addWidget(d_bar_label, 1/*stretch*/);

	d_stop_button = new QPushButton(tr("Stop"), content);
	d_take_over_button = new QPushButton(tr("Take Over"), content);
	d_hand_back_button = new QPushButton(tr("Hand Back to Agent"), content);
	QPushButton *const buttons[] = { d_stop_button, d_take_over_button, d_hand_back_button };
	for (QPushButton *button : buttons)
	{
		button->setAutoDefault(false);
		button->setAttribute(Qt::WA_MacSmallSize);
		layout->addWidget(button);
	}
	d_stop_button->setToolTip(tr("Stop the agent: it is told to stop and report back to you."));
	d_take_over_button->setToolTip(tr(
			"Take control: the agent's edits are refused until you hand control back."));
	d_hand_back_button->setToolTip(tr("Let the agent continue."));

	QObject::connect(d_stop_button, &QPushButton::clicked, this, &AgentPresence::handle_stop);
	QObject::connect(d_take_over_button, &QPushButton::clicked, this, &AgentPresence::handle_take_over);
	QObject::connect(d_hand_back_button, &QPushButton::clicked, this, &AgentPresence::handle_hand_back);

	d_bar->addWidget(content);
	d_viewport_window.addToolBar(Qt::TopToolBarArea, d_bar);
}


void
GPlatesQtWidgets::AgentPresence::update_bar()
{
	if (!d_bar)
	{
		create_bar();
	}

	QString text;
	if (d_control == AGENT)
	{
		text = "<b>" + tr("Agent:") + "</b> " +
				(d_caption.isEmpty() ? tr("working") : d_caption.toHtmlEscaped());
	}
	else if (d_user_control_reason == "hand_off")
	{
		text = "<b>" + tr("Agent asks you:") + "</b> " + d_hand_off_message.toHtmlEscaped() +
				" &nbsp;<i>" + tr("(click Hand Back when done)") + "</i>";
	}
	else if (d_user_control_reason == "stop")
	{
		text = "<b>" + tr("Agent stopped.") + "</b> " + tr("Its edits are refused.");
	}
	else
	{
		text = "<b>" + tr("You have control.") + "</b> " + tr("The agent's edits are refused.");
	}
	d_bar_label->setText(text);

	d_stop_button->setVisible(d_control == AGENT);
	d_take_over_button->setVisible(d_control == AGENT);
	d_hand_back_button->setVisible(d_control == USER);
	d_bar->show();
}


void
GPlatesQtWidgets::AgentPresence::draw_cursor()
{
	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;
	d_cursor_layer->clear_rendered_geometries();
	if (!d_cursor_position)
	{
		d_cursor_layer->set_active(false);
		return;
	}

	const GPlatesMaths::PointOnSphere point = GPlatesMaths::make_point_on_sphere(d_cursor_position.get());
	d_cursor_layer->add_rendered_geometry(
			GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(
					point, CURSOR_COLOUR, 20.0f));
	if (!d_caption.isEmpty())
	{
		QFont font;
		font.setBold(true);
		d_cursor_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_string(
						point, d_caption, CURSOR_COLOUR, CAPTION_SHADOW, 12, 10, font));
	}
	d_cursor_layer->set_active(true);
}


void
GPlatesQtWidgets::AgentPresence::register_commands()
{
	// {"command": "say", "text": "...", "lat"?: .., "lon"?: ..}: what the agent is doing (and where).
	GPlatesGui::AgentCommandServer::register_command(
			"say",
			[this](const QJsonObject &command, QJsonObject &result)
			{
				if (!command.value("text").isString())
				{
					result["ok"] = false;
					result["error"] = "\"say\" needs \"text\" (3-8 words: what you are doing).";
					return;
				}
				say(command.value("text").toString(), get_position(command));
				result["ok"] = true;
				result["control"] = (d_control == AGENT) ? "agent" : "user";
			});

	// {"command": "hand_off", "message": "..."}: the user must do something; poll "control".
	GPlatesGui::AgentCommandServer::register_command(
			"hand_off",
			[this](const QJsonObject &command, QJsonObject &result)
			{
				const QString message = command.value("message").toString();
				if (message.isEmpty())
				{
					result["ok"] = false;
					result["error"] = "\"hand_off\" needs \"message\" (what the user should do).";
					return;
				}
				hand_off(message);
				result["ok"] = true;
				result["control"] = "user";
			});

	// {"command": "control"}: who has control ("agent" / "user") and why.
	GPlatesGui::AgentCommandServer::register_command(
			"control",
			[this](const QJsonObject &, QJsonObject &result)
			{
				result["ok"] = true;
				result["control"] = (d_control == AGENT) ? "agent" : "user";
				if (d_control == USER)
				{
					result["reason"] = d_user_control_reason;
				}
			});

	// {"command": "agent_done"}: clears the agent bar and cursor.
	GPlatesGui::AgentCommandServer::register_command(
			"agent_done",
			[this](const QJsonObject &, QJsonObject &result)
			{
				done();
				result["ok"] = true;
			});
}
