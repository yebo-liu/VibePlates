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

#ifndef GPLATES_APP_LOGIC_TOPOLOGYRESOLVEDIAGNOSTICS_H
#define GPLATES_APP_LOGIC_TOPOLOGYRESOLVEDIAGNOSTICS_H

#include <vector>
#include <boost/cstdint.hpp>  // Needed by Counter64.h (ReconstructHandle.h).

#include "ReconstructHandle.h"

#include "maths/PointOnSphere.h"

#include "model/FeatureId.h"


namespace GPlatesAppLogic
{
	/**
	 * Why topologies gave up: the topology resolvers drop a topological boundary, network or line
	 * that cannot form a geometry (too few points) without telling anyone. They now record each
	 * such failure here, under the reconstruct handle of that resolve, so the topology health
	 * check (TopologyHealth.h) can explain a missing plate.
	 *
	 * Keyed by reconstruct handle (not time) because the layer proxies cache their resolved
	 * topologies: the handle a layer proxy returns with its (possibly cached) topologies is the
	 * handle the failures of that same resolve were recorded under, so the two always agree.
	 * Only the most recent few hundred handles are kept.
	 */
	namespace TopologyResolveDiagnostics
	{
		enum TopologyKind
		{
			BOUNDARY,
			NETWORK,
			LINE
		};

		struct Failure
		{
			TopologyKind kind;

			//! The topological feature that did not resolve.
			GPlatesModel::FeatureId feature_id;

			double reconstruction_time;

			//! The topological sections that exist at the reconstruction time (in topology order).
			std::vector<GPlatesModel::FeatureId> found_section_feature_ids;

			//! The points the resolver had joined (too few for a polygon/polyline).
			std::vector<GPlatesMaths::PointOnSphere> points;

			//! True if the points were rejected because two consecutive points are antipodal.
			bool antipodal_points;
		};


		/**
		 * Called by the topology resolvers when they drop a topology.
		 */
		void
		record_failure(
				const ReconstructHandle::type &reconstruct_handle,
				TopologyKind kind,
				const GPlatesModel::FeatureId &feature_id,
				const double &reconstruction_time,
				const std::vector<GPlatesModel::FeatureId> &found_section_feature_ids,
				const std::vector<GPlatesMaths::PointOnSphere> &points,
				bool antipodal_points);


		/**
		 * The failures recorded by the resolve that produced @a reconstruct_handle
		 * (empty if none, or if that handle is too old to be remembered).
		 */
		std::vector<Failure>
		get_failures(
				const ReconstructHandle::type &reconstruct_handle);
	}
}

#endif // GPLATES_APP_LOGIC_TOPOLOGYRESOLVEDIAGNOSTICS_H
