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

#ifndef GPLATES_APP_LOGIC_MODELISSUES_H
#define GPLATES_APP_LOGIC_MODELISSUES_H

#include <memory>
#include <vector>
#include <boost/optional.hpp>
#include <QObject>
#include <QString>
#include <QStringList>

#include "maths/GeometryOnSphere.h"

#include "model/types.h"


namespace GPlatesAppLogic
{
	class ApplicationState;

	/**
	 * One problem found in the loaded plate model (a topology that fails to resolve, a gap
	 * between plates, a rotation spike, crust on the wrong plate, an agent's review item...).
	 *
	 * Issues are shown in the Problems panel (a tab of the right-hand column); clicking one sets
	 * the reconstruction time, centres the view and focuses the feature, using whichever of the
	 * optional fields are set.
	 */
	struct ModelIssue
	{
		enum Severity
		{
			ERROR,    // the model is broken here (e.g. topology fails to resolve, gap/overlap)
			WARNING,  // probably wrong (e.g. rotation-rate spike, crust on the wrong plate)
			INFO      // worth a look (e.g. review-queue item)
		};

		Severity severity = WARNING;

		/**
		 * Optional id, stable across re-collections and unique within its provider (e.g. a review
		 * item's id). The panel uses it to keep the selection when issues are re-collected, and the
		 * agent channel reports it. Leave empty if there is none.
		 */
		QString id;

		//! Short category shown as a filter, e.g. "Topology", "Rotation", "Crust", "Kinematics", "Review".
		QString category;

		//! One line, e.g. "Plate 701 polygon failed to resolve (2 sections not intersecting)".
		QString title;

		//! Longer text for the tooltip / details area. Optional.
		QString detail;

		//! Reconstruction time (Ma) the issue applies to - the panel jumps there.
		boost::optional<double> time;

		//! Where to centre the view (degrees).
		boost::optional<double> lat;
		boost::optional<double> lon;

		//! Feature to focus, as the feature id string (e.g. "GPlates-1234-...").
		boost::optional<QString> feature_id;

		//! Other features involved (eg, the two lines that do not meet), to recognise the same problem
		//! in another version of the model. Optional.
		QStringList related_feature_ids;

		//! Plate concerned (for display/filtering).
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id;

		//! A size used for sorting, e.g. gap area or rotation rate; with its unit ("km²", "°/Myr").
		boost::optional<double> magnitude;
		QString magnitude_unit;

		//! Optional geometry (present-day or reconstructed at @a time - say which in @a geometry_is_reconstructed)
		//! that the panel highlights on the globe when the issue is selected.
		boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> geometry;
		bool geometry_is_reconstructed = true;
	};


	/**
	 * Something that finds issues in the current model. Providers are registered once (at startup,
	 * by the code that owns them) with @a ModelIssueRegistry and are asked for issues by the
	 * Problems panel.
	 */
	class ModelIssueProvider
	{
	public:
		virtual
		~ModelIssueProvider()
		{  }

		//! Name shown in the panel (e.g. "Topology", "Rotation file").
		virtual
		QString
		name() const = 0;

		/**
		 * Issues at @a reconstruction_time with the current loaded files/layers.
		 *
		 * Called on the GUI thread after each reconstruction while the Problems panel is visible,
		 * so it must be quick (aim < ~200 ms on a full-plate model) - cache per time and invalidate
		 * on model changes, or do the heavy part only in @a collect_issues_over_time_range.
		 */
		virtual
		std::vector<ModelIssue>
		collect_issues(
				ApplicationState &application_state,
				double reconstruction_time) = 0;

		/**
		 * Optional, for a "Scan time range" button: issues at every @a time_step from @a begin_time
		 * to @a end_time (Ma), each with its @a time set. Implementations must NOT change the
		 * application's reconstruction time; compute what they need at other times themselves
		 * (e.g. through the layer proxies, which take a reconstruction time). Return an empty
		 * vector if not supported (the default).
		 *
		 * The panel calls this one time step at a time (@a begin_time == @a end_time) from the GUI
		 * thread, between event-loop turns, so it can show progress and cancel - so each call should
		 * stay short (well under a second). The agent channel's "get_issues" with a "time" calls it
		 * the same way.
		 */
		virtual
		std::vector<ModelIssue>
		collect_issues_over_time_range(
				ApplicationState &application_state,
				double begin_time,
				double end_time,
				double time_step)
		{
			return std::vector<ModelIssue>();
		}

		//! Whether @a collect_issues_over_time_range is implemented.
		virtual
		bool
		supports_time_range_scan() const
		{
			return false;
		}
	};


	/**
	 * Process-wide list of issue providers. The Problems panel listens to @a providers_changed and
	 * @a issues_invalidated.
	 */
	class ModelIssueRegistry :
			public QObject
	{
		Q_OBJECT

	public:

		static
		ModelIssueRegistry &
		instance();

		void
		register_provider(
				std::shared_ptr<ModelIssueProvider> provider);

		const std::vector<std::shared_ptr<ModelIssueProvider>> &
		get_providers() const
		{
			return d_providers;
		}

		/**
		 * A provider (or anything else) calls this when its issues may have changed without a
		 * new reconstruction (e.g. settings changed), so the panel re-collects.
		 */
		void
		invalidate_issues()
		{
			Q_EMIT issues_invalidated();
		}

	Q_SIGNALS:

		void
		providers_changed();

		void
		issues_invalidated();

	private:

		ModelIssueRegistry()
		{  }

		std::vector<std::shared_ptr<ModelIssueProvider>> d_providers;
	};
}

#endif // GPLATES_APP_LOGIC_MODELISSUES_H
