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

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>
#include <boost/optional.hpp>
#include <QChar>

#include "BaselineComparison.h"

#include "ApplicationState.h"
#include "Reconstruction.h"
#include "ReconstructionLayerProxy.h"
#include "ResolvedTopologicalBoundary.h"
#include "ResolvedTopologicalGeometrySubSegment.h"
#include "ResolvedTopologicalNetwork.h"

#include "maths/FiniteRotation.h"
#include "maths/GeometryDistance.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/PolygonOnSphere.h"
#include "maths/PolylineOnSphere.h"

#include "model/FeatureHandle.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/XsString.h"


namespace
{
	typedef GPlatesAppLogic::ModelIssue ModelIssue;
	typedef GPlatesAppLogic::TopologyHealthProvider TopologyHealth;

	const double EARTH_RADIUS_KM = 6371.0;
	const double EARTH_AREA_KM2 = 4 * 3.14159265358979 * EARTH_RADIUS_KM * EARTH_RADIUS_KM;

	const char *const SUMMARY_CATEGORY = "Baseline";
	const char *const NEW_CATEGORY = "New problems";
	const char *const FIXED_CATEGORY = "Fixed problems";
	const char *const PLATES_CATEGORY = "Changed plates";
	const char *const LINES_CATEGORY = "Changed lines";

	//! Smaller areas on another plate are only counted (a line that moves by a few km makes many).
	const double MIN_LISTED_AREA_KM2 = 50000;

	//! A plate rotated less than this (about 0.5 km), or a line moved less than this, is unchanged.
	const double MIN_ROTATION_DEGREES = 0.005;
	const double MIN_LINE_MOVE_KM = 2.0;

	//! At most about this many vertices of a line are measured.
	const unsigned int MAX_MEASURED_VERTICES = 300;

	const std::size_t MAX_CACHED_TIMES = 300;


	long long
	get_time_key(
			double reconstruction_time)
	{
		return std::llround(reconstruction_time * 1000.0);
	}


