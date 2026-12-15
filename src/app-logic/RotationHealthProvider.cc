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

#include <QFileInfo>

#include "RotationHealthProvider.h"

#include "ApplicationState.h"
#include "FeatureCollectionFileState.h"
#include "Reconstruction.h"
#include "ReconstructionLayerProxy.h"
#include "RotationHealth.h"

#include "file-io/File.h"

#include "model/WeakReferenceCallback.h"


namespace
{
	/**
	 * Sets a flag when the feature collection it is attached to (or a feature in it) changes.
	 */
	class ModifiedCallback :
			public GPlatesModel::WeakReferenceCallback<GPlatesModel::FeatureCollectionHandle>
	{
	public:

		explicit
		ModifiedCallback(
				const std::shared_ptr<bool> &modified) :
			d_modified(modified)
		{  }

		void
		publisher_modified(
				const weak_reference_type &,
				const modified_event_type &) override
		{
			*d_modified = true;
		}

		void
		publisher_added(
				const weak_reference_type &,
				const added_event_type &) override
		{
			*d_modified = true;
		}

		void
		publisher_deactivated(
				const weak_reference_type &,
				const deactivated_event_type &) override
		{
			*d_modified = true;
		}

		void
		publisher_reactivated(
				const weak_reference_type &,
				const reactivated_event_type &) override
		{
			*d_modified = true;
		}

	private:

		std::shared_ptr<bool> d_modified;
	};
}


/**
 * Our own weak reference to a loaded feature collection, owning the callback attached to it
 * (callbacks are not copied with weak references).
 */
struct GPlatesAppLogic::RotationHealthProvider::WatchedFeatureCollection
{
	explicit
	WatchedFeatureCollection(
			const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection_,
			const std::shared_ptr<bool> &modified) :
		feature_collection(feature_collection_)
	{
		feature_collection.attach_callback(new ModifiedCallback(modified));
	}

	GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection;
};


bool
GPlatesAppLogic::RotationHealthProvider::CacheKey::operator==(
		const CacheKey &other) const
{
	return rotation_feature_collections == other.rotation_feature_collections &&
			feature_collections == other.feature_collections &&
			file_paths == other.file_paths &&
			anchor_plate_id == other.anchor_plate_id &&
			extend_total_reconstruction_poles_to_distant_past == other.extend_total_reconstruction_poles_to_distant_past;
}


void
GPlatesAppLogic::RotationHealthProvider::register_provider()
{
	static bool registered = false;
	if (registered)
	{
		return;
	}
	registered = true;

	ModelIssueRegistry::instance().register_provider(
			std::shared_ptr<ModelIssueProvider>(new RotationHealthProvider()));
}


GPlatesAppLogic::RotationHealthProvider::RotationHealthProvider() :
	d_modified(new bool(true)),
	d_have_issues(false)
{
}


QString
GPlatesAppLogic::RotationHealthProvider::name() const
{
	return "Rotation";
}


std::vector<GPlatesAppLogic::ModelIssue>
GPlatesAppLogic::RotationHealthProvider::collect_issues(
		ApplicationState &application_state,
		double reconstruction_time)
{
	// The default reconstruction tree (the one every layer uses unless connected to another).
	const ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
			application_state.get_current_reconstruction().get_default_reconstruction_layer_output();
	const std::vector<GPlatesModel::FeatureCollectionHandle::weak_ref> &rotation_feature_collections =
			reconstruction_layer_proxy->get_current_reconstruction_feature_collections();

	RotationHealth::Input input;
	input.anchor_plate_id = application_state.get_current_anchored_plate_id();
	input.extend_total_reconstruction_poles_to_distant_past =
			reconstruction_layer_proxy->get_current_reconstruction_params()
					.get_extend_total_reconstruction_poles_to_distant_past();

	CacheKey cache_key;
	cache_key.anchor_plate_id = input.anchor_plate_id;
	cache_key.extend_total_reconstruction_poles_to_distant_past =
			input.extend_total_reconstruction_poles_to_distant_past;

	const std::vector<FeatureCollectionFileState::file_reference> loaded_files =
			application_state.get_feature_collection_file_state().get_loaded_files();
	for (const FeatureCollectionFileState::file_reference &file_ref : loaded_files)
	{
		RotationHealth::InputFile input_file;
		input_file.feature_collection = file_ref.get_file().get_feature_collection();
		input_file.file_path = file_ref.get_file().get_file_info().get_qfileinfo().absoluteFilePath();
		input.feature_files.push_back(input_file);

		cache_key.feature_collections.push_back(input_file.feature_collection.handle_ptr());
		cache_key.file_paths.push_back(input_file.file_path);
	}

	for (const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection : rotation_feature_collections)
	{
		RotationHealth::InputFile input_file;
		input_file.feature_collection = feature_collection;
		for (const RotationHealth::InputFile &loaded_file : input.feature_files)
		{
			if (loaded_file.feature_collection.handle_ptr() == feature_collection.handle_ptr())
			{
				input_file.file_path = loaded_file.file_path;
				break;
			}
		}
		input.rotation_files.push_back(input_file);

		cache_key.rotation_feature_collections.push_back(feature_collection.handle_ptr());
	}

	if (d_have_issues && !*d_modified && cache_key == d_cache_key)
	{
		return d_issues;
	}

	// Watch the loaded feature collections for edits (and reloads) from now on.
	d_watched_feature_collections.clear();
	*d_modified = false;
	for (const RotationHealth::InputFile &loaded_file : input.feature_files)
	{
		if (loaded_file.feature_collection.is_valid())
		{
			d_watched_feature_collections.push_back(std::unique_ptr<WatchedFeatureCollection>(
					new WatchedFeatureCollection(loaded_file.feature_collection, d_modified)));
		}
	}

	d_issues = RotationHealth::find_issues(input);
	d_cache_key = cache_key;
	d_have_issues = true;

	return d_issues;
}
