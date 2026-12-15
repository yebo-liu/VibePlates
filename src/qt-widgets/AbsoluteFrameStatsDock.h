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

#ifndef GPLATES_QT_WIDGETS_ABSOLUTEFRAMESTATSDOCK_H
#define GPLATES_QT_WIDGETS_ABSOLUTEFRAMESTATSDOCK_H

#include <vector>
#include <boost/optional.hpp>
#include <boost/weak_ptr.hpp>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QTableWidget>

#include "DockWidget.h"

#include "app-logic/AbsoluteFrameStats.h"
#include "app-logic/PlateOptimisationGradient.h"

#include "model/types.h"

#include "view-operations/RenderedGeometryCollection.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesGui
{
	class FrameStatsSweep;
}

namespace GPlatesPresentation
{
	class ViewState;
	class VisualLayer;
}


namespace GPlatesQtWidgets
{
	class FrameStatsSweepWidget;
	class ViewportWindow;

	/**
	 * Dock panel that displays global absolute-frame plate-model diagnostics
	 * (net rotation magnitude, surface RMS velocity, ...) at the current
	 * reconstruction time. Recomputes whenever ApplicationState emits its
	 * @c reconstructed signal; results are cached per (time, anchor) so
	 * scrubbing the time slider back and forth does not re-do work.
	 */
	class AbsoluteFrameStatsDock :
			public DockWidget
	{
		Q_OBJECT

	public:

		explicit
		AbsoluteFrameStatsDock(
				GPlatesGui::DockState &dock_state,
				GPlatesAppLogic::ApplicationState &application_state,
				GPlatesPresentation::ViewState &view_state,
				ViewportWindow &main_window);

	private Q_SLOTS:

		void
		handle_reconstructed(
				GPlatesAppLogic::ApplicationState &application_state);

		// Triggered whenever the visual-layer set or ordering changes; we just
		// rebuild the dropdown contents.
		void
		rebuild_layer_combo();

		// User picked a different layer in the dropdown.
		void
		handle_layer_combo_changed(
				int index);

		// User clicked a row in the per-plate table.
		void
		handle_table_cell_clicked(
				int row,
				int column);

		// User toggled the optimisation-arrows checkbox.
		void
		handle_arrows_toggled(
				bool checked);

		// User toggled the Euler-poles checkbox.
		void
		handle_poles_toggled(
				bool checked);

		// The panel was shown or hidden (incl. its tab being raised/covered).
		void
		handle_visibility_changed(
				bool visible);

	private:

		void
		set_up_ui();

		void
		refresh_now();

		void
		update_display(
				const GPlatesAppLogic::AbsoluteFrameStatsResult &stats);

		// Repopulate the on-globe overlay layer with both optimisation arrows
		// (if enabled) and Euler poles (if enabled). Wipes the layer first.
		// Safe to call any time.
		void
		render_overlays();

		// Add per-plate optimisation arrows to the overlay layer. Called by
		// render_overlays when the arrows checkbox is on.
		void
		add_optimisation_arrows();

		// Add Euler-pole markers for every resolved plate to the overlay layer.
		// Called by render_overlays when the poles checkbox is on.
		void
		add_euler_poles();


		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesPresentation::ViewState &d_view_state;

		QLabel *d_header_label;
		QLabel *d_nr_value_label;
		QLabel *d_pv_value_label;

		// Trench and ridge stats (FrameBoundaryStats).
		QLabel *d_tm_abs_value_label;
		QLabel *d_tm_mean_value_label;
		QLabel *d_tm_std_value_label;
		QLabel *d_spreading_value_label;
		QLabel *d_subduction_length_value_label;
		QLabel *d_ridge_length_value_label;

		// Per-time stats cache and the background time sweep (owned by this dock).
		GPlatesGui::FrameStatsSweep *d_frame_stats_sweep;
		FrameStatsSweepWidget *d_sweep_widget;

		// A reconstruction happened while the panel was hidden (stats not computed then).
		bool d_refresh_pending;

		// Per-plate breakdown: Plate ID, Area %, |omega| (deg/Myr), v_RMS (cm/yr),
		// share % of global RMS-squared. Sorted by share descending.
		QTableWidget *d_plate_table;

		// Per-oceanic-plate optimisation-gradient table: Plate ID, RMS violation
		// (cm/yr), suggested correction direction (azimuth in degrees clockwise
		// from north), # active samples. Sorted by RMS violation descending.
		// Phase 1: subduction convergence rule only.
		QTableWidget *d_optgrad_table;

		// Toggles the optimisation-gradient arrows on the globe.
		QCheckBox *d_arrows_checkbox;

		// Toggles the Euler-pole markers on the globe.
		QCheckBox *d_poles_checkbox;

		// Rendered-geometry layer holding the optimisation arrows. This is the
		// embedded default layer of RECONSTRUCTION_LAYER (chosen because the
		// painter for that layer filters child layers through VisualLayers, but
		// the embedded default is always visited and is unused by anyone else).
		// Owned by the RenderedGeometryCollection; we just hold a non-owning
		// pointer.
		GPlatesViewOperations::RenderedGeometryLayer *d_arrows_layer;

		// Dropdown listing every visual layer (mirrors the Layers panel). When the
		// user clicks a plate row in the table, we look up matching features in
		// the chosen layer's input feature collections.
		QComboBox *d_layer_combo;
		// Parallel to @a d_layer_combo's items: the visual-layer pointer for each
		// dropdown entry, in the same order. We rebuild this whenever VisualLayers
		// emits add/remove/reorder/modify.
		std::vector<boost::weak_ptr<GPlatesPresentation::VisualLayer> > d_combo_layers;

		// Last-computed stats. Stored so update_display() has something to read
		// from; we recompute on every ApplicationState::reconstructed signal
		// because rotation/topology edits at the same time/anchor would
		// otherwise not be picked up.
		GPlatesAppLogic::AbsoluteFrameStatsResult d_cached_stats;

		// Last-computed gradients, kept so render_arrows() can repopulate the
		// arrow layer on toggle without recomputing.
		GPlatesAppLogic::OptimisationGradientResult d_cached_gradients;

		// Re-entrancy guard: compute() queries the resolved topologies which
		// can in principle trigger callbacks back into this slot.
		bool d_computing;
	};
}

#endif // GPLATES_QT_WIDGETS_ABSOLUTEFRAMESTATSDOCK_H
