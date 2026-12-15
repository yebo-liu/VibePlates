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
#include <boost/shared_ptr.hpp>
#include <QChar>
#include <QLocale>
#include <QObject>
#include <QRegularExpression>

#include "PointReadout.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/RasterLayerProxy.h"
#include "app-logic/ReconstructLayerProxy.h"
#include "app-logic/TopologyGeometryResolverLayerProxy.h"
#include "app-logic/TopologyNetworkResolverLayerProxy.h"

#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayer.h"
#include "presentation/VisualLayers.h"


namespace
{
	const QChar ARROW(0x2192);         // →
	const QChar DEGREE(0x00B0);        // °
	const QChar MIDDLE_DOT(0x00B7);    // ·
	const QChar MINUS(0x2212);         // −
	const QChar DELTA(0x0394);         // Δ

	/**
	 * The visible, active layers, topmost first (the layers list shows the visual layer order reversed).
	 */
	std::vector<boost::shared_ptr<const GPlatesPresentation::VisualLayer>>
	get_visible_active_layers(
			const GPlatesPresentation::ViewState &view_state)
	{
		std::vector<boost::shared_ptr<const GPlatesPresentation::VisualLayer>> layers;

		const GPlatesPresentation::VisualLayers &visual_layers = view_state.get_visual_layers();
		for (std::size_t n = visual_layers.size(); n-- > 0; )
		{
			const boost::shared_ptr<const GPlatesPresentation::VisualLayer> visual_layer =
					visual_layers.visual_layer_at(n).lock();
			if (!visual_layer ||
				!visual_layer->is_visible())
			{
				continue;
			}

			const GPlatesAppLogic::Layer &layer = visual_layer->get_reconstruct_graph_layer();
			if (!layer.is_valid() ||
				!layer.is_active())
			{
				continue;
			}

			layers.push_back(visual_layer);
		}

		return layers;
	}


	/**
	 * Appends the resolved plates or networks of a topology layer (other layers add nothing).
	 */
	void
	add_resolved_topologies(
			const GPlatesAppLogic::Layer &layer,
			const double &reconstruction_time,
			std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_boundaries,
			std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &resolved_networks)
	{
		if (const boost::optional<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> proxy =
			layer.get_layer_output<GPlatesAppLogic::TopologyGeometryResolverLayerProxy>())
		{
			std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_type> boundaries;
			proxy.get()->get_resolved_topological_boundaries(boundaries, reconstruction_time);
			resolved_boundaries.insert(resolved_boundaries.end(), boundaries.begin(), boundaries.end());
		}
		else if (const boost::optional<GPlatesAppLogic::TopologyNetworkResolverLayerProxy::non_null_ptr_type> network_proxy =
				layer.get_layer_output<GPlatesAppLogic::TopologyNetworkResolverLayerProxy>())
		{
			std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_type> networks;
			network_proxy.get()->get_resolved_topological_networks(networks, reconstruction_time);
			resolved_networks.insert(resolved_networks.end(), networks.begin(), networks.end());
		}
	}

	QString
	format_number(
			const double &value,
			int decimals)
	{
		QString text = QString::number(value, 'f', decimals);
		if (text.startsWith('-'))
		{
			text.replace(0, 1, MINUS);
		}
		return text;
	}

	QString
	format_azimuth(
			const double &azimuth_degrees)
	{
		// Round first so 359.6 shows as 0 rather than 360.
		int azimuth = static_cast<int>(std::floor(azimuth_degrees + 0.5)) % 360;
		if (azimuth < 0)
		{
			azimuth += 360;
		}
		return QString::number(azimuth) + DEGREE;
	}

	QString
	format_age(
			const double &time)
	{
		return QString::number(time, 'g', 6) + QObject::tr(" Ma");
	}

