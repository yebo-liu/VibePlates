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

#ifndef GPLATES_GUI_POLEFITMODEL_H
#define GPLATES_GUI_POLEFITMODEL_H

#include <vector>
#include <boost/optional.hpp>
#include <QObject>
#include <QString>

#include "app-logic/PoleFit.h"
#include "app-logic/ReconstructionLayerProxy.h"

#include "model/types.h"

#include "utils/SubjectObserverToken.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesPresentation
{
	class ViewState;
}


namespace GPlatesGui
{
	/**
	 * The paleomagnetic poles (gpml:VirtualGeomagneticPole features) of the visible, active
	 * reconstruct layers and the model's fit to each (see @a GPlatesAppLogic::PoleFit).
	 *
	 * Misfits do not depend on the reconstruction time, so @a update only recomputes when the
	 * anchor plate, the visible pole layers, their features or their rotations have changed
	 * (checked cheaply with the layer proxies' subject tokens).
	 *
	 * Also registers a Problems-panel provider (category "Paleomag") listing poles the model misses
	 * by more than 2 x A95.
	 */
	class PoleFitModel :
			public QObject
	{
		Q_OBJECT

	public:

		struct Row
		{
			GPlatesAppLogic::PoleFit::Pole pole;
			GPlatesAppLogic::PoleFit::Fit fit;

			//! Name of the layer the pole was found in.
			QString layer_name;

			//! The rotations the pole layer reconstructs with.
			GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy;
		};


		PoleFitModel(
				GPlatesAppLogic::ApplicationState &application_state,
				GPlatesPresentation::ViewState &view_state,
				QObject *parent_ = NULL);


		/**
		 * Recomputes the rows if anything they depend on changed since the last call.
		 * Returns true (and emits @a rows_changed) if it recomputed; then, if
		 * @a notify_issue_registry, also tells the Problems panel to re-collect.
		 */
		bool
		update(
				bool notify_issue_registry = true);

		//! Forces a recompute on the next @a update.
		void
		invalidate()
		{
			d_up_to_date = false;
		}

		const std::vector<Row> &
		get_rows() const
		{
			return d_rows;
		}

		//! The anchor plate the rows were computed in.
		GPlatesModel::integer_plate_id_type
		get_anchor_plate_id() const
		{
			return d_anchor_plate_id;
		}

		/**
		 * Whether a pole may be compared with whichever geographic pole is closer (for compilations
		 * that mix normal and reversed poles). Saved in the user's settings.
		 */
		bool
		get_either_pole() const
		{
			return d_either_pole;
		}

		void
		set_either_pole(
				bool either_pole);

		/**
		 * The rotations for @a plate_id's model APWP: those of the layer holding the plate's poles,
		 * else the default reconstruction tree layer.
		 */
		GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type
		get_reconstruction_layer_proxy(
				boost::optional<GPlatesModel::integer_plate_id_type> plate_id);

		//! Number of times the rows have been recomputed (changes whenever the rows change).
		unsigned int
		get_generation() const
		{
			return d_generation;
		}

		//! How long the last recompute took.
		double
		get_last_recompute_milliseconds() const
		{
			return d_last_recompute_milliseconds;
		}

	Q_SIGNALS:

		void
		rows_changed();

	private:

		struct LayerState
		{
			const void *reconstruct_layer_proxy;
			GPlatesUtils::ObserverToken features_token;
			const void *reconstruction_layer_proxy;
			GPlatesUtils::ObserverToken rotations_token;
		};

		bool
		is_up_to_date();

		void
		recompute();


		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesPresentation::ViewState &d_view_state;

		std::vector<Row> d_rows;
		GPlatesModel::integer_plate_id_type d_anchor_plate_id;
		bool d_either_pole;

		std::vector<LayerState> d_layer_states;
		bool d_up_to_date;
		unsigned int d_generation;
		double d_last_recompute_milliseconds;
		bool d_updating;
	};
}

#endif // GPLATES_GUI_POLEFITMODEL_H
