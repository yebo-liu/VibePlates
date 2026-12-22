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

#ifndef GPLATES_APP_LOGIC_TOPOLOGYHEALTH_H
#define GPLATES_APP_LOGIC_TOPOLOGYHEALTH_H

#include <functional>
#include <memory>
#include <utility>
#include <vector>
#include <QString>

#include "ModelIssues.h"
#include "ReconstructHandle.h"
#include "ResolvedTopologicalBoundary.h"
#include "ResolvedTopologicalLine.h"
#include "ResolvedTopologicalNetwork.h"

#include "model/FeatureHandle.h"


namespace GPlatesAppLogic
{
	class ApplicationState;

	/**
	 * Topology health: the acceptance test for a plate model is that the resolved plate polygons
	 * cover the globe exactly once (no gaps, no overlaps) at every age. This provider reports, at a
	 * reconstruction time:
	 *
	 *  - topological plate polygons, networks and lines whose valid time includes the time but that
	 *    did not resolve (the resolvers drop them silently), with the reason when known
	 *    (see TopologyResolveDiagnostics);
	 *  - gaps (no plate polygon) and overlaps (more than one) between the resolved plate polygons
	 *    of the active topology layers, found by sampling the cell centres of a regular lat/lon grid
	 *    (1° by default, as vibeplate's mece_metrics) and grouping adjacent bad cells into regions.
	 *    Plate polygons are all resolved topological boundaries except gpml:TopologicalSlabBoundary
	 *    (flat slabs lie over plates by design). A cell covered by a deforming network is not a gap
	 *    (deforming models leave holes in their plate polygons for the networks);
	 *  - deforming networks that overlap each other (category "Networks").
	 *
	 * Results are cached per reconstruction time and dropped when any topology layer changes
	 * (layer proxy subject tokens), the anchor plate changes or the grid spacing changes.
	 * Other times are computed through the layer proxies, never by changing the application's
	 * reconstruction time.
	 */
	class TopologyHealthProvider :
			public ModelIssueProvider
	{
	public:

		//! A connected group of grid cells covered by no plate polygon (gap) or by several (overlap).
		struct Region
		{
			enum Type
			{
				GAP,
				OVERLAP,
				NETWORK_OVERLAP
			};

			Type type;

			//! Grid cell indices (row * num_columns + column; row 0 is the southernmost).
			std::vector<unsigned int> cells;

			//! Area of the cells (km²).
			double area_km2;

			//! A cell of the region near its centroid (degrees).
			double lat;
			double lon;
		};

		//! Everything found at one reconstruction time.
		struct Analysis
		{
			double reconstruction_time;

			//! Grid cell size (degrees); the grid has 180/spacing rows and 360/spacing columns.
			double grid_spacing_degrees;
			unsigned int num_rows;
			unsigned int num_columns;

			std::vector<Region> regions;

			//! Total area of the cells covered by no plate polygon and no deforming network (km²).
			double gap_area_km2;

			//! Total area of the cells covered by no plate polygon, networks ignored - the definition
			//! used by vibeplate's mece_metrics (km²). Larger than @a gap_area_km2 in models whose
			//! plate polygons leave holes for deforming networks.
			double rigid_gap_area_km2;

			//! Sum over cells of area * (number of plate polygons - 1), so a cell covered three times
			//! counts twice - the definition used by vibeplate's mece_metrics (km²).
			double overlap_area_km2;

			unsigned int num_plate_polygons;
			unsigned int num_networks;
			unsigned int num_failed_topologies;

			//! Places where adjacent sections of a plate polygon do not meet (joined by a straight
			//! "rubber band" longer than 1 km).
			unsigned int num_rubber_band_joins;

			//! Places where lines do not meet and the straight join is at least 50 km ("Jumps" issues):
			//! each place once, however many polygons take it.
			unsigned int num_jumps;

			//! Not on any plate (or on one without a plate ID) - see @a cell_plates.
			enum : long long { NO_PLATE = -1 };

			//! The plate ID at each grid cell: the plate polygon's (the lowest where several overlap),
			//! else the deforming network's, else @a NO_PLATE.
			std::vector<long long> cell_plates;

			//! Wall-clock time spent on this analysis, including any resolving (seconds).
			double compute_seconds;

			std::vector<ModelIssue> issues;

			//! For each issue the index of its gap or overlap in @a regions, or -1.
			std::vector<int> issue_regions;
		};

		//! What the topologies of one layer (or of a model that is not in the layers) resolved to.
		struct ResolvedTopologies
		{
			std::vector<ResolvedTopologicalBoundary::non_null_ptr_type> boundaries;
			std::vector<ResolvedTopologicalLine::non_null_ptr_type> lines;
			std::vector<ResolvedTopologicalNetwork::non_null_ptr_type> networks;

			//! What was resolved, to find the topologies that failed and why (TopologyResolveDiagnostics).
			std::vector<ReconstructHandle::type> reconstruct_handles;
			std::vector<GPlatesModel::FeatureHandle::weak_ref> topological_features;

			//! Whether @a topological_features are networks (else plate polygons and lines).
			bool is_network_layer = false;
		};


		TopologyHealthProvider();

		~TopologyHealthProvider();

		QString
		name() const override;

		std::vector<ModelIssue>
		collect_issues(
				ApplicationState &application_state,
				double reconstruction_time) override;

		/**
		 * Analyses every @a time_step from @a begin_time to @a end_time through the layer proxies.
		 * Each time takes about as long as a reconstruction plus the grid sampling, so a long range
		 * takes a while: events are processed between times so the window stays usable (if the
		 * model changes meanwhile the scan starts again), and callers that want a progress bar can
		 * call this once per time instead (@a begin_time == @a end_time) - there is no per-call
		 * overhead. Returns nothing if a scan is already running. Never changes the application's
		 * reconstruction time.
		 */
		std::vector<ModelIssue>
		collect_issues_over_time_range(
				ApplicationState &application_state,
				double begin_time,
				double end_time,
				double time_step) override;

		bool
		supports_time_range_scan() const override
		{
			return true;
		}


		/**
		 * The analysis at @a reconstruction_time (cached).
		 */
		std::shared_ptr<const Analysis>
		analyse(
				ApplicationState &application_state,
				double reconstruction_time);


		//! The resolved topologies of the active topology layers at @a reconstruction_time.
		std::vector<ResolvedTopologies>
		resolve(
				ApplicationState &application_state,
				double reconstruction_time);

		/**
		 * The same analysis of any resolved topologies (eg, of an earlier version of the model that is
		 * not in the layers - see BaselineModel). Not cached.
		 */
		static
		std::shared_ptr<const Analysis>
		analyse_resolved(
				const std::vector<ResolvedTopologies> &resolved_layers,
				double reconstruction_time,
				double grid_spacing);

		/**
		 * The connected groups of grid cells for which @a in_region is true, largest first, each with an
		 * issue that has its location, area and highlight geometry filled in (nothing else).
		 */
		static
		std::vector<std::pair<Region, ModelIssue> >
		find_cell_regions(
				double grid_spacing,
				const std::function<bool(unsigned int)> &in_region);

		//! "12,400 km²" or "2.35 million km²".
		static
		QString
		format_area(
				double area_km2);

		//! False for flat slabs, which lie over the plates and are not part of the plate partition.
		static
		bool
		is_plate_polygon(
				const ResolvedTopologicalBoundary &boundary);


		/**
		 * Grid cell size in degrees: 1 (default, as vibeplate's mece_metrics) or finer, eg 0.5.
		 * Must divide 180 evenly. Changing it drops the cache and emits
		 * ModelIssueRegistry::issues_invalidated.
		 */
		void
		set_grid_spacing(
				double degrees);

		double
		get_grid_spacing() const;

	private:

		struct Impl;
		std::unique_ptr<Impl> d_impl;
	};
}

#endif // GPLATES_APP_LOGIC_TOPOLOGYHEALTH_H