	/**
	 * "SubductionZone" -> "Subduction zone".
	 */
	QString
	humanise_feature_type(
			const QString &feature_type)
	{
		if (feature_type.isEmpty())
		{
			return QObject::tr("Boundary");
		}

		QString words = feature_type;
		words.replace(QRegularExpression("([a-z])([A-Z])"), "\\1 \\2");
		words = words.toLower();
		words[0] = words[0].toUpper();
		return words;
	}

	QString
	format_side(
			const GPlatesAppLogic::PointKinematics::BoundaryKinematics::Side &side)
	{
		if (!side.found)
		{
			return QObject::tr("none found");
		}

		QString text = GPlatesGui::PointReadout::format_plate(side.has_plate_id, side.plate_id, side.name);
		if (side.is_network)
		{
			text += QObject::tr(" (deforming network)");
		}
		if (side.velocity)
		{
			text += QString(": ") + GPlatesGui::PointReadout::format_velocity(side.velocity.get());
		}
		return text;
	}
}


GPlatesGui::PointReadout::PointReadout(
		GPlatesPresentation::ViewState &view_state) :
	d_view_state(view_state),
	d_gathered(false),
	d_reconstruction_time(0.0),
	d_anchor_plate_id(0)
{  }


void
GPlatesGui::PointReadout::invalidate()
{
	d_gathered = false;
	d_plate_locator = boost::none;
	d_raster_sources.clear();
	d_resolved_boundaries.clear();
	d_resolved_networks.clear();
}


double
GPlatesGui::PointReadout::get_reconstruction_time() const
{
	return d_view_state.get_application_state().get_current_reconstruction_time();
}


GPlatesModel::integer_plate_id_type
GPlatesGui::PointReadout::get_anchor_plate_id() const
{
	return d_view_state.get_application_state().get_current_anchored_plate_id();
}


void
GPlatesGui::PointReadout::gather()
{
	invalidate();
	d_gathered = true;

	GPlatesAppLogic::ApplicationState &application_state = d_view_state.get_application_state();
	d_reconstruction_time = application_state.get_current_reconstruction_time();
	d_anchor_plate_id = application_state.get_current_anchored_plate_id();

	// Reconstructed polygons: layers named like static polygons first, then any others.
	std::vector<GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_to_const_type> static_polygons;
	std::vector<GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_to_const_type> other_polygons;

	for (const auto &visual_layer : get_visible_active_layers(d_view_state))
	{
		const GPlatesAppLogic::Layer &layer = visual_layer->get_reconstruct_graph_layer();

		switch (layer.get_type())
		{
		case GPlatesAppLogic::LayerTaskType::TOPOLOGY_GEOMETRY_RESOLVER:
		case GPlatesAppLogic::LayerTaskType::TOPOLOGY_NETWORK_RESOLVER:
			add_resolved_topologies(layer, d_reconstruction_time, d_resolved_boundaries, d_resolved_networks);
			break;

		case GPlatesAppLogic::LayerTaskType::RECONSTRUCT:
			if (const boost::optional<GPlatesAppLogic::ReconstructLayerProxy::non_null_ptr_type> proxy =
				layer.get_layer_output<GPlatesAppLogic::ReconstructLayerProxy>())
			{
				std::vector<GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_type> rfgs;
				proxy.get()->get_reconstructed_feature_geometries(rfgs, d_reconstruction_time);
				std::vector<GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_to_const_type> &polygons =
						visual_layer->get_name().contains("static", Qt::CaseInsensitive)
								? static_polygons
								: other_polygons;
				polygons.insert(polygons.end(), rfgs.begin(), rfgs.end());
			}
			break;

		case GPlatesAppLogic::LayerTaskType::RASTER:
			if (const boost::optional<GPlatesAppLogic::RasterLayerProxy::non_null_ptr_type> proxy =
				layer.get_layer_output<GPlatesAppLogic::RasterLayerProxy>())
			{
				if (boost::optional<GPlatesAppLogic::RasterPointSampler> sampler =
					GPlatesAppLogic::RasterPointSampler::create(proxy.get(), d_reconstruction_time))
				{
					d_raster_sources.push_back(RasterSource{ sampler.get(), visual_layer->get_name() });
				}
			}
			break;

		default:
			break;
		}
	}

	d_plate_locator = GPlatesAppLogic::PointKinematics::PlateLocator(d_reconstruction_time, d_anchor_plate_id);
	d_plate_locator->add_resolved_boundaries(d_resolved_boundaries);
	d_plate_locator->add_resolved_networks(d_resolved_networks);
	d_plate_locator->add_reconstructed_polygons(static_polygons);
	d_plate_locator->add_reconstructed_polygons(other_polygons);
}


