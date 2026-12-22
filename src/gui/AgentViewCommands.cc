/* $Id$ */

/**
 * \file
 * $Revision$
 * $Date$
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

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>
#include <boost/optional.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonValue>
#include <QSize>

#include "AgentViewCommands.h"

#include "AnimationController.h"
#include "Colour.h"
#include "FeatureFocus.h"
#include "FileIOFeedback.h"
#include "LoadedFileWatcher.h"
#include "MapProjection.h"
#include "ViewportProjection.h"
#include "ViewportZoom.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/Reconstruction.h"
#include "app-logic/ReconstructionGeometryUtils.h"
#include "app-logic/ReconstructionGeometryVisitor.h"
#include "app-logic/ReconstructionLayerProxy.h"
#include "app-logic/ReconstructionTree.h"
#include "app-logic/ReconstructedFeatureGeometry.h"
#include "app-logic/ResolvedTopologicalBoundary.h"
#include "app-logic/ResolvedTopologicalLine.h"
#include "app-logic/ResolvedTopologicalNetwork.h"

#include "file-io/File.h"
#include "file-io/FileInfo.h"

#include "maths/ConstGeometryOnSphereVisitor.h"
#include "maths/LatLonPoint.h"
#include "maths/MultiPointOnSphere.h"
#include "maths/PointOnSphere.h"
#include "maths/PolygonOnSphere.h"
#include "maths/PolylineOnSphere.h"
#include "maths/Vector3D.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "presentation/ViewState.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlTimePeriod.h"
#include "property-values/XsString.h"

#include "qt-widgets/AgentPresence.h"
#include "qt-widgets/GlobeAndMapWidget.h"
#include "qt-widgets/GlobeCanvas.h"
#include "qt-widgets/ReconstructionViewWidget.h"
#include "qt-widgets/SceneView.h"
#include "qt-widgets/ViewportWindow.h"

#include "view-operations/RenderedGeometryCollection.h"
#include "view-operations/RenderedGeometryUtils.h"


namespace
{
	//! Largest screenshot side, in pixels (the renderer tiles, but keep files sane).
	const int MAX_SCREENSHOT_SIDE = 8192;


	bool
	is_whole_number(
			double value)
	{
		return !(value - std::floor(value) > 0.0);
	}


	void
	fail(
			QJsonObject &result,
			const QString &error)
	{
		result["ok"] = false;
		result["error"] = error;
	}


	QJsonArray
	to_json_array(
			const QStringList &strings)
	{
		QJsonArray array;
		for (const QString &string : strings)
		{
			array.push_back(string);
		}
		return array;
	}


	/**
	 * Reads a number from @a command. Returns boost::none if the key is absent; sets @a error
	 * (and returns boost::none) if it is present but not a number.
	 */
	boost::optional<double>
	read_number(
			const QJsonObject &command,
			const QString &key,
			QString &error)
	{
		if (!command.contains(key) || command.value(key).isNull())
		{
			return boost::none;
		}
		const QJsonValue value = command.value(key);
		if (!value.isDouble() || !std::isfinite(value.toDouble()))
		{
			error = QString("\"%1\" must be a number.").arg(key);
			return boost::none;
		}
		return value.toDouble();
	}


	QString
	projection_name(
			GPlatesGui::MapProjection::Type projection_type)
	{
		switch (projection_type)
		{
		case GPlatesGui::MapProjection::ORTHOGRAPHIC:
			return "orthographic";
		case GPlatesGui::MapProjection::RECTANGULAR:
			return "rectangular";
		case GPlatesGui::MapProjection::MERCATOR:
			return "mercator";
		case GPlatesGui::MapProjection::MOLLWEIDE:
			return "mollweide";
		case GPlatesGui::MapProjection::ROBINSON:
			return "robinson";
		default:
			break;
		}
		return "unknown";
	}


	QJsonValue
	geo_time_to_json(
			const GPlatesPropertyValues::GeoTimeInstant &time)
	{
		if (time.is_distant_past())
		{
			return QString("distant past");
		}
		if (time.is_distant_future())
		{
			return QString("distant future");
		}
		return time.value();
	}


	/**
	 * A feature's gml:validTime as {"begin": .., "end": ..} ("distant past"/"distant future"
	 * for unbounded ends), or null if it has none.
	 */
	QJsonValue
	valid_time_to_json(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		static const GPlatesModel::PropertyName GML_VALID_TIME =
				GPlatesModel::PropertyName::create_gml("validTime");
		boost::optional<GPlatesPropertyValues::GmlTimePeriod::non_null_ptr_to_const_type> valid_time =
				GPlatesModel::get_property_value<GPlatesPropertyValues::GmlTimePeriod>(
						feature, GML_VALID_TIME);
		if (!valid_time)
		{
			return QJsonValue();
		}
		QJsonObject json;
		json["begin"] = geo_time_to_json(valid_time.get()->begin()->get_time_position());
		json["end"] = geo_time_to_json(valid_time.get()->end()->get_time_position());
		return json;
	}


	QJsonObject
	lat_lon_to_json(
			const GPlatesMaths::LatLonPoint &llp)
	{
		QJsonObject json;
		json["lat"] = llp.latitude();
		json["lon"] = llp.longitude();
		return json;
	}


	/**
	 * Accumulates a weighted mean position of geometries on the sphere (polygons weighted by
	 * area, other geometries by 1), to centre the view on one or more geometries.
	 */
	class CentroidAccumulator :
			public GPlatesMaths::ConstGeometryOnSphereVisitor
	{
	public:

		CentroidAccumulator() :
			d_x(0), d_y(0), d_z(0),
			d_count(0),
			d_last_geometry_is_polygon(false)
		{  }

		void
		add(
				const GPlatesMaths::GeometryOnSphere &geometry)
		{
			d_last_geometry_is_polygon = false;
			geometry.accept_visitor(*this);
		}

		bool
		last_geometry_is_polygon() const
		{
			return d_last_geometry_is_polygon;
		}

		unsigned int
		count() const
		{
			return d_count;
		}

		boost::optional<GPlatesMaths::LatLonPoint>
		get_centre() const
		{
			if (d_count == 0)
			{
				return boost::none;
			}

			const double length = std::sqrt(d_x * d_x + d_y * d_y + d_z * d_z);
			if (length < 1e-9)
			{
				// Geometries spread evenly around the globe (eg, a global polygon) - fall back to
				// the first one's centroid.
				return GPlatesMaths::make_lat_lon_point(GPlatesMaths::PointOnSphere(d_first.get()));
			}

			return GPlatesMaths::make_lat_lon_point(
					GPlatesMaths::PointOnSphere(
							GPlatesMaths::Vector3D(d_x / length, d_y / length, d_z / length).get_normalisation()));
		}

		void
		visit_multi_point_on_sphere(
				GPlatesMaths::MultiPointOnSphere::non_null_ptr_to_const_type multi_point_on_sphere) override
		{
			accumulate(multi_point_on_sphere->get_centroid(), 1.0);
		}

		void
		visit_point_on_sphere(
				GPlatesMaths::PointGeometryOnSphere::non_null_ptr_to_const_type point_on_sphere) override
		{
			accumulate(point_on_sphere->position().position_vector(), 1.0);
		}

		void
		visit_polygon_on_sphere(
				GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon_on_sphere) override
		{
			d_last_geometry_is_polygon = true;
			accumulate(polygon_on_sphere->get_interior_centroid(), polygon_on_sphere->get_area().dval());
		}

		void
		visit_polyline_on_sphere(
				GPlatesMaths::PolylineOnSphere::non_null_ptr_to_const_type polyline_on_sphere) override
		{
			accumulate(polyline_on_sphere->get_centroid(), 1.0);
		}

	private:

		void
		accumulate(
				const GPlatesMaths::UnitVector3D &centroid,
				double weight)
		{
			if (!d_first)
			{
				d_first = centroid;
			}
			d_x += weight * centroid.x().dval();
			d_y += weight * centroid.y().dval();
			d_z += weight * centroid.z().dval();
			++d_count;
		}

		double d_x, d_y, d_z;
		unsigned int d_count;
		boost::optional<GPlatesMaths::UnitVector3D> d_first;
		bool d_last_geometry_is_polygon;
	};


	/**
	 * Gets the (reconstructed or resolved) geometry of a reconstruction geometry, and whether it
	 * is a topological plate polygon (a resolved boundary or the boundary of a network).
	 */
	class GetGeometry :
			public GPlatesAppLogic::ConstReconstructionGeometryVisitor
	{
	public:

		// Bring base class visit methods into scope of current class.
		using GPlatesAppLogic::ConstReconstructionGeometryVisitor::visit;

		GetGeometry() :
			d_is_topological_polygon(false)
		{  }

		boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> geometry;

		bool
		is_topological_polygon() const
		{
			return d_is_topological_polygon;
		}

		void
		visit(
				const GPlatesUtils::non_null_intrusive_ptr<reconstructed_feature_geometry_type> &rfg) override
		{
			geometry = rfg->reconstructed_geometry();
		}

		void
		visit(
				const GPlatesUtils::non_null_intrusive_ptr<resolved_topological_boundary_type> &rtb) override
		{
			geometry = rtb->resolved_topology_geometry();
			d_is_topological_polygon = true;
		}

		void
		visit(
				const GPlatesUtils::non_null_intrusive_ptr<resolved_topological_line_type> &rtl) override
		{
			geometry = rtl->resolved_topology_geometry();
		}

		void
		visit(
				const GPlatesUtils::non_null_intrusive_ptr<resolved_topological_network_type> &rtn) override
		{
			geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(rtn->boundary_polygon());
			d_is_topological_polygon = true;
		}

	private:

		bool d_is_topological_polygon;
	};


	/**
	 * Zooms (if @a zoom_percent) and then centres the active view (globe or map) on @a centre.
	 */
	void
	centre_view(
			GPlatesQtWidgets::ViewportWindow &viewport_window,
			const GPlatesMaths::LatLonPoint &centre,
			const boost::optional<double> &zoom_percent)
	{
		if (zoom_percent)
		{
			viewport_window.get_view_state().get_viewport_zoom().set_zoom_percent(zoom_percent.get());
		}
		viewport_window.reconstruction_view_widget().active_view().set_camera_viewpoint(centre);
	}


	/**
	 * Finds a loaded feature by its feature ID.
	 */
	GPlatesModel::FeatureHandle::weak_ref
	find_feature(
			GPlatesAppLogic::ApplicationState &application_state,
			const QString &feature_id)
	{
		const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> files =
				application_state.get_feature_collection_file_state().get_loaded_files();
		for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file_ref : files)
		{
			GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection =
					file_ref.get_file().get_feature_collection();
			if (!feature_collection.is_valid())
			{
				continue;
			}
			for (GPlatesModel::FeatureCollectionHandle::iterator iter = feature_collection->begin();
				iter != feature_collection->end();
				++iter)
			{
				if ((*iter)->feature_id().get().qstring() == feature_id)
				{
					return (*iter)->reference();
				}
			}
		}
		return GPlatesModel::FeatureHandle::weak_ref();
	}


	/**
	 * Steps the reconstruction time from "from" to "to" (Ma) by "step" (Myr) and reports how long
	 * each step took: "ms" is the reconstruction with everything that follows it on the same call
	 * (layers, topologies, rendered geometries, panels), "ms_with_paint" adds the repaint. The time
	 * is put back afterwards. For measuring speed.
	 */
	void
	execute_benchmark(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		const double from = command.value("from").toDouble(-1);
		const double to = command.value("to").toDouble(-1);
		const double step = std::fabs(command.value("step").toDouble(1));
		if (from < 0 || to < 0 || step < 1e-3 || std::fabs(to - from) / step > 5000)
		{
			fail(result, "benchmark needs \"from\" and \"to\" (Ma), and optionally \"step\" (Myr; at most 5000 steps).");
			return;
		}

		GPlatesGui::AnimationController &controller = viewport_window.get_view_state().get_animation_controller();
		const double original_time = viewport_window.get_application_state().get_current_reconstruction_time();
		const bool paint = command.value("paint").toBool(true);

		std::vector<double> reconstruct_ms, total_ms;
		const int num_steps = static_cast<int>(std::floor(std::fabs(to - from) / step + 1e-6));
		for (int n = 0; n <= num_steps; ++n)
		{
			QElapsedTimer timer;
			timer.start();
			controller.set_view_time(from + (to >= from ? n * step : -n * step));
			reconstruct_ms.push_back(timer.nsecsElapsed() / 1e6);
			if (paint)
			{
				viewport_window.reconstruction_view_widget().active_view().update_canvas();
				QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
			}
			total_ms.push_back(timer.nsecsElapsed() / 1e6);
		}
		controller.set_view_time(original_time);

		const auto median = [](std::vector<double> values)
		{
			std::sort(values.begin(), values.end());
			return std::round(values[values.size() / 2] * 100) / 100;
		};
		const auto mean = [](const std::vector<double> &values)
		{
			return std::round(std::accumulate(values.begin(), values.end(), 0.0) / values.size() * 100) / 100;
		};
		result["ok"] = true;
		result["steps"] = static_cast<int>(reconstruct_ms.size());
		result["median_ms"] = median(reconstruct_ms);
		result["mean_ms"] = mean(reconstruct_ms);
		result["max_ms"] = *std::max_element(reconstruct_ms.begin(), reconstruct_ms.end());
		if (paint)
		{
			result["median_ms_with_paint"] = median(total_ms);
			result["mean_ms_with_paint"] = mean(total_ms);
		}
	}


	void
	execute_set_time(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		QString error;
		const boost::optional<double> time = read_number(command, "time", error);
		if (!time)
		{
			fail(result, error.isEmpty() ? "set_time needs \"time\" (Ma, a number)." : error);
			return;
		}
		const double min_time = GPlatesGui::AnimationController::min_reconstruction_time();
		const double max_time = GPlatesGui::AnimationController::max_reconstruction_time();
		if (time.get() < min_time || time.get() > max_time)
		{
			fail(result, QString("\"time\" must be between %1 and %2 Ma (got %3).")
					.arg(min_time).arg(max_time).arg(time.get()));
			return;
		}

		viewport_window.get_view_state().get_animation_controller().set_view_time(time.get());

		result["ok"] = true;
		result["reconstruction_time"] =
				viewport_window.get_application_state().get_current_reconstruction_time();
	}


	void
	execute_set_anchor(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		QString error;
		const boost::optional<double> plate_id = read_number(command, "plate_id", error);
		if (!plate_id)
		{
			fail(result, error.isEmpty() ? "set_anchor needs \"plate_id\" (a whole number)." : error);
			return;
		}
		if (plate_id.get() < 0 || plate_id.get() > 4294967295.0 ||
			!is_whole_number(plate_id.get()))
		{
			fail(result, QString("\"plate_id\" must be a non-negative whole number (got %1).")
					.arg(plate_id.get()));
			return;
		}

		GPlatesAppLogic::ApplicationState &application_state = viewport_window.get_application_state();
		application_state.set_anchored_plate_id(
				static_cast<GPlatesModel::integer_plate_id_type>(plate_id.get()));

		result["ok"] = true;
		result["anchor_plate_id"] = static_cast<double>(application_state.get_current_anchored_plate_id());

		// An anchor that no rotation sequence connects to leaves every plate unrotated - most
		// likely a typo, so say so (the anchor is still set, as in the GUI).
		const GPlatesAppLogic::ReconstructionTree::non_null_ptr_to_const_type tree =
				application_state.get_current_reconstruction()
						.get_default_reconstruction_layer_output()->get_reconstruction_tree();
		if (application_state.get_current_anchored_plate_id() != 0 && tree->get_all_edges().empty())
		{
			result["warnings"] = to_json_array(QStringList(
					QString("No rotation sequence in the default reconstruction tree connects to plate %1 at %2 Ma.")
							.arg(static_cast<qulonglong>(plate_id.get()))
							.arg(application_state.get_current_reconstruction_time())));
		}
	}


	void
	execute_set_projection(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		const GPlatesGui::MapProjection::Type types[] = {
			GPlatesGui::MapProjection::ORTHOGRAPHIC,
			GPlatesGui::MapProjection::RECTANGULAR,
			GPlatesGui::MapProjection::MERCATOR,
			GPlatesGui::MapProjection::MOLLWEIDE,
			GPlatesGui::MapProjection::ROBINSON
		};

		const QString name = command.value("projection").toString().trimmed().toLower();
		QStringList names;
		for (const GPlatesGui::MapProjection::Type type : types)
		{
			names << projection_name(type);
			if (name == projection_name(type))
			{
				// The same call the projection box in the view bar makes (orthographic = globe).
				viewport_window.get_view_state().get_viewport_projection().set_projection_type(type);
				result["ok"] = true;
				GPlatesGui::AgentViewCommands::add_view_fields(result, viewport_window);
				return;
			}
		}

		fail(result, QString("set_projection needs \"projection\": one of %1.").arg(names.join(", ")));
	}


	void
	execute_focus(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		GPlatesPresentation::ViewState &view_state = viewport_window.get_view_state();
		GPlatesAppLogic::ApplicationState &application_state = viewport_window.get_application_state();

		const bool has_feature_id = command.contains("feature_id");
		const bool has_plate_id = command.contains("plate_id");
		const bool has_lat_lon = command.contains("lat") || command.contains("lon");
		if (int(has_feature_id) + int(has_plate_id) + int(has_lat_lon) != 1)
		{
			fail(result, "focus needs exactly one of \"feature_id\", \"plate_id\", or \"lat\" and \"lon\".");
			return;
		}

		QString error;
		const boost::optional<double> zoom = read_number(command, "zoom", error);
		if (!error.isEmpty())
		{
			fail(result, error);
			return;
		}
		if (zoom &&
			(zoom.get() < GPlatesGui::ViewportZoom::s_min_zoom_percent ||
				zoom.get() > GPlatesGui::ViewportZoom::s_max_zoom_percent))
		{
			fail(result, QString("\"zoom\" is a percentage between %1 and %2 (got %3).")
					.arg(GPlatesGui::ViewportZoom::s_min_zoom_percent)
					.arg(GPlatesGui::ViewportZoom::s_max_zoom_percent)
					.arg(zoom.get()));
			return;
		}

		const double time = application_state.get_current_reconstruction_time();

		if (has_lat_lon)
		{
			const boost::optional<double> lat = read_number(command, "lat", error);
			const boost::optional<double> lon = error.isEmpty()
					? read_number(command, "lon", error)
					: boost::optional<double>();
			if (!error.isEmpty() || !lat || !lon)
			{
				fail(result, error.isEmpty() ? "focus by position needs both \"lat\" and \"lon\"." : error);
				return;
			}
			if (!GPlatesMaths::LatLonPoint::is_valid_latitude(lat.get()))
			{
				fail(result, QString("\"lat\" must be between -90 and 90 (got %1).").arg(lat.get()));
				return;
			}
			if (!GPlatesMaths::LatLonPoint::is_valid_longitude(lon.get()))
			{
				fail(result, QString("\"lon\" must be between -360 and 360 (got %1).").arg(lon.get()));
				return;
			}

			const GPlatesMaths::LatLonPoint centre(lat.get(), lon.get());
			centre_view(viewport_window, centre, zoom);

			result["ok"] = true;
			result["centre"] = lat_lon_to_json(centre);
			GPlatesGui::AgentViewCommands::add_view_fields(result, viewport_window);
			return;
		}

		const GPlatesViewOperations::RenderedGeometryCollection &rendered_geometry_collection =
				view_state.get_rendered_geometry_collection();

		if (has_feature_id)
		{
			const QString feature_id = command.value("feature_id").toString();
			if (feature_id.isEmpty())
			{
				fail(result, "\"feature_id\" must be a non-empty string (eg, \"GPlates-...\").");
				return;
			}

			GPlatesModel::FeatureHandle::weak_ref feature_ref = find_feature(application_state, feature_id);
			if (!feature_ref.is_valid())
			{
				fail(result, QString("No loaded feature has feature_id \"%1\".").arg(feature_id));
				return;
			}

			result["feature_id"] = feature_id;
			result["feature_type"] = feature_ref->feature_type().build_aliased_name().qstring();
			boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name =
					GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(
							feature_ref, GPlatesModel::PropertyName::create_gml("name"));
			result["name"] = name ? QJsonValue(name.get()->get_value().get().qstring()) : QJsonValue();
			result["valid_time"] = valid_time_to_json(feature_ref);

			// The feature's geometries as drawn now (current time, visible layers).
			GPlatesViewOperations::RenderedGeometryUtils::reconstruction_geom_seq_type reconstruction_geometries;
			if (!GPlatesViewOperations::RenderedGeometryUtils::get_unique_reconstruction_geometries_observing_feature(
					reconstruction_geometries,
					rendered_geometry_collection,
					feature_ref))
			{
				fail(result, QString(
						"Feature \"%1\" is loaded but has no visible geometry at %2 Ma (the time is outside "
						"its valid time, or its layer is hidden or disabled). See \"valid_time\"; set the "
						"time inside it and try again.")
						.arg(feature_id).arg(time));
				return;
			}

			CentroidAccumulator centroid;
			for (const auto &reconstruction_geometry : reconstruction_geometries)
			{
				GetGeometry get_geometry;
				reconstruction_geometry->accept_visitor(get_geometry);
				if (get_geometry.geometry)
				{
					centroid.add(*get_geometry.geometry.get());
				}
			}

			view_state.get_feature_focus().set_focus(feature_ref, reconstruction_geometries.front());

			const boost::optional<GPlatesMaths::LatLonPoint> centre = centroid.get_centre();
			if (centre)
			{
				centre_view(viewport_window, centre.get(), zoom);
				result["centre"] = lat_lon_to_json(centre.get());
			}
			else
			{
				result["warnings"] = to_json_array(QStringList(
						"The feature is focused, but its geometry has no position to centre on."));
			}

			result["ok"] = true;
			GPlatesGui::AgentViewCommands::add_view_fields(result, viewport_window);
			return;
		}

		// Focus on a plate: its topological plate polygon if one is drawn, otherwise its
		// reconstructed polygons, otherwise any of its reconstructed geometries.
		const boost::optional<double> plate_id_number = read_number(command, "plate_id", error);
		if (!plate_id_number ||
			plate_id_number.get() < 0 ||
			plate_id_number.get() > 4294967295.0 ||
			!is_whole_number(plate_id_number.get()))
		{
			fail(result, "\"plate_id\" must be a non-negative whole number.");
			return;
		}
		const GPlatesModel::integer_plate_id_type plate_id =
				static_cast<GPlatesModel::integer_plate_id_type>(plate_id_number.get());

		GPlatesViewOperations::RenderedGeometryUtils::reconstruction_geom_seq_type reconstruction_geometries;
		GPlatesViewOperations::RenderedGeometryUtils::get_unique_reconstruction_geometries(
				reconstruction_geometries,
				rendered_geometry_collection,
				GPlatesViewOperations::RenderedGeometryCollection::RECONSTRUCTION_LAYER);

		CentroidAccumulator topological_polygons, polygons, other_geometries;
		for (const auto &reconstruction_geometry : reconstruction_geometries)
		{
			const boost::optional<GPlatesModel::integer_plate_id_type> geometry_plate_id =
					GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(reconstruction_geometry);
			if (!geometry_plate_id || geometry_plate_id.get() != plate_id)
			{
				continue;
			}

			GetGeometry get_geometry;
			reconstruction_geometry->accept_visitor(get_geometry);
			if (!get_geometry.geometry)
			{
				continue;
			}

			if (get_geometry.is_topological_polygon())
			{
				topological_polygons.add(*get_geometry.geometry.get());
				continue;
			}

			// Check the geometry type without counting it twice.
			CentroidAccumulator probe;
			probe.add(*get_geometry.geometry.get());
			if (probe.last_geometry_is_polygon())
			{
				polygons.add(*get_geometry.geometry.get());
			}
			else
			{
				other_geometries.add(*get_geometry.geometry.get());
			}
		}

		const CentroidAccumulator *chosen = NULL;
		QString matched;
		if (topological_polygons.count() > 0)
		{
			chosen = &topological_polygons;
			matched = "topological plate polygon";
		}
		else if (polygons.count() > 0)
		{
			chosen = &polygons;
			matched = "reconstructed polygons";
		}
		else if (other_geometries.count() > 0)
		{
			chosen = &other_geometries;
			matched = "reconstructed geometries";
		}

		const boost::optional<GPlatesMaths::LatLonPoint> centre =
				chosen ? chosen->get_centre() : boost::optional<GPlatesMaths::LatLonPoint>();
		if (!centre)
		{
			fail(result, QString("No visible geometry with plate ID %1 at %2 Ma (in visible, enabled layers).")
					.arg(plate_id).arg(time));
			return;
		}

		centre_view(viewport_window, centre.get(), zoom);

		result["ok"] = true;
		result["plate_id"] = static_cast<double>(plate_id);
		result["matched"] = matched;
		result["geometry_count"] = static_cast<int>(chosen->count());
		result["centre"] = lat_lon_to_json(centre.get());
		GPlatesGui::AgentViewCommands::add_view_fields(result, viewport_window);
	}


	void
	execute_reload(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		const bool reload_all = command.value("all").toBool(false);
		const QString path = command.value("path").toString();
		if (reload_all == !path.isEmpty())
		{
			fail(result, "reload needs either an absolute \"path\" or \"all\": true.");
			return;
		}
		if (!reload_all && !QFileInfo(path).isAbsolute())
		{
			fail(result, QString("\"path\" must be absolute (got \"%1\").").arg(path));
			return;
		}
		const bool force = command.value("force").toBool(false);

		// Compare canonical paths so symlinks and "..", "." do not matter.
		const QString wanted_path = reload_all
				? QString()
				: (QFileInfo(path).canonicalFilePath().isEmpty()
						? QFileInfo(path).absoluteFilePath()
						: QFileInfo(path).canonicalFilePath());

		GPlatesAppLogic::ApplicationState &application_state = viewport_window.get_application_state();
		const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
				application_state.get_feature_collection_file_state().get_loaded_files();

		std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> files_to_reload;
		QStringList reload_paths;
		QStringList warnings;
		bool found_wanted_path = false;
		for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file_ref : loaded_files)
		{
			const QFileInfo file_info = file_ref.get_file().get_file_info().get_qfileinfo();
			const QString file_path = file_info.absoluteFilePath();
			if (file_path.isEmpty())
			{
				continue; // A new, unnamed feature collection - nothing on disk to reload.
			}
			const QString canonical_path = file_info.canonicalFilePath();

			if (!reload_all)
			{
				if (file_path != wanted_path && canonical_path != wanted_path)
				{
					continue;
				}
				found_wanted_path = true;
			}

			if (!file_info.exists())
			{
				warnings.push_back(QString("Not reloaded (no longer on disk): %1").arg(file_path));
				continue;
			}

			GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection =
					file_ref.get_file().get_feature_collection();
			if (!force &&
				feature_collection.is_valid() &&
				feature_collection->contains_unsaved_changes())
			{
				warnings.push_back(QString(
						"Not reloaded (GPlates marks it as having unsaved changes - edits made in this window, "
						"or changes GPlates made when loading it; pass \"force\": true to discard them): %1")
						.arg(file_path));
				continue;
			}

			files_to_reload.push_back(file_ref);
			reload_paths.push_back(file_path);
		}

		if (!reload_all && !found_wanted_path)
		{
			fail(result, QString("\"%1\" is not loaded in this window.").arg(path));
			return;
		}
		if (!reload_all && files_to_reload.empty())
		{
			fail(result, warnings.isEmpty() ? QString("Nothing to reload.") : warnings.front());
			return;
		}

		{
			// Reconstruct once, after all files are reloaded (as the Manage Feature Collections
			// dialog does for one file).
			GPlatesAppLogic::ApplicationState::ScopedReconstructGuard scoped_reconstruct_guard(
					application_state, true/*reconstruct_on_scope_exit*/);

			for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file_ref : files_to_reload)
			{
				// Read errors are reported in the window (as for a reload from the GUI).
				viewport_window.file_io_feedback().reload_file(file_ref);
			}
		}

		result["ok"] = true;
		result["reloaded"] = to_json_array(reload_paths);
		if (!warnings.isEmpty())
		{
			result["warnings"] = to_json_array(warnings);
		}
	}


	/**
	 * Saves one loaded file (over itself or to "copy_to"), or all files that were edited in this window.
	 */
	void
	execute_save(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		const GPlatesQtWidgets::AgentPresence *presence =
				viewport_window.findChild<GPlatesQtWidgets::AgentPresence *>();
		if (presence && !presence->check_agent_has_control(result))
		{
			return;
		}

		const bool save_all = command.value("all").toBool(false);
		const QString path = command.value("path").toString();
		const QString copy_path = command.value("copy_to").toString();
		if (save_all == !path.isEmpty() || (save_all && !copy_path.isEmpty()))
		{
			fail(result, "save needs either the absolute \"path\" of a loaded file (and optionally \"copy_to\") or \"all\": true.");
			return;
		}
		if ((!save_all && !QFileInfo(path).isAbsolute()) || (!copy_path.isEmpty() && !QFileInfo(copy_path).isAbsolute()))
		{
			fail(result, "Paths must be absolute.");
			return;
		}

		GPlatesGui::FileIOFeedback &file_io_feedback = viewport_window.file_io_feedback();
		GPlatesGui::LoadedFileWatcher &watcher = file_io_feedback.loaded_file_watcher();
		std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> files_to_save;
		for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file_ref :
			viewport_window.get_application_state().get_feature_collection_file_state().get_loaded_files())
		{
			const QFileInfo file_info = file_ref.get_file().get_file_info().get_qfileinfo();
			if (file_info.filePath().isEmpty())
			{
				continue;  // a new feature collection without a name
			}
			if (save_all
					? watcher.has_unsaved_edits(file_ref.get_file().get_feature_collection())
					: (file_info.absoluteFilePath() == QFileInfo(path).absoluteFilePath() ||
						(!file_info.canonicalFilePath().isEmpty() &&
							file_info.canonicalFilePath() == QFileInfo(path).canonicalFilePath())))
			{
				// Saving would ask the user what to do.
				if (copy_path.isEmpty() && watcher.is_changed_on_disk(file_info.absoluteFilePath()))
				{
					fail(result, QString("\"%1\" changed on disk since it was loaded, so it was not saved. "
							"Nothing was saved.").arg(file_info.absoluteFilePath()));
					return;
				}
				files_to_save.push_back(file_ref);
			}
		}
		if (!save_all && files_to_save.empty())
		{
			fail(result, QString("\"%1\" is not loaded in this window.").arg(path));
			return;
		}

		QStringList saved_paths;
		for (GPlatesAppLogic::FeatureCollectionFileState::file_reference &file_ref : files_to_save)
		{
			const bool saved = copy_path.isEmpty()
					? file_io_feedback.save_file(file_ref)
					: file_io_feedback.save_file_copy(file_ref, copy_path);
			if (!saved)
			{
				fail(result, QString("Could not save \"%1\".").arg(
						file_ref.get_file().get_file_info().get_qfileinfo().absoluteFilePath()));
				return;
			}
			saved_paths.push_back(copy_path.isEmpty()
					? file_ref.get_file().get_file_info().get_qfileinfo().absoluteFilePath() : copy_path);
		}
		result["ok"] = true;
		result["saved"] = to_json_array(saved_paths);
	}


	void
	execute_screenshot(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		const QString path = command.value("path").toString();
		if (path.isEmpty() || !QFileInfo(path).isAbsolute())
		{
			fail(result, "screenshot needs an absolute \"path\" ending in .png.");
			return;
		}
		if (QFileInfo(path).suffix().compare("png", Qt::CaseInsensitive) != 0)
		{
			fail(result, QString("\"path\" must end in .png (got \"%1\").").arg(path));
			return;
		}
		const QFileInfo directory_info(QFileInfo(path).absolutePath());
		if (!directory_info.isDir() || !directory_info.isWritable())
		{
			fail(result, QString("The folder \"%1\" does not exist or is not writable.")
					.arg(directory_info.absoluteFilePath()));
			return;
		}

		GPlatesQtWidgets::GlobeAndMapWidget &globe_and_map_widget =
				viewport_window.reconstruction_view_widget().globe_and_map_widget();
		const qreal device_pixel_ratio = globe_and_map_widget.devicePixelRatioF();
		const QSize viewport_size = globe_and_map_widget.get_viewport_size();
		if (viewport_size.isEmpty())
		{
			fail(result, "The view has no size (is the window minimised?).");
			return;
		}

		// "width"/"height" are pixels of the saved image. Default: the view as on screen.
		QString error;
		const boost::optional<double> width = read_number(command, "width", error);
		const boost::optional<double> height = error.isEmpty()
				? read_number(command, "height", error)
				: boost::optional<double>();
		if (!error.isEmpty())
		{
			fail(result, error);
			return;
		}
		for (const boost::optional<double> &side : { width, height })
		{
			if (side && (side.get() < 1 || side.get() > MAX_SCREENSHOT_SIDE || !is_whole_number(side.get())))
			{
				fail(result, QString("\"width\" and \"height\" must be whole numbers from 1 to %1.")
						.arg(MAX_SCREENSHOT_SIDE));
				return;
			}
		}

		const double viewport_aspect = double(viewport_size.width()) / viewport_size.height();
		QSize image_size(
				qRound(viewport_size.width() * device_pixel_ratio),
				qRound(viewport_size.height() * device_pixel_ratio));
		if (width && height)
		{
			image_size = QSize(int(width.get()), int(height.get()));
		}
		else if (width)
		{
			image_size = QSize(int(width.get()), qMax(1, qRound(width.get() / viewport_aspect)));
		}
		else if (height)
		{
			image_size = QSize(qMax(1, qRound(height.get() * viewport_aspect)), int(height.get()));
		}

		// The renderer takes a size in device-independent pixels and renders at the device pixel ratio.
		const QSize render_size(
				qMax(1, int(std::ceil(image_size.width() / device_pixel_ratio))),
				qMax(1, int(std::ceil(image_size.height() / device_pixel_ratio))));
		// Clear to opaque black, as the globe and map canvases do on screen (the view state's
		// "background colour" is the colour of the globe itself, not of the space around it).
		QImage image = globe_and_map_widget.render_to_qimage(
				render_size,
				GPlatesGui::Colour(0, 0, 0, 1));
		if (image.isNull())
		{
			fail(result, "Rendering failed (the view is not ready yet, or out of memory).");
			return;
		}
		if (image.size() != image_size)
		{
			image = image.scaled(image_size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		}
		image.setDevicePixelRatio(1.0);

		QImageWriter writer(path, "png");
		if (!writer.write(image))
		{
			fail(result, QString("Could not write \"%1\": %2.").arg(path, writer.errorString()));
			return;
		}

		result["ok"] = true;
		result["path"] = QFileInfo(path).absoluteFilePath();
		result["width"] = image.width();
		result["height"] = image.height();
		GPlatesGui::AgentViewCommands::add_view_fields(result, viewport_window);
	}
}


