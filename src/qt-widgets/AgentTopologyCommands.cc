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
#include <map>
#include <set>
#include <vector>
#include <boost/optional.hpp>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

#include "AgentTopologyCommands.h"

#include "AgentPresence.h"
#include "ReconstructionViewWidget.h"
#include "TaskPanel.h"
#include "TopologyToolsWidget.h"
#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/GeometryUtils.h"
#include "app-logic/Reconstruction.h"
#include "app-logic/ReconstructionGeometryUtils.h"
#include "app-logic/ReconstructionGeometryVisitor.h"
#include "app-logic/ResolvedTopologicalBoundary.h"
#include "app-logic/ResolvedTopologicalGeometry.h"
#include "app-logic/ResolvedTopologicalLine.h"
#include "app-logic/ResolvedTopologicalNetwork.h"
#include "app-logic/ResolvedTopologicalSection.h"
#include "app-logic/ReconstructLayerProxy.h"
#include "app-logic/ReconstructedFeatureGeometry.h"
#include "app-logic/TopologyGeometryResolverLayerProxy.h"
#include "app-logic/TopologyInternalUtils.h"
#include "app-logic/TopologyNetworkResolverLayerProxy.h"
#include "app-logic/TopologyResolveDiagnostics.h"
#include "app-logic/TopologyUtils.h"

#include "file-io/File.h"

#include "gui/AgentCommandServer.h"
#include "gui/CanvasToolWorkflows.h"
#include "gui/FeatureFocus.h"
#include "gui/TopologySectionsContainer.h"
#include "gui/TopologyTools.h"
#include "gui/ViewportZoom.h"

#include "maths/LatLonPoint.h"
#include "maths/PointOnSphere.h"
#include "maths/PolygonOnSphere.h"
#include "maths/Vector3D.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"
#include "model/FeatureType.h"
#include "model/Model.h"
#include "model/ModelInterface.h"
#include "model/ModelUtils.h"
#include "model/NotificationGuard.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "presentation/ViewState.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlTimePeriod.h"
#include "property-values/GpmlPlateId.h"
#include "property-values/XsString.h"

#include "utils/UnicodeStringUtils.h"

#include "view-operations/RenderedGeometryUtils.h"


namespace
{
	using GPlatesGui::CanvasToolWorkflows;

	//
	// Handles (refs): one per feature, kept for the life of the window.
	//

	struct RefTable
	{
		std::map<QString, QString> by_feature_id;
		std::map<QString, QString> by_ref;
		std::map<QChar, int> next;
	};

	RefTable &
	refs()
	{
		static RefTable table;
		return table;
	}

	QString
	ref_for(
			const QString &feature_id,
			QChar prefix)
	{
		if (feature_id.isEmpty())
		{
			return QString();
		}
		RefTable &table = refs();
		const auto found = table.by_feature_id.find(feature_id);
		if (found != table.by_feature_id.end())
		{
			return found->second;
		}
		const QString ref = QString("%1%2").arg(prefix).arg(++table.next[prefix]);
		table.by_feature_id[feature_id] = ref;
		table.by_ref[ref] = feature_id;
		return ref;
	}

	//! "@S12" / "S12" (a handle from a snapshot) or a feature ID -> the feature ID.
	QString
	resolve_target(
			const QString &target)
	{
		QString t = target.trimmed();
		if (t.startsWith('@'))
		{
			t = t.mid(1);
		}
		const auto found = refs().by_ref.find(t);
		return (found != refs().by_ref.end()) ? found->second : target.trimmed();
	}

	QString
	feature_id_of(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		return feature.is_valid() ? feature->feature_id().get().qstring() : QString();
	}

	QString
	name_of(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		if (!feature.is_valid())
		{
			return QString();
		}
		static const GPlatesModel::PropertyName NAME = GPlatesModel::PropertyName::create_gml("name");
		const boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name =
				GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(feature, NAME);
		return name ? name.get()->get_value().get().qstring().trimmed() : QString();
	}

	QString
	type_of(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		return feature.is_valid() ? feature->feature_type().get_name().qstring() : QString();
	}

	//! "@S12 SubductionZone "Peru-Chile""
	QString
	describe(
			const QString &ref,
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		QString text = "@" + ref + " " + type_of(feature);
		const QString name = name_of(feature);
		if (!name.isEmpty())
		{
			text += " \"" + name + "\"";
		}
		return text;
	}


