/* $Id$ */

/**
 * \file
 * A view that was given a name: time, reference frame, projection, position and zoom.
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
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#ifndef GPLATES_PRESENTATION_SAVEDVIEW_H
#define GPLATES_PRESENTATION_SAVEDVIEW_H

#include <vector>
#include <boost/optional.hpp>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "gui/MapProjection.h"

#include "model/types.h"


namespace GPlatesPresentation
{
	/**
	 * A named view of the model. Kept by the session (@a SessionManagement) and in '.vproj' projects ("views").
	 *
	 * In JSON (only "name" and a position or a time are needed):
	 *
	 *   {"name": "Nazca trench", "time": 50, "anchor_plate_id": 0, "projection": "orthographic",
	 *    "lat": -20, "lon": -75, "zoom": 300, "rotation": 0, "central_meridian": 0}
	 *
	 * Whatever is left out stays as it is when the view is shown.
	 */
	struct SavedView
	{
		QString name;
		boost::optional<double> time;
		boost::optional<GPlatesModel::integer_plate_id_type> anchor_plate_id;
		boost::optional<GPlatesGui::MapProjection::Type> projection;
		//! Of map projections.
		boost::optional<double> central_meridian;
		//! The position in the centre of the view (both or none).
		boost::optional<double> latitude, longitude;
		//! Percent.
		boost::optional<double> zoom;
		//! Of the picture about its centre, degrees (0 = north is up in the centre of the globe, or the map is upright).
		boost::optional<double> rotation;


		QJsonObject
		to_json() const;

		/**
		 * Returns none (with a warning) if there is no name or nothing to show. Other values that make no sense
		 * are left out, with a warning.
		 */
		static
		boost::optional<SavedView>
		from_json(
				const QJsonValue &json,
				const QString &description,
				QStringList &warnings);
	};


	QJsonArray
	saved_views_to_json(
			const std::vector<SavedView> &views);

	/**
	 * The views of an array, without those that cannot be read or have the name of an earlier one (with warnings).
	 */
	std::vector<SavedView>
	saved_views_from_json(
			const QJsonValue &json,
			QStringList &warnings);
}

#endif // GPLATES_PRESENTATION_SAVEDVIEW_H