QStringList
GPlatesGui::AgentViewCommands::command_names()
{
	return QStringList() << "set_time" << "set_anchor" << "focus" << "set_projection" << "get_view" << "reload" << "save"
			<< "screenshot" << "benchmark";
}


bool
GPlatesGui::AgentViewCommands::execute(
		const QString &command_name,
		const QJsonObject &command,
		QJsonObject &result,
		GPlatesQtWidgets::ViewportWindow &viewport_window)
{
	if (command_name == "set_time")
	{
		execute_set_time(command, result, viewport_window);
	}
	else if (command_name == "set_anchor")
	{
		execute_set_anchor(command, result, viewport_window);
	}
	else if (command_name == "focus")
	{
		execute_focus(command, result, viewport_window);
	}
	else if (command_name == "set_projection")
	{
		execute_set_projection(command, result, viewport_window);
	}
	else if (command_name == "get_view")
	{
		result["ok"] = true;
		add_view_fields(result, viewport_window);
	}
	else if (command_name == "reload")
	{
		execute_reload(command, result, viewport_window);
	}
	else if (command_name == "save")
	{
		execute_save(command, result, viewport_window);
	}
	else if (command_name == "screenshot")
	{
		execute_screenshot(command, result, viewport_window);
	}
	else if (command_name == "benchmark")
	{
		execute_benchmark(command, result, viewport_window);
	}
	else
	{
		return false;
	}

	return true;
}


