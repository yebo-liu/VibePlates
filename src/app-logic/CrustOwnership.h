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

#ifndef GPLATES_APP_LOGIC_CRUSTOWNERSHIP_H
#define GPLATES_APP_LOGIC_CRUSTOWNERSHIP_H

#include <vector>
#include <boost/optional.hpp>
#include <QString>

#include "ReconstructedFeatureGeometry.h"
#include "ResolvedTopologicalBoundary.h"
#include "ResolvedTopologicalNetwork.h"

#include "maths/PointOnSphere.h"
#include "maths/PolygonOnSphere.h"

#include "model/types.h"


namespace GPlatesAppLogic
{
	/**
	 * Settings of the crust ownership check (the rule of the plate_models topology toolkit's
	 * own.py / owncheck.py: crust on a host plate polygon whose plate moves more than 2 cm/yr
	 * relative to the crust's own plate is on the wrong host).
	 */
	struct CrustOwnershipSettings
	{
		/**
		 * A sample point of crust is on the wrong host if the crust's plate and the host plate
		 * move apart there faster than this (cm/yr) over BOTH 1-Myr stages around the time
		 * (t+1 -> t and t-1 -> t; the smaller rate counts, so a hand-off or merge age that jumps
		 * on one side only does not count). Frame-independent.
		 */
		double rate_threshold_cm_per_yr = 2.0;

		//! Report crust if at least this fraction of its area is on a wrong host...
		double min_wrong_fraction = 0.25;

		//! ...or at least this much of it (km^2; owncheck.py's tolerance, 0.05 Mkm^2).
		double min_wrong_area_km2 = 50000.0;

		/**
		 * Area represented by one sample point (km^2): the samples are the points of one global
		 * equal-area lattice that fall inside the crust (a polygon smaller than this gets one
		 * sample at its centroid).
		 */
		double sample_cell_area_km2 = 5000.0;
	};


	/**
	 * Crust that is (partly) on a plate polygon it does not move with: one crust feature, or the
	 * features with the same name and plate ID (a coastline split into islands, eg).
	 */
	struct CrustOwnershipProblem
	{
		//! Index of the crust's layer (in the layers passed to @a check_crust_ownership).
		unsigned int crust_layer_index = 0;

		//! The largest polygon's feature (and the shared name, if any).
		QString feature_id;
		QString feature_name;
		unsigned int num_polygons = 0;
		GPlatesModel::integer_plate_id_type crust_plate_id = 0;

		//! The wrong host with the most crust of this polygon.
		GPlatesModel::integer_plate_id_type host_plate_id = 0;
		QString host_feature_id;
		QString host_feature_name;

		//! Fraction of the crust's area on a wrong host (any wrong host), in [0, 1].
		double wrong_fraction = 0.0;
		//! Fraction on the main wrong host (@a host_plate_id).
		double host_fraction = 0.0;
		//! Fraction outside every plate polygon (a gap) or inside two or more (an overlap).
		double gap_fraction = 0.0;
		double overlap_fraction = 0.0;

		double crust_area_km2 = 0.0;
		double wrong_area_km2 = 0.0;

		//! Mean relative rate (cm/yr) of the crust's plate and the main wrong host at its samples.
		double mean_rate_cm_per_yr = 0.0;

		//! Centre of the crust on the main wrong host.
		GPlatesMaths::PointOnSphere location = GPlatesMaths::PointOnSphere::north_pole;

		//! The largest reconstructed crust polygon.
		GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon;

		unsigned int num_samples = 0;

		explicit
		CrustOwnershipProblem(
				const GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type &polygon_) :
			polygon(polygon_)
		{  }
	};


	/**
	 * Checks the reconstructed crust polygons of each layer in @a crust_layers (polygons with a
	 * non-zero plate ID; other geometries are ignored) against the resolved plate polygons @a plates at
	 * @a reconstruction_time.
	 *
	 * Sample points fill each crust polygon (a global equal-area lattice). A point inside exactly
	 * one plate polygon is on the wrong host if that plate and the crust's plate move apart faster
	 * than the rate threshold; points in no plate polygon (gap), in two or more (overlap), or inside
	 * a deforming network (@a networks - crust there need not move rigidly with the plate below) are
	 * not counted as wrong. Crust polygons of one layer with the same feature name (or, unnamed, the
	 * same feature) and plate ID are reported together. Returns the crust with at least the minimum
	 * wrong fraction or wrong area, largest wrong area first.
	 */
	std::vector<CrustOwnershipProblem>
	check_crust_ownership(
			const std::vector<std::vector<ReconstructedFeatureGeometry::non_null_ptr_type>> &crust_layers,
			const std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &plates,
			const std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &networks,
			const double &reconstruction_time,
			const CrustOwnershipSettings &settings = CrustOwnershipSettings());
}

#endif // GPLATES_APP_LOGIC_CRUSTOWNERSHIP_H