	/**
	 * The geometry of a reconstruction geometry (reconstructed or resolved).
	 */
	class GetGeometry :
			public GPlatesAppLogic::ConstReconstructionGeometryVisitor
	{
	public:
		using GPlatesAppLogic::ConstReconstructionGeometryVisitor::visit;

		boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> geometry;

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
		}
	};


	//! The mean position of a reconstruction geometry's points (for the agent cursor).
	boost::optional<GPlatesMaths::LatLonPoint>
	centre_of(
			const GPlatesAppLogic::ReconstructionGeometry &reconstruction_geometry)
	{
		GetGeometry get_geometry;
		reconstruction_geometry.accept_visitor(get_geometry);
		if (!get_geometry.geometry)
		{
			return boost::none;
		}
		std::vector<GPlatesMaths::PointOnSphere> points;
		GPlatesAppLogic::GeometryUtils::get_geometry_points(*get_geometry.geometry.get(), points);
		if (points.empty())
		{
			return boost::none;
		}
		// The middle point of a line is on the line; a mean could be off it.
		return GPlatesMaths::make_lat_lon_point(points[points.size() / 2]);
	}


	/**
	 * The reconstruction geometries of @a feature at the current time: the ones drawn now, else
	 * from the active layers (a section's layer is often hidden - only its plates are shown).
	 */
	std::vector<GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type>
	drawn_geometries(
			GPlatesQtWidgets::ViewportWindow &viewport_window,
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		GPlatesViewOperations::RenderedGeometryUtils::reconstruction_geom_seq_type reconstruction_geometries;
		GPlatesViewOperations::RenderedGeometryUtils::get_unique_reconstruction_geometries_observing_feature(
				reconstruction_geometries,
				viewport_window.get_view_state().get_rendered_geometry_collection(),
				feature);
		std::vector<GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type> result(
				reconstruction_geometries.begin(), reconstruction_geometries.end());
		if (!result.empty())
		{
			return result;
		}

		const GPlatesAppLogic::Reconstruction &reconstruction =
				viewport_window.get_application_state().get_current_reconstruction();
		std::vector<GPlatesAppLogic::ReconstructLayerProxy::non_null_ptr_type> reconstruct_proxies;
		reconstruction.get_active_layer_outputs<GPlatesAppLogic::ReconstructLayerProxy>(reconstruct_proxies);
		for (const auto &proxy : reconstruct_proxies)
		{
			std::vector<GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_type> rfgs;
			proxy->get_reconstructed_feature_geometries(rfgs);
			for (const auto &rfg : rfgs)
			{
				if (rfg->get_feature_ref() == feature)
				{
					result.push_back(rfg);
				}
			}
		}
		std::vector<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> topology_proxies;
		reconstruction.get_active_layer_outputs<GPlatesAppLogic::TopologyGeometryResolverLayerProxy>(topology_proxies);
		for (const auto &proxy : topology_proxies)
		{
			std::vector<GPlatesAppLogic::ResolvedTopologicalLine::non_null_ptr_type> lines;
			proxy->get_resolved_topological_lines(lines);
			for (const auto &line : lines)
			{
				if (line->get_feature_ref() == feature)
				{
					result.push_back(line);
				}
			}
			std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_type> boundaries;
			proxy->get_resolved_topological_boundaries(boundaries);
			for (const auto &boundary : boundaries)
			{
				if (boundary->get_feature_ref() == feature)
				{
					result.push_back(boundary);
				}
			}
		}
		std::vector<GPlatesAppLogic::TopologyNetworkResolverLayerProxy::non_null_ptr_type> network_proxies;
		reconstruction.get_active_layer_outputs<GPlatesAppLogic::TopologyNetworkResolverLayerProxy>(network_proxies);
		for (const auto &proxy : network_proxies)
		{
			std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_type> networks;
			proxy->get_resolved_topological_networks(networks);
			for (const auto &network : networks)
			{
				if (network->get_feature_ref() == feature)
				{
					result.push_back(network);
				}
			}
		}
		return result;
	}


	void
	fail(
			QJsonObject &result,
			const QString &error)
	{
		result["ok"] = false;
		result["error"] = error;
	}


	GPlatesQtWidgets::TopologyToolsWidget &
	topology_tools_widget(
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		return viewport_window.task_panel_ptr()->topology_tools_widget();
	}


	//! Which topology tool is active: "build_boundary", "build_network", "build_line", "edit" or none.
	boost::optional<QString>
	active_topology_tool(
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		switch (viewport_window.canvas_tool_workflows().get_active_canvas_tool().second)
		{
		case CanvasToolWorkflows::TOOL_BUILD_BOUNDARY_TOPOLOGY:
			return QString("build_boundary");
		case CanvasToolWorkflows::TOOL_BUILD_NETWORK_TOPOLOGY:
			return QString("build_network");
		case CanvasToolWorkflows::TOOL_BUILD_LINE_TOPOLOGY:
			return QString("build_line");
		case CanvasToolWorkflows::TOOL_EDIT_TOPOLOGY:
			return QString("edit");
		default:
			return boost::none;
		}
	}


	/**
	 * The topology being built/edited: its sections in order (as JSON and as outline lines).
	 */
	QJsonObject
	topology_state(
			GPlatesQtWidgets::ViewportWindow &viewport_window,
			QStringList &lines)
	{
		QJsonObject state;
		const boost::optional<QString> tool = active_topology_tool(viewport_window);
		if (!tool)
		{
			state["tool"] = QJsonValue();
			lines << "Topology tool: none (\"topology\" with \"action\": \"build\" or \"edit\" starts one)";
			return state;
		}
		state["tool"] = tool.get();

		GPlatesGui::TopologySectionsContainer &container =
				viewport_window.get_view_state().get_topology_boundary_sections_container();
		state["insertion_point"] = static_cast<int>(container.insertion_point());

		lines << QString("Topology tool: %1, %2 section(s), next section goes at index %3:")
				.arg(tool.get()).arg(container.size()).arg(container.insertion_point());
		QJsonArray sections;
		for (GPlatesGui::TopologySectionsContainer::size_type i = 0; i < container.size(); ++i)
		{
			const GPlatesGui::TopologySectionsContainer::TableRow &row = container.at(i);
			const GPlatesModel::FeatureHandle::weak_ref feature = row.get_feature_ref();
			const QString feature_id = row.get_feature_id().get().qstring();
			const QString ref = ref_for(feature_id, 'S');
			QJsonObject section;
			section["index"] = static_cast<int>(i);
			section["ref"] = "@" + ref;
			section["feature_id"] = feature_id;
			section["name"] = name_of(feature);
			section["type"] = type_of(feature);
			section["reverse"] = row.get_reverse();
			sections.push_back(section);
			lines << QString("  %1  %2%3").arg(i).arg(describe(ref, feature))
					.arg(row.get_reverse() ? "  (reversed)" : "");
		}
		state["sections"] = sections;
		return state;
	}


	//
	// snapshot
	//

	struct PlateInfo
	{
		QString ref;
		GPlatesModel::FeatureHandle::weak_ref feature;
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id;
		bool is_network;
		GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon;
		std::vector<std::pair<GPlatesModel::FeatureHandle::weak_ref, bool> > sections;  // reverse
	};


	void
	execute_snapshot(
			GPlatesQtWidgets::ViewportWindow &viewport_window,
			const QJsonObject &command,
			QJsonObject &result)
	{
		GPlatesAppLogic::ApplicationState &application_state = viewport_window.get_application_state();
		const double time = application_state.get_current_reconstruction_time();
		const GPlatesAppLogic::Reconstruction &reconstruction = application_state.get_current_reconstruction();

		std::vector<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> geometry_proxies;
		reconstruction.get_active_layer_outputs<GPlatesAppLogic::TopologyGeometryResolverLayerProxy>(geometry_proxies);
		std::vector<GPlatesAppLogic::TopologyNetworkResolverLayerProxy::non_null_ptr_type> network_proxies;
		reconstruction.get_active_layer_outputs<GPlatesAppLogic::TopologyNetworkResolverLayerProxy>(network_proxies);

		std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_type> boundaries;
		std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_type> networks;
		std::vector<GPlatesAppLogic::TopologyResolveDiagnostics::Failure> failures;
		for (const auto &proxy : geometry_proxies)
		{
			const GPlatesAppLogic::ReconstructHandle::type handle =
					proxy->get_resolved_topological_boundaries(boundaries, time);
			const auto layer_failures = GPlatesAppLogic::TopologyResolveDiagnostics::get_failures(handle);
			failures.insert(failures.end(), layer_failures.begin(), layer_failures.end());
		}
		for (const auto &proxy : network_proxies)
		{
			const GPlatesAppLogic::ReconstructHandle::type handle =
					proxy->get_resolved_topological_networks(networks, time);
			const auto layer_failures = GPlatesAppLogic::TopologyResolveDiagnostics::get_failures(handle);
			failures.insert(failures.end(), layer_failures.begin(), layer_failures.end());
		}

		// What is in view: the plates with a vertex within (about) the visible radius of the view
		// centre, or containing it. "scope": "all" lists every plate.
		const boost::optional<GPlatesMaths::LatLonPoint> centre =
				viewport_window.reconstruction_view_widget().camera_llp();
		const double zoom_percent = viewport_window.get_view_state().get_viewport_zoom().zoom_percent();
		const bool all = (command.value("scope").toString() == "all") || !centre;
		const double radius_degrees = std::min(180.0, 95.0 * 100.0 / std::max(zoom_percent, 1.0));
		const double cos_radius = std::cos(radius_degrees * GPlatesMaths::PI / 180.0);
		boost::optional<GPlatesMaths::PointOnSphere> centre_point;
		if (centre)
		{
			centre_point = GPlatesMaths::make_point_on_sphere(centre.get());
		}
		const auto in_view = [&](const GPlatesMaths::PolygonOnSphere &polygon)
		{
			if (all)
			{
				return true;
			}
			if (polygon.is_point_in_polygon(centre_point.get()))
			{
				return true;
			}
			for (auto vertex = polygon.exterior_ring_vertex_begin(); vertex != polygon.exterior_ring_vertex_end(); ++vertex)
			{
				if (GPlatesMaths::dot(vertex->position_vector(), centre_point->position_vector()).dval() >= cos_radius)
				{
					return true;
				}
			}
			return false;
		};

		std::vector<PlateInfo> plates;
		for (const auto &boundary : boundaries)
		{
			if (!in_view(*boundary->resolved_topology_boundary()))
			{
				continue;
			}
			PlateInfo plate{ QString(), boundary->get_feature_ref(), boundary->plate_id(), false,
					boundary->resolved_topology_boundary(), {} };
			plate.ref = ref_for(feature_id_of(plate.feature), 'P');
			for (const auto &sub_segment : boundary->get_sub_segment_sequence())
			{
				plate.sections.push_back(std::make_pair(sub_segment->get_feature_ref(), sub_segment->get_use_reverse()));
			}
			plates.push_back(plate);
		}
		for (const auto &network : networks)
		{
			if (!in_view(*network->boundary_polygon()))
			{
				continue;
			}
			PlateInfo plate{ QString(), network->get_feature_ref(), network->plate_id(), true,
					network->boundary_polygon(), {} };
			plate.ref = ref_for(feature_id_of(plate.feature), 'N');
			for (const auto &sub_segment : network->get_boundary_sub_segment_sequence())
			{
				plate.sections.push_back(std::make_pair(sub_segment->get_feature_ref(), sub_segment->get_use_reverse()));
			}
			plates.push_back(plate);
		}
		std::sort(plates.begin(), plates.end(),
				[](const PlateInfo &a, const PlateInfo &b) { return a.plate_id.get_value_or(0) < b.plate_id.get_value_or(0); });

		// Which plates are on each side of each section.
		std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> const_boundaries(
				boundaries.begin(), boundaries.end());
		std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_to_const_type> const_networks(
				networks.begin(), networks.end());
		std::vector<GPlatesAppLogic::ResolvedTopologicalSection::non_null_ptr_type> resolved_sections;
		GPlatesAppLogic::TopologyUtils::find_resolved_topological_sections(
				resolved_sections, const_boundaries, const_networks);
		std::map<QString, std::set<QString> > left_of, right_of;   // section feature ID -> topology feature IDs
		for (const auto &resolved_section : resolved_sections)
		{
			const GPlatesModel::FeatureHandle::const_weak_ref section_feature = resolved_section->get_feature_ref();
			const QString section_id = section_feature.is_valid()
					? section_feature->feature_id().get().qstring() : QString();
			for (const auto &shared_sub_segment : resolved_section->get_shared_sub_segments())
			{
				for (const auto &sharing : shared_sub_segment->get_sharing_resolved_topologies())
				{
					boost::optional<GPlatesModel::FeatureHandle::weak_ref> topology_feature =
							GPlatesAppLogic::ReconstructionGeometryUtils::get_feature_ref(sharing.resolved_topology);
					if (!topology_feature)
					{
						continue;
					}
					(sharing.is_resolved_topology_on_left() ? left_of : right_of)[section_id]
							.insert(feature_id_of(topology_feature.get()));
				}
			}
		}
		std::map<QString, QString> plate_label;    // topology feature ID -> "@P3 Nazca"
		for (const PlateInfo &plate : plates)
		{
			const QString name = name_of(plate.feature);
			plate_label[feature_id_of(plate.feature)] = "@" + plate.ref + (name.isEmpty() ? QString() : " " + name);
		}
		const auto side_labels = [&](const std::set<QString> &topology_ids)
		{
			QStringList labels;
			for (const QString &id : topology_ids)
			{
				const auto found = plate_label.find(id);
				labels << ((found != plate_label.end()) ? found->second : ("@" + ref_for(id, 'P') + " (out of view)"));
			}
			return labels;
		};

		//
		// The outline and the JSON.
		//
		QStringList lines;
		const GPlatesModel::integer_plate_id_type anchor = application_state.get_current_anchored_plate_id();
		lines << QString("VibePlates  time %1 Ma  anchor %2  view %3%4  zoom %5%")
				.arg(time).arg(anchor)
				.arg(centre ? QString("centre %1, %2").arg(centre->latitude(), 0, 'f', 1).arg(centre->longitude(), 0, 'f', 1)
						: QString("(map centre off the map)"))
				.arg(all ? "  (all plates)" : "")
				.arg(zoom_percent, 0, 'f', 0);

		QJsonArray plates_json;
		std::map<QString, GPlatesModel::FeatureHandle::weak_ref> sections_seen;  // ref -> feature
		lines << QString("Plates%1 (%2):").arg(all ? "" : " in view").arg(plates.size());
		for (const PlateInfo &plate : plates)
		{
			const QString name = name_of(plate.feature);
			QString line = QString("  @%1 %2%3 [%4] %5")
					.arg(plate.ref)
					.arg(plate.is_network ? "network " : "")
					.arg(name.isEmpty() ? QString("(no name)") : name)
					.arg(plate.plate_id ? QString::number(plate.plate_id.get()) : QString("-"))
					.arg(type_of(plate.feature));
			lines << line;

			QStringList section_refs;
			QJsonArray sections_json;
			for (const auto &section : plate.sections)
			{
				const QString section_ref = ref_for(feature_id_of(section.first), 'S');
				sections_seen[section_ref] = section.first;
				section_refs << ("@" + section_ref + (section.second ? "~" : ""));
				QJsonObject section_json;
				section_json["ref"] = "@" + section_ref;
				section_json["feature_id"] = feature_id_of(section.first);
				section_json["reverse"] = section.second;
				sections_json.push_back(section_json);
			}
			lines << "      sections: " + section_refs.join(" ");

			QJsonObject plate_json;
			plate_json["ref"] = "@" + plate.ref;
			plate_json["feature_id"] = feature_id_of(plate.feature);
			plate_json["name"] = name;
			plate_json["type"] = type_of(plate.feature);
			plate_json["plate_id"] = plate.plate_id ? QJsonValue(static_cast<qint64>(plate.plate_id.get())) : QJsonValue();
			plate_json["network"] = plate.is_network;
			plate_json["sections"] = sections_json;
			plates_json.push_back(plate_json);
		}

		QJsonObject sections_json;
		lines << QString("Sections (%1; \"~\" after a handle above = used reversed):").arg(sections_seen.size());
		for (const auto &entry : sections_seen)
		{
			const QString section_id = feature_id_of(entry.second);
			const QStringList left = side_labels(left_of[section_id]);
			const QStringList right = side_labels(right_of[section_id]);
			lines << QString("  %1  left: %2 | right: %3")
					.arg(describe(entry.first, entry.second))
					.arg(left.isEmpty() ? "-" : left.join(", "))
					.arg(right.isEmpty() ? "-" : right.join(", "));
			QJsonObject section_json;
			section_json["feature_id"] = section_id;
			section_json["name"] = name_of(entry.second);
			section_json["type"] = type_of(entry.second);
			section_json["left"] = QJsonArray::fromStringList(left);
			section_json["right"] = QJsonArray::fromStringList(right);
			sections_json["@" + entry.first] = section_json;
		}

		QJsonArray failures_json;
		if (!failures.empty())
		{
			lines << QString("Did not resolve at %1 Ma (%2):").arg(time).arg(failures.size());
		}
		for (const auto &failure : failures)
		{
			const QString feature_id = failure.feature_id.get().qstring();
			const GPlatesModel::FeatureHandle::weak_ref feature = GPlatesModel::ModelUtils::find_feature(feature_id);
			const QString ref = ref_for(feature_id, failure.kind == GPlatesAppLogic::TopologyResolveDiagnostics::NETWORK ? 'N' : 'P');
			QStringList found;
			for (const auto &section_id : failure.found_section_feature_ids)
			{
				found << ("@" + ref_for(section_id.get().qstring(), 'S'));
			}
			const QString reason = failure.antipodal_points
					? QString("two consecutive points are antipodal")
					: QString("only %1 point(s) joined from %2 section(s) existing now")
							.arg(failure.points.size()).arg(found.size());
			lines << QString("  %1: %2; sections existing now: %3")
					.arg(describe(ref, feature)).arg(reason).arg(found.isEmpty() ? "none" : found.join(" "));
			QJsonObject failure_json;
			failure_json["ref"] = "@" + ref;
			failure_json["feature_id"] = feature_id;
			failure_json["name"] = name_of(feature);
			failure_json["reason"] = reason;
			failure_json["sections"] = QJsonArray::fromStringList(found);
			failures_json.push_back(failure_json);
		}

		result["topology"] = topology_state(viewport_window, lines);

		result["ok"] = true;
		result["time"] = time;
		result["anchor_plate_id"] = static_cast<qint64>(anchor);
		result["plates"] = plates_json;
		result["sections"] = sections_json;
		result["failures"] = failures_json;
		result["outline"] = lines.join("\n");
	}


	//
	// topology
	//

	bool
	choose_tool(
			GPlatesQtWidgets::ViewportWindow &viewport_window,
			CanvasToolWorkflows::ToolType tool)
	{
		viewport_window.canvas_tool_workflows().choose_canvas_tool(CanvasToolWorkflows::WORKFLOW_TOPOLOGY, tool);
		return viewport_window.canvas_tool_workflows().get_active_canvas_tool().second == tool;
	}


	/**
	 * Focuses @a feature with a drawn reconstruction geometry that @a accept accepts. Returns that
	 * geometry, or none (with @a error set).
	 */
	template <typename AcceptType>
	boost::optional<GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type>
	focus_feature(
			GPlatesQtWidgets::ViewportWindow &viewport_window,
			const GPlatesModel::FeatureHandle::weak_ref &feature,
			const AcceptType &accept,
			QString &error)
	{
		const double time = viewport_window.get_application_state().get_current_reconstruction_time();
		const std::vector<GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type> geometries =
				drawn_geometries(viewport_window, feature);
		if (geometries.empty())
		{
			error = QString("%1 has no geometry at %2 Ma (the time is outside its valid time, "
					"or its layer is disabled).").arg(describe(ref_for(feature_id_of(feature), 'S'), feature)).arg(time);
			return boost::none;
		}
		for (const auto &geometry : geometries)
		{
			if (accept(geometry))
			{
				viewport_window.get_view_state().get_feature_focus().set_focus(feature, geometry);
				return geometry;
			}
		}
		error = QString("%1 cannot be used here (wrong kind of geometry for this topology).")
				.arg(describe(ref_for(feature_id_of(feature), 'S'), feature));
		return boost::none;
	}


	void
	execute_topology(
			GPlatesQtWidgets::ViewportWindow &viewport_window,
			const QJsonObject &command,
			QJsonObject &result)
	{
		const QString action = command.value("action").toString();
		GPlatesQtWidgets::AgentPresence *presence = GPlatesQtWidgets::AgentPresence::instance();
		GPlatesGui::TopologySectionsContainer &container =
				viewport_window.get_view_state().get_topology_boundary_sections_container();
		GPlatesQtWidgets::TopologyToolsWidget &widget = topology_tools_widget(viewport_window);

		const auto finish = [&]()
		{
			QStringList lines;
			result["state"] = topology_state(viewport_window, lines);
			result["outline"] = lines.join("\n");
			if (!result.contains("ok"))
			{
				result["ok"] = true;
			}
		};

		if (action == "state" || action.isEmpty())
		{
			finish();
			return;
		}

		// Everything else edits: only while the agent has control.
		if (presence && !presence->check_agent_has_control(result))
		{
			return;
		}

		if (action == "build")
		{
			const QString type = command.value("type").toString("boundary");
			const CanvasToolWorkflows::ToolType tool =
					(type == "network") ? CanvasToolWorkflows::TOOL_BUILD_NETWORK_TOPOLOGY :
					(type == "line") ? CanvasToolWorkflows::TOOL_BUILD_LINE_TOPOLOGY :
					CanvasToolWorkflows::TOOL_BUILD_BOUNDARY_TOPOLOGY;
			choose_tool(viewport_window, CanvasToolWorkflows::TOOL_CLICK_GEOMETRY);
			viewport_window.get_view_state().get_feature_focus().unset_focus();
			if (!choose_tool(viewport_window, tool))
			{
				fail(result, "Could not start the Build Topology tool.");
				return;
			}
			if (presence)
			{
				presence->say(QString("Building a new %1 topology").arg(type));
			}
			finish();
			return;
		}

		if (action == "edit")
		{
			const QString feature_id = resolve_target(command.value("topology").toString());
			const GPlatesModel::FeatureHandle::weak_ref feature = GPlatesModel::ModelUtils::find_feature(feature_id);
			if (!feature.is_valid())
			{
				fail(result, QString("No loaded feature \"%1\" (give a handle like \"@P3\" or a feature ID).")
						.arg(command.value("topology").toString()));
				return;
			}
			// Leave any topology tool first: on deactivation it restores the focus it saved,
			// which would replace the focus set below.
			choose_tool(viewport_window, CanvasToolWorkflows::TOOL_CLICK_GEOMETRY);
			QString error;
			const auto geometry = focus_feature(viewport_window, feature,
					[](const GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type &rg)
					{
						// The resolved topology itself (not, eg, a reconstructed geometry of the feature).
						return dynamic_cast<const GPlatesAppLogic::ResolvedTopologicalGeometry *>(rg.get()) != NULL ||
								dynamic_cast<const GPlatesAppLogic::ResolvedTopologicalNetwork *>(rg.get()) != NULL;
					},
					error);
			if (!geometry)
			{
				fail(result, error);
				return;
			}
			if (!choose_tool(viewport_window, CanvasToolWorkflows::TOOL_EDIT_TOPOLOGY))
			{
				fail(result, QString("%1 is not a topology that can be edited.")
						.arg(describe(ref_for(feature_id, 'P'), feature)));
				return;
			}
			if (presence)
			{
				presence->say("Editing " + describe(ref_for(feature_id, 'P'), feature), centre_of(*geometry.get()));
			}
			finish();
			return;
		}

		const boost::optional<QString> tool = active_topology_tool(viewport_window);
		if (action == "cancel")
		{
			choose_tool(viewport_window, CanvasToolWorkflows::TOOL_CLICK_GEOMETRY);
			if (presence)
			{
				presence->say("Cancelled the topology edit");
			}
			finish();
			return;
		}
		if (!tool)
		{
			fail(result, "No topology is being built or edited: use \"action\": \"build\" or \"edit\" first.");
			return;
		}

		if (action == "add")
		{
			QJsonArray targets = command.value("sections").toArray();
			if (targets.isEmpty() && command.value("section").isString())
			{
				targets.push_back(command.value("section"));
			}
			if (targets.isEmpty())
			{
				fail(result, "\"add\" needs \"sections\": [handles or feature IDs] (or \"section\").");
				return;
			}
			const bool interior = command.value("interior").toBool(false);
			if (command.value("at").isDouble())
			{
				const int at = command.value("at").toInt();
				if (at < 0 || at > static_cast<int>(container.size()))
				{
					fail(result, QString("\"at\" must be 0 to %1.").arg(container.size()));
					return;
				}
				container.move_insertion_point(at);
			}

			const QString topology_type = tool.get();
			QJsonArray added, not_added;
			for (const QJsonValue &target_json : targets)
			{
				const QString target = target_json.toString();
				const QString feature_id = resolve_target(target);
				const GPlatesModel::FeatureHandle::weak_ref feature = GPlatesModel::ModelUtils::find_feature(feature_id);
				if (!feature.is_valid())
				{
					QJsonObject problem;
					problem["section"] = target;
					problem["error"] = "no loaded feature with this handle or feature ID";
					not_added.push_back(problem);
					continue;
				}

				QString error;
				const auto geometry = focus_feature(viewport_window, feature,
						[&](const GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type &rg)
						{
							if (topology_type == "build_line")
							{
								return GPlatesAppLogic::TopologyInternalUtils::can_use_as_resolved_line_topological_section(rg);
							}
							if (topology_type == "build_network")
							{
								return GPlatesAppLogic::TopologyInternalUtils::can_use_as_resolved_network_topological_section(rg);
							}
							return GPlatesAppLogic::TopologyInternalUtils::can_use_as_resolved_boundary_topological_section(rg) ||
									GPlatesAppLogic::TopologyInternalUtils::can_use_as_resolved_network_topological_section(rg);
						},
						error);
				if (!geometry)
				{
					QJsonObject problem;
					problem["section"] = target;
					problem["error"] = error;
					not_added.push_back(problem);
					continue;
				}

				if (presence)
				{
					presence->say("Adding " + describe(ref_for(feature_id, 'S'), feature), centre_of(*geometry.get()));
				}
				const GPlatesGui::TopologySectionsContainer::size_type size_before = container.size();
				if (interior)
				{
					widget.handle_add_to_interior();
				}
				else
				{
					widget.handle_add_to_boundary();
				}
				if (container.size() == size_before && !interior)
				{
					QJsonObject problem;
					problem["section"] = target;
					problem["error"] = "not added (already in this topology, or not usable as a section here)";
					not_added.push_back(problem);
					continue;
				}
				added.push_back("@" + ref_for(feature_id, 'S'));
			}
			result["added"] = added;
			if (!not_added.isEmpty())
			{
				result["not_added"] = not_added;
				result["ok"] = added.size() > 0;
				if (added.isEmpty())
				{
					result["error"] = "No section was added (see \"not_added\").";
				}
			}
			finish();
			return;
		}

		if (action == "remove")
		{
			int index = -1;
			if (command.value("index").isDouble())
			{
				index = command.value("index").toInt();
			}
			else if (command.value("section").isString())
			{
				const QString feature_id = resolve_target(command.value("section").toString());
				for (GPlatesGui::TopologySectionsContainer::size_type i = 0; i < container.size(); ++i)
				{
					if (container.at(i).get_feature_id().get().qstring() == feature_id)
					{
						index = static_cast<int>(i);
						break;
					}
				}
			}
			if (index < 0 || index >= static_cast<int>(container.size()))
			{
				fail(result, QString("\"remove\" needs \"index\" (0 to %1) or \"section\" (a section of this topology).")
						.arg(static_cast<int>(container.size()) - 1));
				return;
			}
			const GPlatesModel::FeatureHandle::weak_ref feature = container.at(index).get_feature_ref();
			if (presence)
			{
				presence->say("Removing " + describe(ref_for(feature_id_of(feature), 'S'), feature));
			}
			container.remove_at(index);
			finish();
			return;
		}

		if (action == "apply")
		{
			if (tool.get() != "edit")
			{
				fail(result, "\"apply\" saves an edited topology; a new one is made with \"create\".");
				return;
			}
			if (!widget.get_topology_tools().create_topological_geometry_property())
			{
				fail(result, "The topology has too few sections to apply.");
				return;
			}
			if (presence)
			{
				presence->say("Applying the topology edit");
			}
			widget.handle_apply();
			finish();
			return;
		}

		if (action == "create")
		{
			if (!tool.get().startsWith("build_"))
			{
				fail(result, "\"create\" makes the topology being built; an edited one is saved with \"apply\".");
				return;
			}
			if (tool.get() == "build_line")
			{
				fail(result, "Creating a topological line by command is not supported yet - use the Create button.");
				return;
			}
			const boost::optional<GPlatesModel::PropertyValue::non_null_ptr_type> topology_property =
					widget.get_topology_tools().create_topological_geometry_property();
			if (!topology_property)
			{
				fail(result, "The topology has too few sections to create.");
				return;
			}

			const bool is_network = (tool.get() == "build_network");
			const GPlatesModel::FeatureType feature_type = GPlatesModel::FeatureType::create_gpml(
					command.value("feature_type").toString(
							is_network ? "TopologicalNetwork" : "TopologicalClosedPlateBoundary").remove("gpml:"));
			const GPlatesModel::PropertyName topology_property_name =
					GPlatesModel::PropertyName::create_gpml(is_network ? "network" : "boundary");

			// The feature collection: "file" (a loaded file's path), else the first section's file.
			boost::optional<GPlatesModel::FeatureCollectionHandle::weak_ref> collection;
			const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> files =
					viewport_window.get_application_state().get_feature_collection_file_state().get_loaded_files();
			const QString file = command.value("file").toString();
			for (const auto &file_ref : files)
			{
				const GPlatesModel::FeatureCollectionHandle::weak_ref fc = file_ref.get_file().get_feature_collection();
				if (!fc.is_valid())
				{
					continue;
				}
				if (!file.isEmpty())
				{
					if (QDir::cleanPath(file_ref.get_file().get_file_info().get_qfileinfo().absoluteFilePath()) ==
						QDir::cleanPath(QFileInfo(file).absoluteFilePath()))
					{
						collection = fc;
						break;
					}
				}
				else if (container.size() > 0 && container.at(0).get_feature_ref().is_valid() &&
						container.at(0).get_feature_ref()->parent_ptr() == fc.handle_ptr())
				{
					collection = fc;
					break;
				}
			}
			if (!collection)
			{
				fail(result, file.isEmpty()
						? QString("Could not tell which file to put the topology in: give \"file\" (a loaded file's path).")
						: QString("\"%1\" is not a loaded file.").arg(file));
				return;
			}

			const GPlatesModel::FeatureHandle::non_null_ptr_type feature = GPlatesModel::FeatureHandle::create(feature_type);
			QStringList problems;
			const auto add_property = [&](const GPlatesModel::PropertyName &name, const GPlatesModel::PropertyValue::non_null_ptr_type &value)
			{
				GPlatesModel::ModelUtils::TopLevelPropertyError::Type error_code;
				const boost::optional<GPlatesModel::TopLevelProperty::non_null_ptr_type> property =
						GPlatesModel::ModelUtils::create_top_level_property(name, value, feature_type, true, &error_code);
				if (property)
				{
					feature->add(property.get());
				}
				else
				{
					problems << QString("%1: %2").arg(name.build_aliased_name().qstring())
							.arg(GPlatesModel::ModelUtils::get_error_message(error_code));
				}
			};
			add_property(topology_property_name, topology_property.get());
			if (command.value("name").isString())
			{
				add_property(GPlatesModel::PropertyName::create_gml("name"),
						GPlatesPropertyValues::XsString::create(
								GPlatesUtils::make_icu_string_from_qstring(command.value("name").toString())));
			}
			if (command.value("plate_id").isDouble())
			{
				add_property(GPlatesModel::PropertyName::create_gpml("reconstructionPlateId"),
						GPlatesPropertyValues::GpmlPlateId::create(
								static_cast<GPlatesModel::integer_plate_id_type>(command.value("plate_id").toDouble())));
			}
			const auto time_instant = [](const QJsonValue &value, bool begin)
			{
				return value.isDouble()
						? GPlatesPropertyValues::GeoTimeInstant(value.toDouble())
						: (begin ? GPlatesPropertyValues::GeoTimeInstant::create_distant_past()
								: GPlatesPropertyValues::GeoTimeInstant::create_distant_future());
			};
			add_property(GPlatesModel::PropertyName::create_gml("validTime"),
					GPlatesModel::ModelUtils::create_gml_time_period(
							time_instant(command.value("begin"), true), time_instant(command.value("end"), false)));
			if (!problems.isEmpty())
			{
				fail(result, "Could not create the topology: " + problems.join("; "));
				return;
			}

			{
				GPlatesModel::NotificationGuard model_notification_guard(
						*viewport_window.get_application_state().get_model_interface().access_model());
				collection.get()->add(feature);
			}

			const QString feature_id = feature->feature_id().get().qstring();
			const QString ref = ref_for(feature_id, is_network ? 'N' : 'P');
			if (presence)
			{
				presence->say("Created " + describe(ref, feature->reference()));
			}
			choose_tool(viewport_window, CanvasToolWorkflows::TOOL_CLICK_GEOMETRY);
			result["created"] = "@" + ref;
			result["feature_id"] = feature_id;
			finish();
			return;
		}

		fail(result, QString("Unknown \"action\" \"%1\": state, build, edit, add, remove, apply, create, cancel.")
				.arg(action));
	}
}


void
GPlatesQtWidgets::AgentTopologyCommands::install(
		ViewportWindow &viewport_window)
{
	ViewportWindow *window = &viewport_window;
	GPlatesGui::AgentCommandServer::register_command(
			"snapshot",
			[window](const QJsonObject &command, QJsonObject &result)
			{
				execute_snapshot(*window, command, result);
			});
	GPlatesGui::AgentCommandServer::register_command(
			"topology",
			[window](const QJsonObject &command, QJsonObject &result)
			{
				execute_topology(*window, command, result);
			});
}
