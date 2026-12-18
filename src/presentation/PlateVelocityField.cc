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

#include <cmath>
#include <string>
#include <vector>
#include <boost/shared_ptr.hpp>
#include <boost/weak_ptr.hpp>

#include "PlateVelocityField.h"

#include "ViewState.h"
#include "VisualLayer.h"
#include "VisualLayers.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/FeatureCollectionFileIO.h"
#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/ReconstructGraph.h"

#include "file-io/File.h"
#include "file-io/FileInfo.h"

#include "maths/MathsUtils.h"
#include "maths/MultiPointOnSphere.h"
#include "maths/PointOnSphere.h"
#include "maths/UnitVector3D.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"
#include "model/FeatureType.h"
#include "model/Model.h"
#include "model/ModelInterface.h"
#include "model/ModelUtils.h"
#include "model/NotificationGuard.h"
#include "model/PropertyName.h"
#include "model/TopLevelPropertyInline.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlMultiPoint.h"
#include "property-values/GmlTimePeriod.h"
#include "property-values/GpmlPlateId.h"


namespace
{
	//! Marks the in-memory feature collection holding the velocity points.
	const std::string POINTS_TAG = "vibeplates:plate_velocity_points";


	/**
	 * About 4 pi / spacing^2 points spread evenly over the sphere (a Fibonacci lattice).
	 */
	GPlatesMaths::MultiPointOnSphere::non_null_ptr_to_const_type
	create_global_points(
			double spacing_degrees)
	{
		const double spacing = GPlatesMaths::convert_deg_to_rad(spacing_degrees);
		const unsigned int count = static_cast<unsigned int>(4.0 * GPlatesMaths::PI / (spacing * spacing));
		const double golden_angle = GPlatesMaths::PI * (3.0 - std::sqrt(5.0));

		std::vector<GPlatesMaths::PointOnSphere> points;
		points.reserve(count);
		for (unsigned int i = 0; i < count; ++i)
		{
			const double z = 1.0 - (2.0 * i + 1.0) / count;
			const double r = std::sqrt(1.0 - z * z);
			const double phi = golden_angle * i;
			points.push_back(GPlatesMaths::PointOnSphere(
					GPlatesMaths::UnitVector3D(r * std::cos(phi), r * std::sin(phi), z)));
		}
		return GPlatesMaths::MultiPointOnSphere::create(points.begin(), points.end());
	}


	/**
	 * A feature collection (not in the model yet) with one gpml:MeshNode feature holding @a points,
	 * on plate zero and valid at all times - like the Generate Velocity Domain Points dialogs make.
	 */
	GPlatesModel::FeatureCollectionHandle::non_null_ptr_type
	create_points_feature_collection(
			const GPlatesMaths::MultiPointOnSphere::non_null_ptr_to_const_type &points)
	{
		const GPlatesModel::FeatureCollectionHandle::non_null_ptr_type feature_collection =
				GPlatesModel::FeatureCollectionHandle::create();
		feature_collection->tags()[POINTS_TAG] = true;

		const GPlatesModel::FeatureHandle::weak_ref feature = GPlatesModel::FeatureHandle::create(
				feature_collection->reference(),
				GPlatesModel::FeatureType::create_gpml("MeshNode"));

		feature->add(
				GPlatesModel::TopLevelPropertyInline::create(
					GPlatesModel::PropertyName::create_gpml("meshPoints"),
					GPlatesPropertyValues::GmlMultiPoint::create(points)));
		feature->add(
				GPlatesModel::TopLevelPropertyInline::create(
					GPlatesModel::PropertyName::create_gpml("reconstructionPlateId"),
					GPlatesModel::ModelUtils::create_gpml_constant_value(
							GPlatesPropertyValues::GpmlPlateId::create(0))));
		feature->add(
				GPlatesModel::TopLevelPropertyInline::create(
					GPlatesModel::PropertyName::create_gml("validTime"),
					GPlatesModel::ModelUtils::create_gml_time_period(
							GPlatesPropertyValues::GeoTimeInstant::create_distant_past(),
							GPlatesPropertyValues::GeoTimeInstant::create_distant_future())));

		return feature_collection;
	}


	boost::optional<GPlatesAppLogic::FeatureCollectionFileState::file_reference>
	find_points_file(
			GPlatesAppLogic::ApplicationState &application_state)
	{
		const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> files =
				application_state.get_feature_collection_file_state().get_loaded_files();
		for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file : files)
		{
			if (GPlatesPresentation::PlateVelocityField::is_velocity_points_file(file))
			{
				return file;
			}
		}
		return boost::none;
	}


	/**
	 * Is @a layer a velocity layer with @a points_layer as an input?
	 */
	bool
	is_velocity_layer_of(
			const GPlatesAppLogic::Layer &layer,
			const GPlatesAppLogic::Layer &points_layer)
	{
		if (!layer.is_valid() ||
			layer.get_type() != GPlatesAppLogic::LayerTaskType::VELOCITY_FIELD_CALCULATOR)
		{
			return false;
		}
		for (const GPlatesAppLogic::Layer::InputConnection &input : layer.get_all_inputs())
		{
			const boost::optional<GPlatesAppLogic::Layer> input_layer = input.get_input_layer();
			if (input_layer && *input_layer == points_layer)
			{
				return true;
			}
		}
		return false;
	}
}


