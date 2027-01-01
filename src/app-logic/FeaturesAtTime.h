/**
 * \file
 * Remembers when each of a list of features exists, to pick the ones at a time quickly.
 *
 * A full-plate model has thousands of topological features, each for a few million years, and only
 * a few dozen exist at any one time. Visiting all of them at every time step just to find that out
 * took nearly half of the reconstruction of a model with about 4,000 of them.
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

#ifndef GPLATES_APP_LOGIC_FEATURESATTIME_H
#define GPLATES_APP_LOGIC_FEATURESATTIME_H

#include <vector>

#include "ReconstructionFeatureProperties.h"

#include "model/FeatureHandle.h"


namespace GPlatesAppLogic
{
	class FeaturesAtTime
	{
	public:

		FeaturesAtTime() :
			d_valid(false)
		{  }

		//! Forgets everything - call whenever the features (or any of their properties) change.
		void
		invalidate()
		{
			d_valid = false;
			d_valid_times.clear();
		}

		/**
		 * The features of @a features that exist at @a reconstruction_time, in the same order.
		 *
		 * The test is ReconstructionFeatureProperties::is_feature_defined_at_recon_time (a feature
		 * without a valid time always exists), the same test the topology resolvers make.
		 *
		 * @a features must be the same list on every call until @a invalidate is called.
		 */
		std::vector<GPlatesModel::FeatureHandle::weak_ref>
		get(
				const std::vector<GPlatesModel::FeatureHandle::weak_ref> &features,
				const double &reconstruction_time);

	private:

		bool d_valid;

		//! The valid time of each feature.
		std::vector<ReconstructionFeatureProperties::TimePeriod> d_valid_times;
	};
}

#endif // GPLATES_APP_LOGIC_FEATURESATTIME_H
