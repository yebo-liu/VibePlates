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

#include <map>
#include <mutex>

#include "TopologyResolveDiagnostics.h"


namespace
{
	//! How many resolves (reconstruct handles) to remember failures for.
	const std::size_t MAX_REMEMBERED_RESOLVES = 512;

	typedef std::map<
			GPlatesAppLogic::ReconstructHandle::type,
			std::vector<GPlatesAppLogic::TopologyResolveDiagnostics::Failure> > failure_map_type;

	std::mutex &
	get_mutex()
	{
		static std::mutex mutex;
		return mutex;
	}

	failure_map_type &
	get_failure_map()
	{
		// Never destroyed, so it outlives anything that might record a failure during shutdown.
		static failure_map_type *failure_map = new failure_map_type();
		return *failure_map;
	}
}


void
GPlatesAppLogic::TopologyResolveDiagnostics::record_failure(
		const ReconstructHandle::type &reconstruct_handle,
		TopologyKind kind,
		const GPlatesModel::FeatureId &feature_id,
		const double &reconstruction_time,
		const std::vector<GPlatesModel::FeatureId> &found_section_feature_ids,
		const std::vector<GPlatesMaths::PointOnSphere> &points,
		bool antipodal_points)
{
	Failure failure;
	failure.kind = kind;
	failure.feature_id = feature_id;
	failure.reconstruction_time = reconstruction_time;
	failure.found_section_feature_ids = found_section_feature_ids;
	failure.points = points;
	failure.antipodal_points = antipodal_points;

	std::lock_guard<std::mutex> lock(get_mutex());

	failure_map_type &failure_map = get_failure_map();
	failure_map[reconstruct_handle].push_back(failure);

	// Handles only increase, so the smallest keys are the oldest resolves.
	while (failure_map.size() > MAX_REMEMBERED_RESOLVES)
	{
		failure_map.erase(failure_map.begin());
	}
}


std::vector<GPlatesAppLogic::TopologyResolveDiagnostics::Failure>
GPlatesAppLogic::TopologyResolveDiagnostics::get_failures(
		const ReconstructHandle::type &reconstruct_handle)
{
	std::lock_guard<std::mutex> lock(get_mutex());

	const failure_map_type &failure_map = get_failure_map();
	failure_map_type::const_iterator iter = failure_map.find(reconstruct_handle);
	if (iter == failure_map.end())
	{
		return std::vector<Failure>();
	}

	return iter->second;
}
