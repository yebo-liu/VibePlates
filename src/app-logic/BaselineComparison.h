/**
 * \file
 * What is different between the loaded plate model and a baseline (another version of it), as issues
 * for the Problems panel.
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
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#ifndef GPLATES_APP_LOGIC_BASELINECOMPARISON_H
#define GPLATES_APP_LOGIC_BASELINECOMPARISON_H

#include <map>
#include <memory>
#include <vector>

#include "BaselineModel.h"
#include "ModelIssues.h"
#include "TopologyHealth.h"


namespace GPlatesAppLogic
{
	/**
	 * Answers "did this change break anything?". With a baseline set, reports at a reconstruction time:
	 *
	 *  - a summary ("Baseline"): problems that are new and fixed, gaps, overlaps and jumps then and now;
	 *  - "New problems" and "Fixed problems": the topology problems (TopologyHealthProvider) that only
	 *    one of the two versions has. A gap or overlap is the same problem if at least half of its area
	 *    is one in the other version too; a jump if it is between the same two lines, or of about the
	 *    same length at the same place;
	 *  - "Changed plates": areas that are on another plate, and plates with another rotation;
	 *  - "Changed lines": boundary lines in use that were added, removed or moved.
	 *
	 * Without a baseline it reports nothing. Both versions are looked at with the application's
	 * anchor plate.
	 */
	class BaselineComparisonProvider :
			public ModelIssueProvider
	{
	public:

		struct Comparison
		{
			std::shared_ptr<const TopologyHealthProvider::Analysis> now;
			std::shared_ptr<const TopologyHealthProvider::Analysis> baseline;

			unsigned int num_new_problems = 0;
			unsigned int num_fixed_problems = 0;
			unsigned int num_moved_plates = 0;
			unsigned int num_added_lines = 0;
			unsigned int num_removed_lines = 0;
			unsigned int num_moved_lines = 0;

			//! Area whose plate ID differs, and as a share of the globe.
			double changed_area_km2 = 0;
			double changed_area_fraction = 0;

			//! Where the lines that were moved or are no longer used are in the baseline.
			std::vector<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> old_lines;

			//! The summary first.
			std::vector<ModelIssue> issues;

			bool
			is_different() const;
		};


		/**
		 * @a topology_health is asked about the loaded model (its results are cached, so share the one
		 * that the Problems panel uses).
		 */
		explicit
		BaselineComparisonProvider(
				const std::shared_ptr<TopologyHealthProvider> &topology_health) :
			d_topology_health(topology_health)
		{  }

		//! Null for no baseline.
		void
		set_baseline(
				const std::shared_ptr<BaselineModel> &baseline);

		const std::shared_ptr<BaselineModel> &
		get_baseline() const
		{
			return d_baseline;
		}

		//! Null if there is no baseline.
		std::shared_ptr<const Comparison>
		compare(
				ApplicationState &application_state,
				double reconstruction_time);

		QString
		name() const override;

		std::vector<ModelIssue>
		collect_issues(
				ApplicationState &application_state,
				double reconstruction_time) override;

		//! Only the times at which something is different.
		std::vector<ModelIssue>
		collect_issues_over_time_range(
				ApplicationState &application_state,
				double begin_time,
				double end_time,
				double time_step) override;

		bool
		supports_time_range_scan() const override
		{
			return static_cast<bool>(d_baseline);
		}

	private:

		std::shared_ptr<TopologyHealthProvider> d_topology_health;
		std::shared_ptr<BaselineModel> d_baseline;

		//! By time (in 1/1000 Myr); an entry is out of date when its @a now is not the current analysis.
		std::map<long long, std::shared_ptr<const Comparison> > d_cache;
	};
}

#endif // GPLATES_APP_LOGIC_BASELINECOMPARISON_H
