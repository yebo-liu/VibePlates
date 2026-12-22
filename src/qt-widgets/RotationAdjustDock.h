/* $Id$ */

/**
 * \file
 * The Adjust Rotation panel: try out another position of a plate at one age.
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
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#ifndef GPLATES_QTWIDGETS_ROTATIONADJUSTDOCK_H
#define GPLATES_QTWIDGETS_ROTATIONADJUSTDOCK_H

#include <map>
#include <memory>
#include <vector>
#include <boost/optional.hpp>
#include <QMap>
#include <QString>

#include "DockWidget.h"

#include "app-logic/RotationAdjustment.h"

#include "maths/PointOnSphere.h"

#include "model/FeatureHandle.h"
#include "model/RevisionId.h"
#include "model/TopLevelProperty.h"


class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QJsonObject;
class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;
class QWidget;

namespace GPlatesAppLogic
{
	class BaselineModel;
}

namespace GPlatesGui
{
	class PoleFitModel;
}

namespace GPlatesQtWidgets
{
	class BaselineActions;
	class ViewportWindow;

	/**
	 * Adjust Rotation panel (a tab of the right-hand column; Reconstruction > Adjust Rotation).
	 *
	 * Moves a plate at the current age: north, east and a turn about its centre, or a typed total pole.
	 * The loaded rotations are changed while typing, so the globe and the other panels follow. The panel
	 * says what that does to the rates on both sides, to the paleomagnetic poles, and to the boundaries at
	 * all ages it affects (compared with the model before the change). Keep makes it an ordinary unsaved
	 * edit, Cancel puts the model back.
	 *
	 * A file that is saved in the meantime is saved without the change.
	 *
	 * Also the agent command "adjust_rotation".
	 */
	class RotationAdjustDock :
			public DockWidget
	{
		Q_OBJECT

	public:

		RotationAdjustDock(
				GPlatesGui::DockState &dock_state,
				ViewportWindow &main_window);

		~RotationAdjustDock();

		//! Shows the panel and starts with the plate of the selected feature, if there is one.
		void
		adjust_selected_plate();

	private:

		//! How the boundaries at one age differ from before.
		struct BoundaryCheck
		{
			unsigned int num_new_problems;
			unsigned int num_fixed_problems;
			double changed_area_km2;
		};

		//! How well the model fits the paleomagnetic poles that the change moves.
		struct PoleFitSummary
		{
			unsigned int num_poles = 0;
			unsigned int num_within_a95 = 0;
			double mean_misfit = 0;
		};

		//! The last change that was kept, to undo it.
		struct KeptChange
		{
			struct Sequence
			{
				GPlatesModel::FeatureHandle::weak_ref feature;
				GPlatesModel::TopLevelProperty::non_null_ptr_type original_property;
				GPlatesModel::RevisionId revision_id;
			};
			QString description;
			std::vector<Sequence> sequences;
		};


		void
		set_up_ui();

		bool
		start(
				GPlatesModel::integer_plate_id_type plate_id,
				QString &error);

		void
		keep();

		void
		cancel();

		bool
		undo_last(
				QString &error);

		//! Forgets the adjustment (the model is as it should be).
		void
		finish(
				const QString &message);

		//! Something else changed or unloaded the sequence.
		void
		handle_interference();

		GPlatesAppLogic::RotationAdjustment::Scope
		get_scope() const;

		void
		set_rotation(
				const GPlatesMaths::Rotation &rotation);

		//! One of the spin boxes changed.
		void
		handle_move_edited();

		void
		handle_pole_edited();

		void
		apply_now();

		//! Takes the change out of the loaded model (it can be applied again).
		bool
		take_out();

		void
		handle_anchor_changed();

		//! The centre of the plate as it is drawn now.
		GPlatesMaths::PointOnSphere
		find_plate_centre(
				GPlatesModel::integer_plate_id_type plate_id) const;

		//! The poles that the change moves, before and now.
		void
		summarise_pole_fit(
				PoleFitSummary &before,
				PoleFitSummary &now) const;

		//! The ages at which the boundaries are to be checked, the adjusted age first.
		std::vector<double>
		get_check_times() const;

		//! Returns false if there was nothing left to check.
		bool
		check_next_time();

		void
		update_fields();

		void
		update_texts();

		void
		update_enabled();

		QString
		get_baseline_name() const;

		void
		go_to_time(
				const double &time);

		void
		handle_agent_command(
				const QJsonObject &command,
				QJsonObject &result);


		ViewportWindow &d_main_window;

		std::shared_ptr<GPlatesAppLogic::RotationAdjustment> d_adjustment;
		//! What the spin boxes say (@a d_adjustment follows shortly after).
		GPlatesMaths::Rotation d_rotation;
		GPlatesMaths::PointOnSphere d_centre;
		GPlatesAppLogic::PlateMove d_move;
		//! Latitude, longitude and angle of the total pole.
		double d_pole[3];
		//! Whether each rotation file had unsaved edits before the change was applied.
		std::vector<bool> d_had_edits;
		//! Misfits before the change, by feature ID.
		std::map<QString, double> d_misfits_before;
		boost::optional<KeptChange> d_kept_change;

		//! The baseline that this panel made (the Problems panel compares with it too).
		std::weak_ptr<GPlatesAppLogic::BaselineModel> d_own_baseline;
		std::vector<double> d_times_to_check;
		QMap<double, BoundaryCheck> d_boundary_checks;

		QTimer *d_apply_timer;
		QTimer *d_check_timer;
		//! A file is being saved without the change.
		bool d_is_saving;
		bool d_updating_fields;

		QSpinBox *d_plate_spinbox;
		QPushButton *d_start_button;
		QCheckBox *d_check_boundaries_checkbox;
		QLabel *d_status_label;
		QWidget *d_edit_widget;
		QDoubleSpinBox *d_north_spinbox;
		QDoubleSpinBox *d_east_spinbox;
		QDoubleSpinBox *d_turn_spinbox;
		QComboBox *d_step_combobox;
		QLabel *d_pole_caption;
		QDoubleSpinBox *d_pole_spinboxes[3];
		QComboBox *d_scope_combobox;
		QLabel *d_effect_label;
		QPushButton *d_keep_button;
		QPushButton *d_cancel_button;
		QPushButton *d_undo_button;
	};
}

#endif // GPLATES_QTWIDGETS_ROTATIONADJUSTDOCK_H
