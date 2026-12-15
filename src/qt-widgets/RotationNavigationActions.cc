/**
 * \file
 *
 * Copyright (C) 2026 VIBEPLATES_COPYRIGHT_HOLDER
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

#include <vector>
#include <boost/optional.hpp>
#include <QAction>
#include <QKeySequence>
#include <QMenu>
#include <QString>

#include "RotationNavigationActions.h"

#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"

#include "gui/AnimationController.h"
#include "gui/FeatureFocus.h"
#include "gui/RotationNavigation.h"

#include "presentation/ViewState.h"


namespace
{
	/**
	 * An age in Ma without trailing zeros (eg, "120", "52.2").
	 */
	QString
	format_age(
			const double &age)
	{
		QString text = QString::number(age, 'f', 3);
		if (text.contains('.'))
		{
			while (text.endsWith('0'))
			{
				text.chop(1);
			}
			if (text.endsWith('.'))
			{
				text.chop(1);
			}
		}
		return text;
	}


	QString
	count_topologies(
			unsigned int count,
			const char *verb_singular,
			const char *verb_plural)
	{
		return (count == 1)
				? QObject::tr("1 topology %1").arg(verb_singular)
				: QObject::tr("%1 topologies %2").arg(count).arg(verb_plural);
	}
}


GPlatesQtWidgets::RotationNavigationActions::RotationNavigationActions(
		GPlatesPresentation::ViewState &view_state,
		ViewportWindow &viewport_window,
		QMenu &menu) :
	QObject(&viewport_window),
	d_view_state(view_state),
	d_viewport_window(viewport_window)
{
	struct ActionSpec
	{
		const char *text;
		Qt::Key key;
		const char *status_tip;
		bool poles;
		bool older;
	};
	static const ActionSpec ACTION_SPECS[] =
	{
		{ QT_TR_NOOP("&Younger Pole of Selected Plate"), Qt::Key_BracketLeft,
			QT_TR_NOOP("Reconstruct to the previous (younger) time at which the selected plate has a pole"), true, false },
		{ QT_TR_NOOP("&Older Pole of Selected Plate"), Qt::Key_BracketRight,
			QT_TR_NOOP("Reconstruct to the next (older) time at which the selected plate has a pole"), true, true },
		{ QT_TR_NOOP("Younger Topology &Hand-off Age"), Qt::Key_BraceLeft,
			QT_TR_NOOP("Reconstruct to just older than the previous (younger) age where topologies begin or end"), false, false },
		{ QT_TR_NOOP("Older Topology Hand-off A&ge"), Qt::Key_BraceRight,
			QT_TR_NOOP("Reconstruct to just older than the next (older) age where topologies begin or end"), false, true },
	};

	menu.addSeparator();
	for (const ActionSpec &spec : ACTION_SPECS)
	{
		QAction *action = new QAction(tr(spec.text), &viewport_window);
		// A plain key (on a US keyboard '{' and '}' are Shift+[ and Shift+]). Application-wide, so
		// it also works while a rotation window is active.
		action->setShortcut(QKeySequence(spec.key));
		action->setShortcutContext(Qt::ApplicationShortcut);
		action->setStatusTip(tr(spec.status_tip));

		const bool poles = spec.poles;
		const bool older = spec.older;
		QObject::connect(
				action,
				&QAction::triggered,
				this,
				[this, poles, older]()
				{
					if (poles)
					{
						jump_to_pole(older);
					}
					else
					{
						jump_to_hand_off_age(older);
					}
				});

		menu.addAction(action);
		viewport_window.addAction(action);
	}
}


