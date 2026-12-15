/**
 * \file
 * The Problems panel's "Rotation" issues: checks of the default reconstruction tree's rotation
 * files (see @a RotationHealth), redone only when the loaded files, the anchor plate or a feature
 * change.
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

#ifndef GPLATES_APP_LOGIC_ROTATIONHEALTHPROVIDER_H
#define GPLATES_APP_LOGIC_ROTATIONHEALTHPROVIDER_H

#include <memory>
#include <vector>
#include <QString>
#include <QStringList>

#include "ModelIssues.h"

#include "model/FeatureCollectionHandle.h"
#include "model/types.h"


namespace GPlatesAppLogic
{
	class RotationHealthProvider :
			public ModelIssueProvider
	{
	public:

		/**
		 * Registers the provider with @a ModelIssueRegistry::instance() (only the first call does).
		 */
		static
		void
		register_provider();


		QString
		name() const override;

		/**
		 * The rotation issues (they do not depend on @a reconstruction_time: each has the time it
		 * applies to). Cached - the checks run again only after a change to the loaded files, the
		 * default reconstruction tree, the anchor plate or any loaded feature.
		 */
		std::vector<ModelIssue>
		collect_issues(
				ApplicationState &application_state,
				double reconstruction_time) override;

	private:

		struct WatchedFeatureCollection;

		//! What the cached issues were computed from (feature collections, files, anchor, option).
		struct CacheKey
		{
			std::vector<const GPlatesModel::FeatureCollectionHandle *> rotation_feature_collections;
			std::vector<const GPlatesModel::FeatureCollectionHandle *> feature_collections;
			QStringList file_paths;
			GPlatesModel::integer_plate_id_type anchor_plate_id = 0;
			bool extend_total_reconstruction_poles_to_distant_past = false;

			bool
			operator==(
					const CacheKey &other) const;
		};

		RotationHealthProvider();

		//! Set by the callbacks attached to the loaded feature collections when one is modified.
		std::shared_ptr<bool> d_modified;
		std::vector<std::unique_ptr<WatchedFeatureCollection>> d_watched_feature_collections;

		bool d_have_issues;
		CacheKey d_cache_key;
		std::vector<ModelIssue> d_issues;
	};
}

#endif // GPLATES_APP_LOGIC_ROTATIONHEALTHPROVIDER_H