void
GPlatesGui::AgentViewCommands::add_view_fields(
		QJsonObject &result,
		GPlatesQtWidgets::ViewportWindow &viewport_window)
{
	GPlatesPresentation::ViewState &view_state = viewport_window.get_view_state();
	GPlatesAppLogic::ApplicationState &application_state = viewport_window.get_application_state();
	GPlatesQtWidgets::ReconstructionViewWidget &reconstruction_view_widget =
			viewport_window.reconstruction_view_widget();

	result["reconstruction_time"] = application_state.get_current_reconstruction_time();
	result["anchor_plate_id"] = static_cast<double>(application_state.get_current_anchored_plate_id());
	result["view"] = reconstruction_view_widget.globe_is_active() ? "globe" : "map";
	result["projection"] = projection_name(view_state.get_viewport_projection().get_projection_type());

	const boost::optional<GPlatesMaths::LatLonPoint> camera = reconstruction_view_widget.camera_llp();
	result["camera"] = camera ? QJsonValue(lat_lon_to_json(camera.get())) : QJsonValue();
	result["zoom"] = view_state.get_viewport_zoom().zoom_percent();

	const QSize viewport_size = reconstruction_view_widget.globe_and_map_widget().get_viewport_size();
	QJsonObject viewport;
	viewport["width"] = viewport_size.width();
	viewport["height"] = viewport_size.height();
	result["viewport"] = viewport;

	const GPlatesModel::FeatureHandle::weak_ref focused_feature =
			view_state.get_feature_focus().focused_feature();
	result["focused_feature_id"] = focused_feature.is_valid()
			? QJsonValue(focused_feature->feature_id().get().qstring())
			: QJsonValue();
}