void
GPlatesQtWidgets::RotationNavigationActions::jump_to_pole(
		bool older)
{
	const GPlatesGui::FeatureFocus &feature_focus = d_view_state.get_feature_focus();
	if (!feature_focus.is_valid())
	{
		show_status(tr("No feature selected: select a plate, then [ and ] jump between its poles."));
		return;
	}

	const boost::optional<GPlatesModel::integer_plate_id_type> plate_id =
			GPlatesGui::RotationNavigation::get_reconstruction_plate_id(feature_focus.focused_feature());
	if (!plate_id)
	{
		show_status(tr("The selected feature has no plate ID (gpml:reconstructionPlateId)."));
		return;
	}

	const std::vector<double> pole_times = GPlatesGui::RotationNavigation::get_pole_times(
			d_view_state.get_application_state().get_feature_collection_file_state(),
			plate_id.get());
	if (pole_times.empty())
	{
		show_status(tr("Plate %1 has no poles in the loaded rotation files.").arg(plate_id.get()));
		return;
	}

	const double current_time = d_view_state.get_application_state().get_current_reconstruction_time();
	const boost::optional<std::size_t> index = older
			? GPlatesGui::RotationNavigation::find_older(pole_times, current_time)
			: GPlatesGui::RotationNavigation::find_younger(pole_times, current_time);
	if (!index)
	{
		show_status(
				tr("Plate %1: no pole %2 than %3 Ma (%4 poles, %5-%6 Ma).")
						.arg(plate_id.get())
						.arg(older ? tr("older") : tr("younger"))
						.arg(format_age(current_time))
						.arg(pole_times.size())
						.arg(format_age(pole_times.front()))
						.arg(format_age(pole_times.back())));
		return;
	}

	const double pole_time = pole_times[index.get()];
	d_view_state.get_animation_controller().set_view_time(pole_time);

	show_status(
			tr("Plate %1: pole at %2 Ma (%3 of %4)")
					.arg(plate_id.get())
					.arg(format_age(pole_time))
					.arg(index.get() + 1)
					.arg(pole_times.size()));
}


void
GPlatesQtWidgets::RotationNavigationActions::jump_to_hand_off_age(
		bool older)
{
	const std::vector<GPlatesGui::RotationNavigation::HandOffAge> hand_off_ages =
			GPlatesGui::RotationNavigation::get_hand_off_ages(d_view_state.get_visual_layers());
	if (hand_off_ages.empty())
	{
		show_status(tr("No hand-off ages: no visible topology layer has topologies that begin or end."));
		return;
	}

	// Navigate by the landing times (just older than each age), so that sitting at a landing time
	// the next jump goes to the next age.
	std::vector<double> landing_times;
	landing_times.reserve(hand_off_ages.size());
	for (const GPlatesGui::RotationNavigation::HandOffAge &hand_off_age : hand_off_ages)
	{
		landing_times.push_back(hand_off_age.age + GPlatesGui::RotationNavigation::HAND_OFF_AGE_PROBE_OFFSET);
	}

	const double current_time = d_view_state.get_application_state().get_current_reconstruction_time();
	const boost::optional<std::size_t> index = older
			? GPlatesGui::RotationNavigation::find_older(landing_times, current_time)
			: GPlatesGui::RotationNavigation::find_younger(landing_times, current_time);
	if (!index)
	{
		show_status(
				tr("No hand-off age %1 than %2 Ma (%3 ages, %4-%5 Ma, visible topology layers).")
						.arg(older ? tr("older") : tr("younger"))
						.arg(format_age(current_time))
						.arg(hand_off_ages.size())
						.arg(format_age(hand_off_ages.front().age))
						.arg(format_age(hand_off_ages.back().age)));
		return;
	}

	const GPlatesGui::RotationNavigation::HandOffAge &hand_off_age = hand_off_ages[index.get()];
	d_view_state.get_animation_controller().set_view_time(landing_times[index.get()]);

	QStringList counts;
	if (hand_off_age.num_begin > 0)
	{
		counts << count_topologies(hand_off_age.num_begin, "begins", "begin");
	}
	if (hand_off_age.num_end > 0)
	{
		// "5 topologies begin, 16 end" rather than repeating "topologies".
		counts << (counts.isEmpty()
				? count_topologies(hand_off_age.num_end, "ends", "end")
				: tr("%1 end").arg(hand_off_age.num_end));
	}

	// Most important first: the status bar of a narrow (tiled) window cuts the end off.
	show_status(
			tr("Hand-off %1 Ma (%2 of %3): %4 - now at %5 Ma")
					.arg(format_age(hand_off_age.age))
					.arg(index.get() + 1)
					.arg(hand_off_ages.size())
					.arg(counts.join(", "))
					.arg(format_age(landing_times[index.get()])));
}


void
GPlatesQtWidgets::RotationNavigationActions::show_status(
		const QString &message)
{
	d_viewport_window.status_message(message);
}