GPlatesGui::PointReadout::Result
GPlatesGui::PointReadout::query(
		const GPlatesMaths::PointOnSphere &point)
{
	if (!d_gathered)
	{
		gather();
	}

	Result result;
	result.has_sources = !d_plate_locator->empty() || !d_raster_sources.empty();

	result.plate = d_plate_locator->locate(point);

	// The topmost visible raster with a value here.
	for (RasterSource &raster_source : d_raster_sources)
	{
		const boost::optional<double> value = raster_source.sampler.sample(point);
		if (value)
		{
			result.raster_value = value;
			result.raster_layer_name = raster_source.layer_name;
			result.raster_band_name = raster_source.sampler.get_band_name();
			break;
		}
	}

	return result;
}


boost::optional<GPlatesAppLogic::PointKinematics::BoundaryKinematics>
GPlatesGui::PointReadout::calculate_boundary_kinematics(
		const GPlatesModel::FeatureHandle::const_weak_ref &focused_feature,
		const GPlatesMaths::PointOnSphere &click_point,
		const double &max_distance_for_plate) const
{
	const double reconstruction_time = get_reconstruction_time();

	// Gathered afresh (not cached): this runs once per click or reconstruction, not per mouse move.
	std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> resolved_boundaries;
	std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_to_const_type> resolved_networks;
	for (const auto &visual_layer : get_visible_active_layers(d_view_state))
	{
		add_resolved_topologies(
				visual_layer->get_reconstruct_graph_layer(),
				reconstruction_time,
				resolved_boundaries,
				resolved_networks);
	}

	return GPlatesAppLogic::PointKinematics::calculate_boundary_kinematics(
			focused_feature,
			click_point,
			max_distance_for_plate,
			resolved_boundaries,
			resolved_networks,
			reconstruction_time);
}


QStringList
GPlatesGui::PointReadout::get_compact_texts(
		const Result &result)
{
	QStringList texts;

	const QString separator = QString(" ") + MIDDLE_DOT + " ";
	const QString raster = result.raster_value ? format_raster_value(result.raster_value.get()) : QString();

	if (!result.plate)
	{
		if (!raster.isEmpty())
		{
			texts << raster;
		}
		return texts;
	}

	const GPlatesAppLogic::PointKinematics::PlateAtPoint &plate = result.plate.get();
	const QString plate_id = plate.has_plate_id ? QString::number(plate.plate_id) : QObject::tr("no ID");

	// In a deforming network the network moves the crust (as in velocity layers): show its velocity.
	const bool deforming = plate.in_network && plate.network_velocity;
	const GPlatesAppLogic::PointKinematics::PointVelocity &shown_velocity =
			deforming ? plate.network_velocity.get() : plate.velocity;
	const QString deforming_prefix = deforming ? QObject::tr("deforming ") : QString();
	const QString speed = deforming_prefix +
			format_number(shown_velocity.magnitude_cm_per_yr, 1) + QObject::tr(" cm/yr");
	const QString velocity = deforming_prefix + format_velocity(shown_velocity);
	const QString with_raster = raster.isEmpty() ? QString() : separator + raster;

	if (!plate.name.isEmpty())
	{
		texts << plate_id + " " + plate.name + separator + velocity + with_raster;
	}
	texts << plate_id + separator + velocity + with_raster;
	texts << plate_id + separator + speed + with_raster;
	if (!raster.isEmpty())
	{
		texts << plate_id + separator + speed;
	}
	texts << plate_id;

	return texts;
}


