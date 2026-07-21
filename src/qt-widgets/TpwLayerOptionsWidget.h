/**
 * Copyright (C) 2026 The University of Sydney, Australia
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

#ifndef GPLATES_QTWIDGETS_TPWLAYEROPTIONSWIDGET_H
#define GPLATES_QTWIDGETS_TPWLAYEROPTIONSWIDGET_H

#include <boost/weak_ptr.hpp>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>

#include "LayerOptionsWidget.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesQtWidgets
{
	class ViewportWindow;

	/**
	 * Layer options panel for the True Polar Wander layer.
	 *
	 * Authored programmatically (no .ui file) — the layout is small enough
	 * that hand-built Qt code is less ceremony than a .ui round trip.
	 *
	 * Controls: dt spinner, axis-latitude threshold, plate-id subset, render
	 * toggles for the omega pole / COM / TPW axis. Plus a HUD block of QLabels
	 * showing the current frame's |omega|, axis lat/lon, COM lat/lon, and the
	 * scalar decomposition (S_spin / S_eqCOM / S_perp).
	 *
	 * The HUD polls the layer's visual params on a short timer because the
	 * VisualLayerParams "modified" signal is fired before the renderer runs
	 * (we'd see the previous frame's numbers otherwise).
	 */
	class TpwLayerOptionsWidget :
			public LayerOptionsWidget
	{
		Q_OBJECT

	public:

		static
		LayerOptionsWidget *
		create(
				GPlatesAppLogic::ApplicationState &application_state,
				GPlatesPresentation::ViewState &view_state,
				ViewportWindow *viewport_window,
				QWidget *parent_);

		virtual
		void
		set_data(
				const boost::weak_ptr<GPlatesPresentation::VisualLayer> &visual_layer);

		virtual
		const QString &
		get_title();

	private Q_SLOTS:

		void
		handle_delta_time_changed(double v);

		void
		handle_axis_lat_threshold_changed(double v);

		void
		handle_grid_spacing_changed(double v);

		void
		handle_plate_id_subset_edited();

		void
		handle_anchor_override_changed();

		void
		handle_show_omega_pole_toggled(bool checked);

		void
		handle_show_com_toggled(bool checked);

		void
		handle_show_tpw_axis_toggled(bool checked);

		void
		handle_hud_refresh();

	private:

		TpwLayerOptionsWidget(
				GPlatesAppLogic::ApplicationState &application_state,
				GPlatesPresentation::ViewState &view_state,
				ViewportWindow *viewport_window,
				QWidget *parent_);

		// Apply a mutation to the layer's TpwParams, signalling via the layer
		// task so the proxy gets updated.
		template <typename Mutator>
		void
		mutate_params(Mutator mutator);

		// Render the HUD labels from the visual layer params' cached TpwResult.
		void
		refresh_hud();

		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesPresentation::ViewState &d_view_state;
		ViewportWindow *d_viewport_window;

		boost::weak_ptr<GPlatesPresentation::VisualLayer> d_current_visual_layer;

		// Controls
		QDoubleSpinBox *d_delta_time_spinbox;
		QDoubleSpinBox *d_axis_lat_threshold_spinbox;
		QDoubleSpinBox *d_grid_spacing_spinbox;
		QLineEdit      *d_plate_id_subset_edit;
		QLineEdit      *d_anchor_override_edit;
		QCheckBox      *d_show_omega_pole_cb;
		QCheckBox      *d_show_com_cb;
		QCheckBox      *d_show_tpw_axis_cb;

		// HUD readout
		QLabel *d_hud_omega_label;
		QLabel *d_hud_axis_label;
		QLabel *d_hud_com_label;
		QLabel *d_hud_decomp_label;
		QLabel *d_hud_grid_label;

		QTimer *d_hud_timer;
	};
}

#endif // GPLATES_QTWIDGETS_TPWLAYEROPTIONSWIDGET_H
