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

#ifndef GPLATES_GUI_POINTREADOUT_H
#define GPLATES_GUI_POINTREADOUT_H

#include <vector>
#include <boost/optional.hpp>
#include <QString>
#include <QStringList>

#include "app-logic/PointKinematics.h"
#include "app-logic/RasterPointSampler.h"
#include "app-logic/ResolvedTopologicalBoundary.h"
#include "app-logic/ResolvedTopologicalNetwork.h"

#include "maths/PointOnSphere.h"

#include "model/types.h"


namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesGui
{
	/**
	 * What is under a point of the globe in the *visible* layers: the plate (from visible topology
	 * layers, else visible reconstructed polygon layers), its velocity, and a visible raster's value.
	 * Also the relative motion across a clicked plate boundary.
	 *
	 * The visible layers' outputs are gathered once and kept until @a invalidate (call it after each
	 * reconstruction and layer change), so repeated queries as the mouse moves are cheap.
	 */
	class PointReadout
	{
	public:

		struct Result
		{
			boost::optional<GPlatesAppLogic::PointKinematics::PlateAtPoint> plate;

			boost::optional<double> raster_value;
			QString raster_layer_name;
			QString raster_band_name;

			//! True if any visible layer could say something about a point.
			bool has_sources;
		};

		explicit
		PointReadout(
				GPlatesPresentation::ViewState &view_state);

		//! Forgets the gathered layer outputs.
		void
		invalidate();

		Result
		query(
				const GPlatesMaths::PointOnSphere &point);

		/**
		 * Relative motion across the boundary of @a focused_feature nearest @a click_point
		 * (see PointKinematics::calculate_boundary_kinematics), from the visible topology layers.
		 * Calculated afresh on each call (it does not use or fill the query cache).
		 */
		boost::optional<GPlatesAppLogic::PointKinematics::BoundaryKinematics>
		calculate_boundary_kinematics(
				const GPlatesModel::FeatureHandle::const_weak_ref &focused_feature,
				const GPlatesMaths::PointOnSphere &click_point,
				const double &max_distance_for_plate) const;

		double
		get_reconstruction_time() const;

		GPlatesModel::integer_plate_id_type
		get_anchor_plate_id() const;


		//
		// Text formatting.
		//

		/**
		 * One-line texts for the view bar, longest first - the caller shows the longest that fits.
		 * Empty if there is nothing to show.
		 */
		static
		QStringList
		get_compact_texts(
				const Result &result);

		/**
		 * Multi-line text with everything known about the point (for a tooltip).
		 */
		QString
		get_full_text(
				const Result &result,
				const GPlatesMaths::PointOnSphere &point) const;

		/**
		 * Plain text of boundary kinematics, one item per line (for copying).
		 */
		QString
		get_boundary_kinematics_text(
				const GPlatesAppLogic::PointKinematics::BoundaryKinematics &kinematics) const;

		//! "6.94 cm/yr → 15°"
		static
		QString
		format_velocity(
				const GPlatesAppLogic::PointKinematics::PointVelocity &velocity);

		//! "801 Australia", "801", "Australia" or "(no plate ID)".
		static
		QString
		format_plate(
				bool has_plate_id,
				GPlatesModel::integer_plate_id_type plate_id,
				const QString &name);

		//! "12.34°S, 123.45°E"
		static
		QString
		format_lat_lon(
				const GPlatesMaths::PointOnSphere &point);

		//! A raster value with about 5 significant digits.
		static
		QString
		format_raster_value(
				const double &value);

	private:

		struct RasterSource
		{
			GPlatesAppLogic::RasterPointSampler sampler;
			QString layer_name;
		};

		GPlatesPresentation::ViewState &d_view_state;

		bool d_gathered;
		double d_reconstruction_time;
		GPlatesModel::integer_plate_id_type d_anchor_plate_id;

		boost::optional<GPlatesAppLogic::PointKinematics::PlateLocator> d_plate_locator;
		std::vector<RasterSource> d_raster_sources;

		std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> d_resolved_boundaries;
		std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_to_const_type> d_resolved_networks;

		void
		gather();
	};
}

#endif // GPLATES_GUI_POINTREADOUT_H