QString
GPlatesGui::PointReadout::get_full_text(
		const Result &result,
		const GPlatesMaths::PointOnSphere &point) const
{
	QStringList lines;

	if (result.plate)
	{
		const GPlatesAppLogic::PointKinematics::PlateAtPoint &plate = result.plate.get();
		lines << QObject::tr("Plate %1").arg(format_plate(plate.has_plate_id, plate.plate_id, plate.name));
		lines << (plate.source == GPlatesAppLogic::PointKinematics::PlateAtPoint::RESOLVED_PLATE_POLYGON
				? QObject::tr("    resolved plate polygon")
				: QObject::tr("    reconstructed polygon (no resolved plate here)"));
		lines << QObject::tr("Plate velocity %1 cm/yr toward %2")
				.arg(format_number(plate.velocity.magnitude_cm_per_yr, 2))
				.arg(format_azimuth(plate.velocity.azimuth_degrees));

		if (plate.in_network)
		{
			QString network = QObject::tr("Deforming network %1")
					.arg(format_plate(plate.network_has_plate_id, plate.network_plate_id, plate.network_name));
			if (plate.network_velocity)
			{
				network += QObject::tr(": %1 cm/yr toward %2")
						.arg(format_number(plate.network_velocity->magnitude_cm_per_yr, 2))
						.arg(format_azimuth(plate.network_velocity->azimuth_degrees));
			}
			lines << network;
		}
	}
	else if (result.has_sources)
	{
		lines << QObject::tr("No plate here in the visible layers");
	}

	if (result.raster_value)
	{
		QString source = result.raster_layer_name;
		if (!result.raster_band_name.isEmpty())
		{
			source += QString(" (") + result.raster_band_name + ")";
		}
		lines << QObject::tr("Raster %1: %2").arg(source).arg(format_raster_value(result.raster_value.get()));
	}

	lines << QObject::tr("%1 %2 %3 %4 anchor %5 %4 %6t 1 Myr")
			.arg(format_lat_lon(point))
			.arg(MIDDLE_DOT)
			.arg(format_age(get_reconstruction_time()))
			.arg(MIDDLE_DOT)
			.arg(get_anchor_plate_id())
			.arg(DELTA);

	return lines.join("\n");
}


QString
GPlatesGui::PointReadout::get_boundary_kinematics_text(
		const GPlatesAppLogic::PointKinematics::BoundaryKinematics &kinematics) const
{
	typedef GPlatesAppLogic::PointKinematics::BoundaryKinematics BoundaryKinematics;

	QStringList lines;

	QString title = humanise_feature_type(kinematics.section_feature_type);
	if (!kinematics.section_name.isEmpty())
	{
		title += QString(": ") + kinematics.section_name;
	}
	lines << title;

	// Short lines: the Task Panel is narrow. The anchor only when it is not the usual 0.
	QString where = QString("%1 %2 %3")
			.arg(format_lat_lon(kinematics.point))
			.arg(MIDDLE_DOT)
			.arg(format_age(get_reconstruction_time()));
	if (get_anchor_plate_id() != 0)
	{
		where += QObject::tr(" %1 anchor %2").arg(MIDDLE_DOT).arg(get_anchor_plate_id());
	}
	lines << where;

	if (std::isnan(kinematics.convergence_orthogonal_cm_per_yr))
	{
		lines << QObject::tr("Convergence: no plate on one side");
	}
	else
	{
		// The orthogonal convergence: positive converging, negative diverging.
		const double convergence = kinematics.convergence_orthogonal_cm_per_yr;
		lines << (convergence >= 0 ? QObject::tr("Converging %1 cm/yr") : QObject::tr("Diverging %1 cm/yr"))
				.arg(format_number(std::fabs(convergence), 2));
		lines << QObject::tr("Parallel %1 cm/yr %2 obliquity %3")
				.arg(format_number(kinematics.convergence_parallel_cm_per_yr, 2))
				.arg(MIDDLE_DOT)
				.arg(format_number(kinematics.convergence_obliquity_degrees, 1) + DEGREE);
	}

	if (kinematics.is_subduction_zone())
	{
		lines << QObject::tr("Overriding %1").arg(format_side(kinematics.overriding()));
		lines << QObject::tr("Subducting %1").arg(format_side(kinematics.subducting()));
		if (kinematics.polarity == BoundaryKinematics::POLARITY_UNKNOWN)
		{
			lines << QObject::tr("Polarity unknown: left plate taken as overriding");
		}
		else if (kinematics.boundary_velocity)
		{
			// The normal points to the left; towards the overriding plate means the trench advances.
			const bool overriding_is_left = kinematics.polarity == BoundaryKinematics::POLARITY_LEFT;
			const double towards_overriding = overriding_is_left
					? kinematics.boundary_velocity_orthogonal_cm_per_yr
					: -kinematics.boundary_velocity_orthogonal_cm_per_yr;
			lines << QObject::tr("Trench %1 cm/yr %2")
					.arg(format_number(std::fabs(towards_overriding), 2))
					.arg(towards_overriding >= 0 ? QObject::tr("advancing") : QObject::tr("retreating"));
		}
	}
	else
	{
		lines << QObject::tr("Left %1").arg(format_side(kinematics.left));
		lines << QObject::tr("Right %1").arg(format_side(kinematics.right));
	}

	return lines.join("\n");
}


