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

#ifndef GPLATES_APP_LOGIC_TPWLAYERTASK_H
#define GPLATES_APP_LOGIC_TPWLAYERTASK_H

#include <boost/shared_ptr.hpp>
#include <QObject>

#include "LayerTask.h"
#include "TpwLayerParams.h"
#include "TpwLayerProxy.h"

#include "model/FeatureCollectionHandle.h"


namespace GPlatesAppLogic
{
	/**
	 * Layer task that runs the per-frame True Polar Wander computation on a set
	 * of continent polygon layers. Conceptually parallel to the velocity-field
	 * calculator layer task: it has no input files of its own and pulls its
	 * domain data from upstream Reconstruct layers.
	 */
	class TpwLayerTask :
			public QObject,
			public LayerTask
	{
		Q_OBJECT

	public:

		// The TPW layer is added explicitly by the user via the "Add Layer"
		// dialog. It does not auto-create from any file type.
		static
		bool
		can_process_feature_collection(
				const GPlatesModel::FeatureCollectionHandle::const_weak_ref &/*feature_collection*/)
		{
			return false;
		}

		static
		boost::shared_ptr<TpwLayerTask>
		create_layer_task();


		virtual
		LayerTaskType::Type
		get_layer_type() const
		{
			return LayerTaskType::TRUE_POLAR_WANDER;
		}

		virtual
		std::vector<LayerInputChannelType>
		get_input_channel_types() const;

		virtual
		LayerInputChannelName::Type
		get_main_input_feature_collection_channel() const;

		virtual
		void
		activate(
				bool /*active*/)
		{  }

		virtual
		void
		add_input_file_connection(
				LayerInputChannelName::Type /*input_channel_name*/,
				const GPlatesModel::FeatureCollectionHandle::weak_ref &/*feature_collection*/)
		{  }

		virtual
		void
		remove_input_file_connection(
				LayerInputChannelName::Type /*input_channel_name*/,
				const GPlatesModel::FeatureCollectionHandle::weak_ref &/*feature_collection*/)
		{  }

		virtual
		void
		modified_input_file(
				LayerInputChannelName::Type /*input_channel_name*/,
				const GPlatesModel::FeatureCollectionHandle::weak_ref &/*feature_collection*/)
		{  }

		virtual
		void
		add_input_layer_proxy_connection(
				LayerInputChannelName::Type input_channel_name,
				const LayerProxy::non_null_ptr_type &layer_proxy);

		virtual
		void
		remove_input_layer_proxy_connection(
				LayerInputChannelName::Type input_channel_name,
				const LayerProxy::non_null_ptr_type &layer_proxy);

		virtual
		void
		update(
				const Reconstruction::non_null_ptr_type &reconstruction);

		virtual
		LayerProxy::non_null_ptr_type
		get_layer_proxy();

		virtual
		LayerParams::non_null_ptr_type
		get_layer_params()
		{
			return d_layer_params;
		}

	private Q_SLOTS:

		void
		handle_tpw_params_modified(
				GPlatesAppLogic::TpwLayerParams &layer_params);

	private:

		TpwLayerParams::non_null_ptr_type d_layer_params;
		TpwLayerProxy::non_null_ptr_type d_tpw_layer_proxy;

		TpwLayerTask();
	};
}

#endif // GPLATES_APP_LOGIC_TPWLAYERTASK_H