	double
	get_distance_km(
			double lat1, double lon1,
			double lat2, double lon2)
	{
		const double cos_angle = GPlatesMaths::dot(
				GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(lat1, lon1)).position_vector(),
				GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(lat2, lon2)).position_vector()).dval();
		return std::acos((std::max)(-1.0, (std::min)(1.0, cos_angle))) * EARTH_RADIUS_KM;
	}


	//! "1 new problem", "2 new problems".
	QString
	count(
			unsigned int number,
			const QString &noun)
	{
		return QString("%1 %2%3").arg(number).arg(noun, number == 1 ? "" : "s");
	}


	//! A boundary line in use at the time, as reconstructed.
	struct Line
	{
		QString label;
		GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type geometry;
		std::set<GPlatesModel::integer_plate_id_type> plates;
	};
	typedef std::map<QString/*original feature ID*/, Line> line_map_type;

	struct Plate
	{
		GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon;
	};
	typedef std::map<GPlatesModel::integer_plate_id_type, Plate> plate_map_type;


	QString
	get_line_label(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		static const GPlatesModel::PropertyName NAME_PROPERTY = GPlatesModel::PropertyName::create_gml("name");
		boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name =
				GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(feature, NAME_PROPERTY);
		const QString name_text = name ? name.get()->get_value().get().qstring().trimmed() : QString();
		return (name_text.isEmpty() ? QString() : QString("'%1' ").arg(name_text)) +
				feature->feature_type().get_name().qstring();
	}


	//! Collects the plates, and the lines on their edges. @a baseline is given for the baseline's.
	void
	collect_plates_and_lines(
			const std::vector<TopologyHealth::ResolvedTopologies> &resolved,
			const GPlatesAppLogic::BaselineModel *baseline,
			plate_map_type &plates,
			line_map_type &lines)
	{
		const auto add_sub_segments = [&](
				const GPlatesAppLogic::sub_segment_seq_type &sub_segments,
				const boost::optional<GPlatesModel::integer_plate_id_type> &plate_id)
		{
			for (const auto &sub_segment : sub_segments)
			{
				const GPlatesModel::FeatureHandle::weak_ref feature = sub_segment->get_feature_ref();
				if (!feature.is_valid())
				{
					continue;
				}
				QString id = feature->feature_id().get().qstring();
				if (baseline)
				{
					id = baseline->get_original_id(id);
				}
				line_map_type::iterator line = lines.find(id);
				if (line == lines.end())
				{
					line = lines.insert(std::make_pair(id,
							Line{ get_line_label(feature), sub_segment->get_section_geometry(), {} })).first;
				}
				if (plate_id)
				{
					line->second.plates.insert(plate_id.get());
				}
			}
		};

		for (const TopologyHealth::ResolvedTopologies &layer : resolved)
		{
			for (const auto &boundary : layer.boundaries)
			{
				if (!TopologyHealth::is_plate_polygon(*boundary))
				{
					continue;
				}
				if (boundary->plate_id())
				{
					plates.insert(std::make_pair(boundary->plate_id().get(), Plate{ boundary->resolved_topology_boundary() }));
				}
				add_sub_segments(boundary->get_sub_segment_sequence(), boundary->plate_id());
			}
			for (const auto &network : layer.networks)
			{
				add_sub_segments(network->get_boundary_sub_segment_sequence(), network->plate_id());
			}
		}
	}


	//! The furthest that a vertex of @a from is from @a to (km).
	double
	get_furthest_vertex_km(
			const GPlatesMaths::PolylineOnSphere &from,
			const GPlatesMaths::PolylineOnSphere &to)
	{
		double furthest = 0;
		const unsigned int stride = from.number_of_vertices() / MAX_MEASURED_VERTICES + 1;
		unsigned int index = 0;
		for (GPlatesMaths::PolylineOnSphere::vertex_const_iterator vertex = from.vertex_begin();
			vertex != from.vertex_end();
			++vertex, ++index)
		{
			if (index % stride == 0 || index + 1 == from.number_of_vertices())
			{
				furthest = (std::max)(furthest,
						GPlatesMaths::minimum_distance(*vertex, to)->calculate_angle().dval() * EARTH_RADIUS_KM);
			}
		}
		return furthest;
	}


	/**
	 * How far a line moved: the furthest that any vertex of either version is from the other version.
	 * None if it is not a line in both versions.
	 */
	boost::optional<double>
	get_line_move_km(
			const GPlatesMaths::GeometryOnSphere &now,
			const GPlatesMaths::GeometryOnSphere &before)
	{
		const GPlatesMaths::PolylineOnSphere *line_now = dynamic_cast<const GPlatesMaths::PolylineOnSphere *>(&now);
		const GPlatesMaths::PolylineOnSphere *line_before = dynamic_cast<const GPlatesMaths::PolylineOnSphere *>(&before);
		if (!line_now || !line_before)
		{
			return boost::none;
		}

		// Nearly every line is the same in both.
		if (line_now->number_of_vertices() == line_before->number_of_vertices() &&
			std::equal(line_now->vertex_begin(), line_now->vertex_end(), line_before->vertex_begin(),
					[](const GPlatesMaths::PointOnSphere &a, const GPlatesMaths::PointOnSphere &b)
					{
						return GPlatesMaths::dot(a.position_vector(), b.position_vector()).dval() > 1.0 - 1.0e-9;
					}))
		{
			return 0.0;
		}
		return (std::max)(
				get_furthest_vertex_km(*line_now, *line_before),
				get_furthest_vertex_km(*line_before, *line_now));
	}


	void
	set_line_location(
			ModelIssue &issue,
			const GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type &geometry)
	{
		issue.geometry = geometry;
		if (const GPlatesMaths::PolylineOnSphere *line =
				dynamic_cast<const GPlatesMaths::PolylineOnSphere *>(geometry.get()))
		{
			GPlatesMaths::PolylineOnSphere::vertex_const_iterator middle = line->vertex_begin();
			std::advance(middle, line->number_of_vertices() / 2);
			const GPlatesMaths::LatLonPoint centre = GPlatesMaths::make_lat_lon_point(*middle);
			issue.lat = centre.latitude();
			issue.lon = centre.longitude();
		}
	}


	QString
	join_plates(
			const std::set<GPlatesModel::integer_plate_id_type> &plates)
	{
		QStringList ids;
		for (GPlatesModel::integer_plate_id_type plate : plates)
		{
			ids << QString::number(plate);
		}
		return ids.isEmpty() ? QObject::tr("no plate with an ID") : ids.join(", ");
	}


	//! "plate 701" or "no plate".
	QString
	describe_plate(
			long long plate)
	{
		return plate < 0 ? QObject::tr("no plate") : QObject::tr("plate %1").arg(plate);
	}


	/**
	 * The issues of @a analysis that @a other does not have. @a get_id returns a feature ID as it is in
	 * the model's files.
	 */
	std::vector<ModelIssue>
	find_issues_not_in(
			const TopologyHealth::Analysis &analysis,
			const TopologyHealth::Analysis &other,
			const GPlatesAppLogic::BaselineModel &baseline)
	{
		std::map<int/*Region::Type*/, std::set<unsigned int> > other_cells;
		for (const TopologyHealth::Region &region : other.regions)
		{
			other_cells[region.type].insert(region.cells.begin(), region.cells.end());
		}
		const auto get_ids = [&baseline](const ModelIssue &issue)
		{
			QStringList ids;
			for (const QString &id : issue.related_feature_ids)
			{
				ids << baseline.get_original_id(id);
			}
			ids.sort();
			return ids;
		};

		std::vector<bool> other_used(other.issues.size(), false);
		std::vector<ModelIssue> unmatched;
		for (std::size_t n = 0; n < analysis.issues.size(); ++n)
		{
			const ModelIssue &issue = analysis.issues[n];
			if (analysis.issue_regions[n] >= 0)
			{
				const TopologyHealth::Region &region = analysis.regions[analysis.issue_regions[n]];
				const std::set<unsigned int> &same_type = other_cells[region.type];
				const std::size_t num_same = std::count_if(region.cells.begin(), region.cells.end(),
						[&same_type](unsigned int cell) { return same_type.count(cell) != 0; });
				if (2 * num_same < region.cells.size())
				{
					unmatched.push_back(issue);
				}
				continue;
			}

			// A jump is between the same lines, or else (they may have been drawn again) at the same place.
			bool found = false;
			for (int by_place = 0; by_place < 2 && !found; ++by_place)
			{
				for (std::size_t m = 0; m < other.issues.size() && !found; ++m)
				{
					const ModelIssue &candidate = other.issues[m];
					if (other_used[m] || other.issue_regions[m] >= 0 || candidate.category != issue.category)
					{
						continue;
					}
					if (issue.related_feature_ids.isEmpty())
					{
						// A topology that does not resolve.
						found = issue.feature_id && candidate.feature_id &&
								baseline.get_original_id(issue.feature_id.get()) ==
										baseline.get_original_id(candidate.feature_id.get());
					}
					else if (!by_place)
					{
						found = get_ids(issue) == get_ids(candidate);
					}
					else if (issue.magnitude && candidate.magnitude && issue.lat && candidate.lat)
					{
						found = std::fabs(issue.magnitude.get() - candidate.magnitude.get()) <
										0.25 * (std::max)(issue.magnitude.get(), candidate.magnitude.get()) &&
								get_distance_km(issue.lat.get(), issue.lon.get(), candidate.lat.get(), candidate.lon.get()) < 100;
					}
					if (found)
					{
						other_used[m] = true;
					}
				}
			}
			if (!found)
			{
				unmatched.push_back(issue);
			}
		}
		return unmatched;
	}


	QString
	describe_analysis(
			const TopologyHealth::Analysis &analysis)
	{
		return QObject::tr("gaps %1, overlaps %2, %3, %4 not resolved, %5")
				.arg(TopologyHealth::format_area(analysis.gap_area_km2), TopologyHealth::format_area(analysis.overlap_area_km2))
				.arg(count(analysis.num_jumps, QObject::tr("jump")))
				.arg(analysis.num_failed_topologies)
				.arg(count(analysis.num_plate_polygons, QObject::tr("plate polygon")));
	}
}