bool
GPlatesPresentation::PlateVelocityField::is_velocity_points_file(
		const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file)
{
	const GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection =
			file.get_file().get_feature_collection();
	return feature_collection.is_valid() &&
			feature_collection->tags().find(POINTS_TAG) != feature_collection->tags().end();
}


bool
GPlatesPresentation::PlateVelocityField::is_velocity_points_layer(
		const GPlatesAppLogic::Layer &layer)
{
	if (!layer.is_valid() || layer.get_type() != GPlatesAppLogic::LayerTaskType::RECONSTRUCT)
	{
		return false;
	}
	const std::vector<GPlatesAppLogic::Layer::InputConnection> inputs =
			layer.get_channel_inputs(layer.get_main_input_feature_collection_channel());
	for (const GPlatesAppLogic::Layer::InputConnection &input : inputs)
	{
		const boost::optional<GPlatesAppLogic::Layer::InputFile> input_file = input.get_input_file();
		if (input_file && is_velocity_points_file(input_file->get_file()))
		{
			return true;
		}
	}
	return false;
}


bool
GPlatesPresentation::PlateVelocityField::is_shown(
		GPlatesAppLogic::ApplicationState &application_state)
{
	return static_cast<bool>(find_points_file(application_state));
}


bool
GPlatesPresentation::PlateVelocityField::show(
		GPlatesAppLogic::ApplicationState &application_state,
		ViewState &view_state,
		QString *error)
{
	if (is_shown(application_state))
	{
		return true;
	}

	{
		GPlatesModel::ModelInterface model = application_state.get_model_interface();
		GPlatesModel::NotificationGuard model_notification_guard(*model.access_model());
		GPlatesAppLogic::ApplicationState::ScopedReconstructGuard scoped_reconstruct_guard(
				application_state, true/*reconstruct_on_scope_exit*/);
		GPlatesAppLogic::ReconstructGraph::AddOrRemoveLayersGroup add_layers_group(
				application_state.get_reconstruct_graph());
		add_layers_group.begin_add_or_remove_layers();

		// An unnamed file that is registered but never saved. Registering it auto-creates a
		// Reconstruct layer for the points and a Velocity layer connected to the topology layers.
		const GPlatesFileIO::File::non_null_ptr_type file = GPlatesFileIO::File::create_file(
				GPlatesFileIO::FileInfo(),
				create_points_feature_collection(create_global_points(SPACING_DEGREES)));
		const GPlatesAppLogic::FeatureCollectionFileState::file_reference file_ref =
				application_state.get_feature_collection_file_io().create_file(file, false/*save*/);

		// Not something the user edited: no unsaved-changes prompts or title marks for it.
		const GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection =
				file_ref.get_file().get_feature_collection();
		if (feature_collection.is_valid())
		{
			feature_collection->clear_unsaved_changes();
		}

		add_layers_group.end_add_or_remove_layers();
	}

	// Name the two layers and hide the points (only the arrows are wanted).
	bool found_velocity_layer = false;
	VisualLayers &visual_layers = view_state.get_visual_layers();
	for (std::size_t i = 0; i < visual_layers.size(); ++i)
	{
		const boost::shared_ptr<VisualLayer> points_visual_layer = visual_layers.visual_layer_at(i).lock();
		if (!points_visual_layer ||
			!is_velocity_points_layer(points_visual_layer->get_reconstruct_graph_layer()))
		{
			continue;
		}
		const GPlatesAppLogic::Layer points_layer = points_visual_layer->get_reconstruct_graph_layer();
		points_visual_layer->set_custom_name(QString(POINTS_LAYER_NAME));
		points_visual_layer->set_visible(false);

		for (std::size_t j = 0; j < visual_layers.size(); ++j)
		{
			const boost::shared_ptr<VisualLayer> velocity_visual_layer = visual_layers.visual_layer_at(j).lock();
			if (velocity_visual_layer &&
				is_velocity_layer_of(velocity_visual_layer->get_reconstruct_graph_layer(), points_layer))
			{
				velocity_visual_layer->set_custom_name(QString(VELOCITY_LAYER_NAME));
				found_velocity_layer = true;
			}
		}
	}

	if (!found_velocity_layer)
	{
		hide(application_state);
		if (error)
		{
			*error = "No velocity layer was created for the velocity points.";
		}
		return false;
	}
	return true;
}


void
GPlatesPresentation::PlateVelocityField::hide(
		GPlatesAppLogic::ApplicationState &application_state)
{
	// Removing the file removes its layers too.
	while (const boost::optional<GPlatesAppLogic::FeatureCollectionFileState::file_reference> file =
			find_points_file(application_state))
	{
		application_state.get_feature_collection_file_io().unload_file(file.get());
	}
}
