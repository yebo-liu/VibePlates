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

#ifndef GPLATES_QT_WIDGETS_POLEFITDOCK_H
#define GPLATES_QT_WIDGETS_POLEFITDOCK_H

#include <vector>
#include <boost/optional.hpp>
#include <QModelIndex>
#include <QString>

#include "DockWidget.h"

#include "app-logic/PoleFit.h"

#include "model/types.h"

#include "view-operations/RenderedGeometryCollection.h"


class QCheckBox;
class QComboBox;
class QJsonObject;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QStandardItemModel;
class QTableView;
class QTimer;
class QToolButton;
class QWidget;

namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesGui
{
	class PoleFitModel;
}

namespace GPlatesPresentation
{
	class ViewState;
}


namespace GPlatesQtWidgets
{
	class PaleolatitudeChart;
	class ViewportWindow;

	/**
	 * Pole Fit panel (a tab of the right-hand column; Window > Show Pole Fit): how well the plate
	 * model honours the paleomagnetic poles loaded in visible layers.
	 *
	 * - A table of the poles with the model misfit (distance of the reconstructed pole from the
	 *   geographic pole, in degrees and in A95), coloured green/amber/red, sortable, filtered by
	 *   plate, with a summary line. Clicking a row (or Return) goes to the pole's age and shows it.
	 * - The model APWP of a plate drawn on the globe with that plate's poles and their A95 circles,
	 *   in present-day coordinates (or the reconstructed poles around the spin axis).
	 * - A paleolatitude probe: a site's model paleolatitude through time, with the paleolatitudes
	 *   the plate's poles predict for it.
	 *
	 * The numbers come from @a GPlatesGui::PoleFitModel, which also feeds the Problems panel.
	 */
	class PoleFitDock :
			public DockWidget
	{
		Q_OBJECT

	public:

		PoleFitDock(
				GPlatesGui::DockState &dock_state,
				GPlatesAppLogic::ApplicationState &application_state,
				GPlatesPresentation::ViewState &view_state,
				ViewportWindow &main_window);

		~PoleFitDock();

		/**
		 * The agent channel's "pole_fit" command: optional "show", "plate_id" (null/"all" = all),
		 * "either_pole", "apwp", "paleo_positions", "max_age" (0 = auto), "step", "select" (a
		 * pole's feature ID: go to it, as a click does) and "probe" ({"lat", "lon", "plate_id"} or
		 * false), "screenshot" / "window_screenshot" (absolute .png paths: images of the panel and
		 * of the main window). Returns the listed poles with their misfits, the summary, and the
		 * APWP and probe values when they are shown.
		 */
		void
		execute_agent_command(
				const QJsonObject &command,
				QJsonObject &result);

	protected:

		void
		showEvent(
				QShowEvent *event_) override;

		bool
		eventFilter(
				QObject *watched,
				QEvent *event_) override;

	private Q_SLOTS:

		void
		handle_reconstructed();

		void
		schedule_update();

		void
		update_now();

		void
		handle_rows_changed();

		void
		handle_plate_filter_changed();

		void
		handle_either_pole_toggled(
				bool checked);

		void
		handle_table_clicked(
				const QModelIndex &index);

		void
		handle_current_row_changed();

		void
		update_apwp_overlay();

		void
		handle_probe_toggled(
				bool checked);

		void
		use_focused_feature_as_probe_site();

		void
		update_probe();

	private:

		void
		set_up_ui();

		void
		fill_plate_filter();

		void
		fill_table();

		void
		update_summary();

		//! Gives the name column the table width the other columns leave.
		void
		fit_name_column();

		//! Cmd+C in the table: the listed poles as tab-separated text.
		void
		copy_table_to_clipboard();

		//! Index into the model rows of a table row, or none.
		boost::optional<std::size_t>
		get_row_index(
				int table_row) const;

		boost::optional<std::size_t>
		get_current_row_index() const;

		boost::optional<GPlatesModel::integer_plate_id_type>
		get_filter_plate() const;

		//! The plate whose APWP is drawn: the plate filter, else the plate of the selected pole.
		boost::optional<GPlatesModel::integer_plate_id_type>
		get_apwp_plate() const;

		double
		get_max_age(
				boost::optional<GPlatesModel::integer_plate_id_type> plate_id) const;

		void
		jump_to_row(
				std::size_t row_index);

		void
		update_highlight();

		void
		clear_highlight();


		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesPresentation::ViewState &d_view_state;
		ViewportWindow &d_main_window;

		GPlatesGui::PoleFitModel *d_model;

		QComboBox *d_plate_filter;
		QCheckBox *d_either_pole_checkbox;
		QTableView *d_table;
		QStandardItemModel *d_table_model;
		QLabel *d_summary_label;

		QCheckBox *d_apwp_checkbox;
		QCheckBox *d_paleo_positions_checkbox;
		QSpinBox *d_max_age_spinbox;
		QSpinBox *d_step_spinbox;
		QLabel *d_apwp_label;

		QToolButton *d_probe_button;
		QWidget *d_probe_widget;
		QDoubleSpinBox *d_probe_lat;
		QDoubleSpinBox *d_probe_lon;
		QLineEdit *d_probe_plate;
		QLabel *d_probe_label;
		PaleolatitudeChart *d_probe_chart;

		QTimer *d_update_timer;

		//! Child layers of the OVERLAY_LAYER main rendered layer.
		GPlatesViewOperations::RenderedGeometryCollection::child_layer_owner_ptr_type d_apwp_poles_layer;
		GPlatesViewOperations::RenderedGeometryCollection::child_layer_owner_ptr_type d_apwp_layer;
		GPlatesViewOperations::RenderedGeometryCollection::child_layer_owner_ptr_type d_highlight_layer;

		//! The pole shown by the last row click (cleared when the time moves away from its age).
		boost::optional<QString> d_highlight_feature_id;
		double d_highlight_age;

		//! Model generation the table was last filled from.
		unsigned int d_table_generation;

		bool d_filling;
	};
}

#endif // GPLATES_QT_WIDGETS_POLEFITDOCK_H