bool
GPlatesAppLogic::BaselineComparisonProvider::Comparison::is_different() const
{
	return num_new_problems || num_fixed_problems || num_moved_plates ||
			num_added_lines || num_removed_lines || num_moved_lines || changed_area_km2 > 0;
}


void
GPlatesAppLogic::BaselineComparisonProvider::set_baseline(
		const std::shared_ptr<BaselineModel> &baseline)
{
	d_baseline = baseline;
	d_cache.clear();
	ModelIssueRegistry::instance().invalidate_issues();
}


QString
GPlatesAppLogic::BaselineComparisonProvider::name() const
{
	return "Baseline";
}


std::shared_ptr<const GPlatesAppLogic::BaselineComparisonProvider::Comparison>
GPlatesAppLogic::BaselineComparisonProvider::compare(
		ApplicationState &application_state,
		double reconstruction_time)
{
	if (!d_baseline)
	{
		return std::shared_ptr<const Comparison>();
	}

	const std::shared_ptr<const TopologyHealthProvider::Analysis> now =
			d_topology_health->analyse(application_state, reconstruction_time);
	const long long time_key = get_time_key(reconstruction_time);
	const auto cached = d_cache.find(time_key);
	if (cached != d_cache.end() && cached->second->now == now)
	{
		return cached->second;
	}

	const GPlatesModel::integer_plate_id_type anchor_plate_id = application_state.get_current_anchored_plate_id();
	const std::vector<TopologyHealthProvider::ResolvedTopologies> resolved_now =
			d_topology_health->resolve(application_state, reconstruction_time);
	const std::vector<TopologyHealthProvider::ResolvedTopologies> resolved_baseline =
			d_baseline->resolve(reconstruction_time, anchor_plate_id);

	const std::shared_ptr<Comparison> comparison = std::make_shared<Comparison>();
	comparison->now = now;
	comparison->baseline = TopologyHealthProvider::analyse_resolved(
			resolved_baseline, reconstruction_time, now->grid_spacing_degrees);

	const auto add_issue = [&](ModelIssue issue, const char *category, ModelIssue::Severity severity)
	{
		issue.category = category;
		issue.severity = severity;
		issue.time = reconstruction_time;
		comparison->issues.push_back(issue);
	};

	//
	// New and fixed problems.
	//
	const std::vector<ModelIssue> new_problems = find_issues_not_in(*now, *comparison->baseline, *d_baseline);
	for (ModelIssue issue : new_problems)
	{
		issue.title = QObject::tr("New: %1").arg(issue.title);
		add_issue(issue, NEW_CATEGORY, issue.severity);
	}
	const std::vector<ModelIssue> fixed_problems = find_issues_not_in(*comparison->baseline, *now, *d_baseline);
	for (ModelIssue issue : fixed_problems)
	{
		issue.title = QObject::tr("Fixed: %1").arg(d_baseline->get_original_id(issue.title));
		issue.detail = QObject::tr("In the baseline (%1), not any more:\n%2")
				.arg(d_baseline->get_name(), d_baseline->get_original_id(issue.detail));
		if (issue.feature_id)
		{
			issue.feature_id = d_baseline->get_original_id(issue.feature_id.get());
		}
		for (QString &id : issue.related_feature_ids)
		{
			id = d_baseline->get_original_id(id);
		}
		add_issue(issue, FIXED_CATEGORY, ModelIssue::INFO);
	}
	comparison->num_new_problems = new_problems.size();
	comparison->num_fixed_problems = fixed_problems.size();

	//
	// Areas on another plate.
	//
	const std::vector<long long> &plates_now = now->cell_plates;
	const std::vector<long long> &plates_before = comparison->baseline->cell_plates;
	std::set<std::pair<long long, long long> > plate_changes;
	for (std::size_t cell = 0; cell < plates_now.size(); ++cell)
	{
		if (plates_now[cell] != plates_before[cell])
		{
			plate_changes.insert(std::make_pair(plates_before[cell], plates_now[cell]));
		}
	}
	std::vector<ModelIssue> area_issues;
	double unlisted_area_km2 = 0;
	for (const std::pair<long long, long long> &change : plate_changes)
	{
		const auto regions = TopologyHealthProvider::find_cell_regions(
				now->grid_spacing_degrees,
				[&](unsigned int cell)
				{
					return plates_before[cell] == change.first && plates_now[cell] == change.second;
				});
		for (const auto &region : regions)
		{
			comparison->changed_area_km2 += region.first.area_km2;
			if (region.first.area_km2 < MIN_LISTED_AREA_KM2)
			{
				unlisted_area_km2 += region.first.area_km2;
				continue;
			}
			ModelIssue issue = region.second;
			issue.title = QObject::tr("%1 went from %2 to %3")
					.arg(TopologyHealthProvider::format_area(region.first.area_km2),
							describe_plate(change.first), describe_plate(change.second));
			issue.detail = QObject::tr("This area is on %1 now and on %2 in the baseline (%3).")
					.arg(describe_plate(change.second), describe_plate(change.first), d_baseline->get_name());
			if (change.second >= 0)
			{
				issue.plate_id = static_cast<GPlatesModel::integer_plate_id_type>(change.second);
			}
			area_issues.push_back(issue);
		}
	}
	comparison->changed_area_fraction = comparison->changed_area_km2 / EARTH_AREA_KM2;
	std::stable_sort(area_issues.begin(), area_issues.end(),
			[](const ModelIssue &lhs, const ModelIssue &rhs) { return lhs.magnitude.get() > rhs.magnitude.get(); });

	//
	// Plates that are somewhere else.
	//
	plate_map_type plate_polygons_now, plate_polygons_before;
	line_map_type lines_now, lines_before;
	collect_plates_and_lines(resolved_now, nullptr, plate_polygons_now, lines_now);
	collect_plates_and_lines(resolved_baseline, d_baseline.get(), plate_polygons_before, lines_before);

	const ReconstructionTree::non_null_ptr_to_const_type tree_now =
			application_state.get_current_reconstruction().get_default_reconstruction_layer_output()
					->get_reconstruction_tree(reconstruction_time, anchor_plate_id);
	const ReconstructionTree::non_null_ptr_to_const_type tree_before =
			d_baseline->get_reconstruction_tree(reconstruction_time, anchor_plate_id);
	std::vector<ModelIssue> rotation_issues;
	std::set<GPlatesModel::integer_plate_id_type> new_plates, gone_plates;
	for (const auto &plate : plate_polygons_now)
	{
		if (!plate_polygons_before.count(plate.first))
		{
			new_plates.insert(plate.first);
		}

		const GPlatesMaths::UnitQuaternion3D difference = GPlatesMaths::compose(
				tree_now->get_composed_absolute_rotation(plate.first),
				GPlatesMaths::get_reverse(tree_before->get_composed_absolute_rotation(plate.first))).unit_quat();
		if (GPlatesMaths::represents_identity_rotation(difference))
		{
			continue;
		}
		const double degrees = std::fabs(GPlatesMaths::convert_rad_to_deg(
				difference.get_rotation_params(boost::none).angle).dval());
		if (degrees < MIN_ROTATION_DEGREES)
		{
			continue;
		}

		ModelIssue issue;
		issue.title = QObject::tr("Plate %1 is rotated by %2%3 from the baseline")
				.arg(plate.first).arg(degrees, 0, 'f', degrees < 1 ? 2 : 1).arg(QChar(0x00B0));
		issue.detail = QObject::tr("The rotation of plate %1 at %2 Ma, relative to anchor plate %3, differs from the "
				"baseline (%4) by %5%6. The rotation of the plate itself or of one it moves with was changed.")
				.arg(plate.first).arg(reconstruction_time, 0, 'g', 6).arg(anchor_plate_id)
				.arg(d_baseline->get_name()).arg(degrees, 0, 'f', 3).arg(QChar(0x00B0));
		const GPlatesMaths::LatLonPoint centre = GPlatesMaths::make_lat_lon_point(
				GPlatesMaths::PointOnSphere(plate.second.polygon->get_interior_centroid()));
		issue.lat = centre.latitude();
		issue.lon = centre.longitude();
		issue.plate_id = plate.first;
		issue.magnitude = degrees;
		issue.magnitude_unit = QChar(0x00B0);
		issue.geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(plate.second.polygon);
		rotation_issues.push_back(issue);
	}
	for (const auto &plate : plate_polygons_before)
	{
		if (!plate_polygons_now.count(plate.first))
		{
			gone_plates.insert(plate.first);
		}
	}
	comparison->num_moved_plates = rotation_issues.size();
	std::stable_sort(rotation_issues.begin(), rotation_issues.end(),
			[](const ModelIssue &lhs, const ModelIssue &rhs) { return lhs.magnitude.get() > rhs.magnitude.get(); });

	//
	// Lines added, removed or moved.
	//
	std::vector<ModelIssue> line_issues, moved_line_issues;
	for (const auto &line : lines_now)
	{
		const line_map_type::const_iterator before = lines_before.find(line.first);
		ModelIssue issue;
		issue.feature_id = line.first;
		set_line_location(issue, line.second.geometry);
		if (before == lines_before.end())
		{
			++comparison->num_added_lines;
			issue.title = QObject::tr("Line added: %1").arg(line.second.label);
			issue.detail = QObject::tr("%1 (%2) is on the edge of %3 now. In the baseline (%4) no plate uses it at this time.")
					.arg(line.second.label, line.first, join_plates(line.second.plates), d_baseline->get_name());
			line_issues.push_back(issue);
			continue;
		}
		const boost::optional<double> move_km = get_line_move_km(*line.second.geometry, *before->second.geometry);
		if (move_km && move_km.get() >= MIN_LINE_MOVE_KM)
		{
			++comparison->num_moved_lines;
			comparison->old_lines.push_back(before->second.geometry);
			issue.title = QObject::tr("Line moved or redrawn, up to %1 km: %2")
					.arg(move_km.get(), 0, 'f', 0).arg(line.second.label);
			issue.detail = QObject::tr("%1 (%2), on the edge of %3, is up to %4 km from where it is in the baseline (%5).")
					.arg(line.second.label, line.first, join_plates(line.second.plates))
					.arg(move_km.get(), 0, 'f', 0).arg(d_baseline->get_name());
			issue.magnitude = move_km;
			issue.magnitude_unit = "km";
			moved_line_issues.push_back(issue);
		}
	}
	for (const auto &line : lines_before)
	{
		if (lines_now.count(line.first))
		{
			continue;
		}
		++comparison->num_removed_lines;
		comparison->old_lines.push_back(line.second.geometry);
		ModelIssue issue;
		issue.feature_id = line.first;
		set_line_location(issue, line.second.geometry);
		issue.title = QObject::tr("Line no longer used: %1").arg(line.second.label);
		issue.detail = QObject::tr("In the baseline (%1), %2 (%3) is on the edge of %4 at this time. No plate uses it now.")
				.arg(d_baseline->get_name(), line.second.label, line.first, join_plates(line.second.plates));
		line_issues.push_back(issue);
	}
	std::stable_sort(moved_line_issues.begin(), moved_line_issues.end(),
			[](const ModelIssue &lhs, const ModelIssue &rhs) { return lhs.magnitude.get() > rhs.magnitude.get(); });

	for (const ModelIssue &issue : area_issues)
	{
		add_issue(issue, PLATES_CATEGORY, ModelIssue::INFO);
	}
	for (const ModelIssue &issue : rotation_issues)
	{
		add_issue(issue, PLATES_CATEGORY, ModelIssue::INFO);
	}
	for (const ModelIssue &issue : line_issues)
	{
		add_issue(issue, LINES_CATEGORY, ModelIssue::INFO);
	}
	for (const ModelIssue &issue : moved_line_issues)
	{
		add_issue(issue, LINES_CATEGORY, ModelIssue::INFO);
	}

	//
	// The summary.
	//
	ModelIssue summary;
	summary.category = SUMMARY_CATEGORY;
	summary.severity = comparison->num_new_problems ? ModelIssue::WARNING : ModelIssue::INFO;
	summary.time = reconstruction_time;
	if (comparison->is_different())
	{
		summary.title = QObject::tr("Since %1: %2, %3 fixed; %4 % of the globe on another plate")
				.arg(d_baseline->get_name(), count(comparison->num_new_problems, QObject::tr("new problem")))
				.arg(comparison->num_fixed_problems)
				.arg(100 * comparison->changed_area_fraction, 0, 'f', comparison->changed_area_fraction < 0.1 ? 1 : 0);
	}
	else
	{
		summary.title = QObject::tr("No difference from %1 at %2 Ma")
				.arg(d_baseline->get_name()).arg(reconstruction_time, 0, 'g', 6);
	}
	QStringList detail;
	detail << QObject::tr("Now: %1").arg(describe_analysis(*now));
	detail << QObject::tr("Baseline: %1").arg(describe_analysis(*comparison->baseline));
	detail << QObject::tr("%1 on another plate%2").arg(
			TopologyHealthProvider::format_area(comparison->changed_area_km2),
			unlisted_area_km2 > 0
					? QObject::tr(" (%1 of it in areas too small to list)").arg(TopologyHealthProvider::format_area(unlisted_area_km2))
					: QString());
	if (!new_plates.empty())
	{
		detail << QObject::tr("Plates only now: %1").arg(join_plates(new_plates));
	}
	if (!gone_plates.empty())
	{
		detail << QObject::tr("Plates only in the baseline: %1").arg(join_plates(gone_plates));
	}
	detail << QObject::tr("%1 with another rotation").arg(count(comparison->num_moved_plates, QObject::tr("plate")));
	detail << QObject::tr("Boundary lines: %1 added, %2 no longer used, %3 moved or redrawn")
			.arg(comparison->num_added_lines).arg(comparison->num_removed_lines).arg(comparison->num_moved_lines);
	summary.detail = detail.join("\n");
	comparison->issues.insert(comparison->issues.begin(), summary);

	if (d_cache.size() >= MAX_CACHED_TIMES)
	{
		d_cache.clear();
	}
	d_cache[time_key] = comparison;
	return comparison;
}


