/**
 * Copyright (C) 2026 The University of Sydney, Australia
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

#include "TpwLayerTask.h"

#include "LayerProxyUtils.h"
#include "ReconstructLayerProxy.h"


GPlatesAppLogic::TpwLayerTask::TpwLayerTask() :
	d_layer_params(TpwLayerParams::create()),
	d_tpw_layer_proxy(TpwLayerProxy::create())
{
	QObject::connect(
			d_layer_params.get(),
			SIGNAL(modified_tpw_params(GPlatesAppLogic::TpwLayerParams &)),
			this,
			SLOT(handle_tpw_params_modified(GPlatesAppLogic::TpwLayerParams &)));

	// Push the initial params into the proxy so the two stay in sync.
	d_tpw_layer_proxy->set_current_tpw_params(d_layer_params->get_tpw_params());
}


boost::shared_ptr<GPlatesAppLogic::TpwLayerTask>
GPlatesAppLogic::TpwLayerTask::create_layer_task()
{
	return boost::shared_ptr<TpwLayerTask>(new TpwLayerTask());
}


std::vector<GPlatesAppLogic::LayerInputChannelType>
GPlatesAppLogic::TpwLayerTask::get_input_channel_types() const
{
	std::vector<LayerInputChannelType> input_channel_types;

	// One channel: the continent polygon Reconstruct layers (multiple allowed).
	// Each connected ReconstructLayer brings its own rotation tree along.
	input_channel_types.push_back(
			LayerInputChannelType(
					LayerInputChannelName::TPW_CONTINENT_LAYERS,
					LayerInputChannelType::MULTIPLE_DATAS_IN_CHANNEL,
					LayerTaskType::RECONSTRUCT));

	return input_channel_types;
}


GPlatesAppLogic::LayerInputChannelName::Type
GPlatesAppLogic::TpwLayerTask::get_main_input_feature_collection_channel() const
{
	// We accept no input feature collections directly; all data is pulled
	// from other layers' outputs.
	return LayerInputChannelName::UNUSED;
}


void
GPlatesAppLogic::TpwLayerTask::add_input_layer_proxy_connection(
		LayerInputChannelName::Type input_channel_name,
		const LayerProxy::non_null_ptr_type &layer_proxy)
{
	if (input_channel_name != LayerInputChannelName::TPW_CONTINENT_LAYERS)
	{
		return;
	}

	boost::optional<ReconstructLayerProxy *> domain_reconstruct_layer_proxy =
			LayerProxyUtils::get_layer_proxy_derived_type<ReconstructLayerProxy>(layer_proxy);
	if (domain_reconstruct_layer_proxy)
	{
		d_tpw_layer_proxy->add_domain_reconstruct_layer_proxy(
				GPlatesUtils::get_non_null_pointer(domain_reconstruct_layer_proxy.get()));
	}
}


void
GPlatesAppLogic::TpwLayerTask::remove_input_layer_proxy_connection(
		LayerInputChannelName::Type input_channel_name,
		const LayerProxy::non_null_ptr_type &layer_proxy)
{
	if (input_channel_name != LayerInputChannelName::TPW_CONTINENT_LAYERS)
	{
		return;
	}

	boost::optional<ReconstructLayerProxy *> domain_reconstruct_layer_proxy =
			LayerProxyUtils::get_layer_proxy_derived_type<ReconstructLayerProxy>(layer_proxy);
	if (domain_reconstruct_layer_proxy)
	{
		d_tpw_layer_proxy->remove_domain_reconstruct_layer_proxy(
				GPlatesUtils::get_non_null_pointer(domain_reconstruct_layer_proxy.get()));
	}
}


void
GPlatesAppLogic::TpwLayerTask::update(
		const Reconstruction::non_null_ptr_type &reconstruction)
{
	d_tpw_layer_proxy->set_current_reconstruction_time(reconstruction->get_reconstruction_time());
	d_tpw_layer_proxy->set_current_anchor_plate_id(reconstruction->get_anchor_plate_id());
}


GPlatesAppLogic::LayerProxy::non_null_ptr_type
GPlatesAppLogic::TpwLayerTask::get_layer_proxy()
{
	return d_tpw_layer_proxy;
}


void
GPlatesAppLogic::TpwLayerTask::handle_tpw_params_modified(
		TpwLayerParams &layer_params)
{
	d_tpw_layer_proxy->set_current_tpw_params(layer_params.get_tpw_params());
}