QString
GPlatesGui::PointReadout::format_velocity(
		const GPlatesAppLogic::PointKinematics::PointVelocity &velocity)
{
	return format_number(velocity.magnitude_cm_per_yr, 2) + QObject::tr(" cm/yr ") + ARROW + " " +
			format_azimuth(velocity.azimuth_degrees);
}


QString
GPlatesGui::PointReadout::format_plate(
		bool has_plate_id,
		GPlatesModel::integer_plate_id_type plate_id,
		const QString &name)
{
	if (!has_plate_id)
	{
		return name.isEmpty() ? QObject::tr("(no plate ID)") : name + QObject::tr(" (no plate ID)");
	}

	return name.isEmpty() ? QString::number(plate_id) : QString::number(plate_id) + " " + name;
}


QString
GPlatesGui::PointReadout::format_lat_lon(
		const GPlatesMaths::PointOnSphere &point)
{
	const GPlatesMaths::LatLonPoint lat_lon = GPlatesMaths::make_lat_lon_point(point);

	return QString("%1%2%3, %4%5%6")
			.arg(QString::number(std::fabs(lat_lon.latitude()), 'f', 2))
			.arg(DEGREE)
			.arg(lat_lon.latitude() < 0 ? QStringLiteral("S") : QStringLiteral("N"))
			.arg(QString::number(std::fabs(lat_lon.longitude()), 'f', 2))
			.arg(DEGREE)
			.arg(lat_lon.longitude() < 0 ? QStringLiteral("W") : QStringLiteral("E"));
}


QString
GPlatesGui::PointReadout::format_raster_value(
		const double &value)
{
	// Up to 5 significant digits, but no exponent for ordinary values (eg, 4321.5 not 4.3215e+03).
	const double magnitude = std::fabs(value);
	QString text;
	if (magnitude > 0 && (magnitude >= 1e6 || magnitude < 1e-3))
	{
		text = QString::number(value, 'g', 5);
	}
	else
	{
		const int integer_digits = magnitude >= 1 ? static_cast<int>(std::floor(std::log10(magnitude))) + 1 : 1;
		text = QString::number(value, 'f', (std::max)(0, 5 - integer_digits));
		if (text.contains('.'))
		{
			// Drop trailing zeros (and a trailing decimal point).
			text.remove(QRegularExpression("\\.?0+$"));
		}
	}

	if (text.startsWith('-'))
	{
		text.replace(0, 1, MINUS);
	}
	return text;
}