std::vector<GPlatesAppLogic::ModelIssue>
GPlatesAppLogic::BaselineComparisonProvider::collect_issues(
		ApplicationState &application_state,
		double reconstruction_time)
{
	const std::shared_ptr<const Comparison> comparison = compare(application_state, reconstruction_time);
	return comparison ? comparison->issues : std::vector<ModelIssue>();
}


std::vector<GPlatesAppLogic::ModelIssue>
GPlatesAppLogic::BaselineComparisonProvider::collect_issues_over_time_range(
		ApplicationState &application_state,
		double begin_time,
		double end_time,
		double time_step)
{
	std::vector<ModelIssue> issues;
	time_step = std::fabs(time_step) < 1.0e-6 ? 1.0 : std::fabs(time_step);
	const double direction = end_time >= begin_time ? 1.0 : -1.0;
	const int num_steps = static_cast<int>(std::floor(std::fabs(end_time - begin_time) / time_step + 1.0e-6));
	for (int step = 0; step <= num_steps; ++step)
	{
		const std::shared_ptr<const Comparison> comparison =
				compare(application_state, begin_time + direction * step * time_step);
		if (comparison && comparison->is_different())
		{
			issues.insert(issues.end(), comparison->issues.begin(), comparison->issues.end());
		}
	}
	return issues;
}
