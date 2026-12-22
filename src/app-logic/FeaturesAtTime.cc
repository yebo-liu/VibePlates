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

#include "FeaturesAtTime.h"


std::vector<GPlatesModel::FeatureHandle::weak_ref>
GPlatesAppLogic::FeaturesAtTime::get(
		const std::vector<GPlatesModel::FeatureHandle::weak_ref> &features,
		const double &reconstruction_time)
{
	if (!d_valid || d_valid_times.size() != features.size())
	{
		d_valid_times.clear();
		d_valid_times.reserve(features.size());
		for (const GPlatesModel::FeatureHandle::weak_ref &feature : features)
		{
			ReconstructionFeatureProperties properties;
			if (feature.is_valid())
			{
				properties.visit_feature(feature);
			}
			d_valid_times.push_back(properties.get_valid_time());
		}
		d_valid = true;
	}

	std::vector<GPlatesModel::FeatureHandle::weak_ref> features_at_time;
	for (std::size_t n = 0; n < features.size(); ++n)
	{
		if (d_valid_times[n].is_valid_at_recon_time(reconstruction_time))
		{
			features_at_time.push_back(features[n]);
		}
	}
	return features_at_time;
}
