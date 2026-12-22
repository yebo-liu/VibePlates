/* $Id$ */

/**
 * \file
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

#include <cmath>

#include <QSet>

#include "SavedView.h"

#include "gui/AnimationController.h"
#include "gui/ViewportZoom.h"


namespace
{
	struct ProjectionName
	{
		GPlatesGui::MapProjection::Type type;
		const char *name;
	};

	//! As in the agent command "set_projection".
	const ProjectionName PROJECTION_NAMES[] = {
		{ GPlatesGui::MapProjection::ORTHOGRAPHIC, "orthographic" },
		{ GPlatesGui::MapProjection::RECTANGULAR, "rectangular" },
		{ GPlatesGui::MapProjection::MERCATOR, "mercator" },
		{ GPlatesGui::MapProjection::MOLLWEIDE, "mollweide" },
		{ GPlatesGui::MapProjection::ROBINSON, "robinson" }
	};


	//! Without digits that mean nothing on the screen (and no "-0").
	double
	round_to(
			double value,
			double unit)
	{
		return std::round(value * unit) / unit + 0.0;
	}


	boost::optional<double>
	read_number(
			const QJsonObject &json,
			const QString &key,
			double min,
			double max,
			const QString &description,
			QStringList &warnings)
	{
		if (!json.contains(key))
		{
			return boost::none;
		}
		const double value = json.value(key).toDouble(std::nan(""));
		if (!(value >= min && value <= max))
		{
			warnings.push_back(QString("%1: \"%2\" should be a number from %3 to %4 - ignored.")
					.arg(description, key).arg(min).arg(max));
			return boost::none;
		}
		return value;
	}
}


QJsonObject
GPlatesPresentation::SavedView::to_json() const
{
	QJsonObject json;
	json["name"] = name;
	if (time)
	{
		json["time"] = round_to(time.get(), 1e6);
	}
	if (anchor_plate_id)
	{
		json["anchor_plate_id"] = static_cast<qint64>(anchor_plate_id.get());
	}
	if (projection)
	{
		for (const ProjectionName &projection_name : PROJECTION_NAMES)
		{
			if (projection_name.type == projection.get())
			{
				json["projection"] = projection_name.name;
			}
		}
	}
	if (central_meridian)
	{
		json["central_meridian"] = round_to(central_meridian.get(), 1e4);
	}
	if (latitude && longitude)
	{
		json["lat"] = round_to(latitude.get(), 1e4);
		json["lon"] = round_to(longitude.get(), 1e4);
	}
	if (zoom)
	{
		json["zoom"] = round_to(zoom.get(), 1e2);
	}
	if (rotation)
	{
		json["rotation"] = round_to(rotation.get(), 1e3);
	}
	return json;
}


boost::optional<GPlatesPresentation::SavedView>
GPlatesPresentation::SavedView::from_json(
		const QJsonValue &value,
		const QString &position,
		QStringList &warnings)
{
	if (!value.isObject())
	{
		warnings.push_back(position + ": expected an object - skipped.");
		return boost::none;
	}
	const QJsonObject json = value.toObject();

	SavedView view;
	view.name = json.value("name").toString().trimmed();
	if (view.name.isEmpty())
	{
		warnings.push_back(position + ": a view needs a \"name\" - skipped.");
		return boost::none;
	}
	const QString description = QString("%1 (\"%2\")").arg(position, view.name);

	const QStringList allowed_keys{
			"anchor_plate_id", "central_meridian", "lat", "lon", "name", "projection", "rotation", "time", "zoom"};
	for (const QString &key : json.keys())
	{
		if (!allowed_keys.contains(key))
		{
			warnings.push_back(QString("%1: unrecognised key '%2' (recognised: %3).")
					.arg(description, key, allowed_keys.join(", ")));
		}
	}

	view.time = read_number(json, "time",
			GPlatesGui::AnimationController::min_reconstruction_time(),
			GPlatesGui::AnimationController::max_reconstruction_time(),
			description, warnings);
	view.central_meridian = read_number(json, "central_meridian", -360, 360, description, warnings);
	view.latitude = read_number(json, "lat", -90, 90, description, warnings);
	view.longitude = read_number(json, "lon", -360, 360, description, warnings);
	if (json.contains("lat") != json.contains("lon"))
	{
		warnings.push_back(description + ": \"lat\" and \"lon\" are only used together - ignored.");
	}
	if (!view.latitude || !view.longitude)
	{
		view.latitude = view.longitude = boost::none;
	}
	view.zoom = read_number(json, "zoom",
			GPlatesGui::ViewportZoom::s_min_zoom_percent, GPlatesGui::ViewportZoom::s_max_zoom_percent,
			description, warnings);
	view.rotation = read_number(json, "rotation", -360, 360, description, warnings);

	if (const boost::optional<double> anchor =
			read_number(json, "anchor_plate_id", 0, 4294967295.0, description, warnings))
	{
		if (anchor.get() == std::floor(anchor.get()))
		{
			view.anchor_plate_id = static_cast<GPlatesModel::integer_plate_id_type>(anchor.get());
		}
		else
		{
			warnings.push_back(description + ": \"anchor_plate_id\" should be a whole number - ignored.");
		}
	}

	if (json.contains("projection"))
	{
		const QString name = json.value("projection").toString().trimmed().toLower();
		QStringList names;
		for (const ProjectionName &projection_name : PROJECTION_NAMES)
		{
			names << projection_name.name;
			if (name == projection_name.name)
			{
				view.projection = projection_name.type;
			}
		}
		if (!view.projection)
		{
			warnings.push_back(QString("%1: \"projection\" should be one of %2 - ignored.")
					.arg(description, names.join(", ")));
		}
	}

	if (!view.time && !view.latitude && !view.projection && !view.zoom && !view.anchor_plate_id && !view.rotation)
	{
		warnings.push_back(description + ": nothing to show (no time, position, projection or zoom) - skipped.");
		return boost::none;
	}
	return view;
}


QJsonArray
GPlatesPresentation::saved_views_to_json(
		const std::vector<SavedView> &views)
{
	QJsonArray json;
	for (const SavedView &view : views)
	{
		json.push_back(view.to_json());
	}
	return json;
}


std::vector<GPlatesPresentation::SavedView>
GPlatesPresentation::saved_views_from_json(
		const QJsonValue &json,
		QStringList &warnings)
{
	std::vector<SavedView> views;
	if (json.isUndefined())
	{
		return views;
	}
	if (!json.isArray())
	{
		warnings.push_back("'views' should be an array - ignored.");
		return views;
	}
	const QJsonArray array = json.toArray();
	QSet<QString> names;
	for (int v = 0; v < array.size(); ++v)
	{
		const QString position = QString("views[%1]").arg(v);
		const boost::optional<SavedView> view = SavedView::from_json(array.at(v), position, warnings);
		if (!view)
		{
			continue;
		}
		if (names.contains(view->name))
		{
			warnings.push_back(QString("%1: there is already a view \"%2\" - skipped.").arg(position, view->name));
			continue;
		}
		names.insert(view->name);
		views.push_back(view.get());
	}
	return views;
}
