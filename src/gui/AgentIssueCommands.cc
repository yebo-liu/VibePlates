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
#include <memory>
#include <vector>
#include <QAction>
#include <QApplication>
#include <QJsonArray>
#include <QJsonValue>
#include <QWidget>

#include "AgentIssueCommands.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/ModelIssues.h"
#include "app-logic/TopologyHealth.h"


namespace
{
	//! TopologyHealthOverlay::SHOW_ACTION_OBJECT_NAME (qt-widgets).
	const char *const SHOW_OVERLAY_ACTION_OBJECT_NAME = "action_Show_Gaps_And_Overlaps";


	QString
	severity_name(
			GPlatesAppLogic::ModelIssue::Severity severity)
	{
		switch (severity)
		{
		case GPlatesAppLogic::ModelIssue::ERROR:
			return "error";
		case GPlatesAppLogic::ModelIssue::WARNING:
			return "warning";
		case GPlatesAppLogic::ModelIssue::INFO:
		default:
			return "info";
		}
	}


	QJsonObject
	issue_to_json(
			const GPlatesAppLogic::ModelIssue &issue)
	{
		QJsonObject json;
		if (!issue.id.isEmpty())
		{
			json["id"] = issue.id;
		}
		json["severity"] = severity_name(issue.severity);
		json["category"] = issue.category;
		json["title"] = issue.title;
		json["detail"] = issue.detail;
		json["time"] = issue.time ? QJsonValue(issue.time.get()) : QJsonValue();
		json["lat"] = issue.lat ? QJsonValue(issue.lat.get()) : QJsonValue();
		json["lon"] = issue.lon ? QJsonValue(issue.lon.get()) : QJsonValue();
		json["feature_id"] = issue.feature_id ? QJsonValue(issue.feature_id.get()) : QJsonValue();
		json["plate_id"] = issue.plate_id ? QJsonValue(static_cast<double>(issue.plate_id.get())) : QJsonValue();
		json["magnitude"] = issue.magnitude ? QJsonValue(issue.magnitude.get()) : QJsonValue();
		json["magnitude_unit"] = issue.magnitude_unit;
		json["has_geometry"] = static_cast<bool>(issue.geometry);
		return json;
	}


	QJsonObject
	topology_summary_to_json(
			const GPlatesAppLogic::TopologyHealthProvider::Analysis &analysis)
	{
		QJsonObject json;
		json["time"] = analysis.reconstruction_time;
		json["gap_km2"] = std::round(analysis.gap_area_km2);
		json["rigid_gap_km2"] = std::round(analysis.rigid_gap_area_km2);
		json["overlap_km2"] = std::round(analysis.overlap_area_km2);
		json["plate_polygons"] = static_cast<int>(analysis.num_plate_polygons);
		json["networks"] = static_cast<int>(analysis.num_networks);
		json["failed_topologies"] = static_cast<int>(analysis.num_failed_topologies);
		json["rubber_band_joins"] = static_cast<int>(analysis.num_rubber_band_joins);
		json["jumps"] = static_cast<int>(analysis.num_jumps);
		json["regions"] = static_cast<int>(analysis.regions.size());
		json["grid_spacing"] = analysis.grid_spacing_degrees;
		json["compute_seconds"] = analysis.compute_seconds;
		return json;
	}


	void
	fail(
			QJsonObject &result,
			const QString &error)
	{
		result["ok"] = false;
		result["error"] = error;
	}


	void
	execute_get_issues(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesAppLogic::ApplicationState &application_state)
	{
		const bool time_range = command.contains("begin") || command.contains("end") || command.contains("step");
		double begin_time = 0, end_time = 0, time_step = 0;
		if (time_range)
		{
			if (!command.value("begin").isDouble() || !command.value("end").isDouble())
			{
				fail(result, "A time-range scan needs numbers \"begin\" and \"end\" (Ma), and optionally \"step\" (default 1).");
				return;
			}
			begin_time = command.value("begin").toDouble();
			end_time = command.value("end").toDouble();
			time_step = std::fabs(command.value("step").toDouble(1.0));
			if (time_step <= 0 || std::fabs(end_time - begin_time) / time_step > 10000)
			{
				fail(result, "\"step\" must be positive and give at most 10000 times.");
				return;
			}
		}

		// View > Show Gaps and Overlaps (the action lives in the main window).
		if (command.contains("show_overlay"))
		{
			if (!command.value("show_overlay").isBool())
			{
				fail(result, "\"show_overlay\" must be true or false.");
				return;
			}
			QAction *overlay_action = NULL;
			for (QWidget *widget : QApplication::topLevelWidgets())
			{
				overlay_action = widget->findChild<QAction *>(SHOW_OVERLAY_ACTION_OBJECT_NAME);
				if (overlay_action)
				{
					break;
				}
			}
			if (!overlay_action)
			{
				fail(result, "The gaps-and-overlaps overlay is not available.");
				return;
			}
			overlay_action->setChecked(command.value("show_overlay").toBool());
			result["show_overlay"] = overlay_action->isChecked();
		}

		const QString provider_name = command.value("provider").toString();

		const std::vector<std::shared_ptr<GPlatesAppLogic::ModelIssueProvider> > &providers =
				GPlatesAppLogic::ModelIssueRegistry::instance().get_providers();

		QJsonArray providers_json;
		QJsonArray topology_summaries;
		int issue_count = 0;
		bool provider_found = false;
		for (const std::shared_ptr<GPlatesAppLogic::ModelIssueProvider> &provider : providers)
		{
			if (!provider_name.isEmpty() && provider->name() != provider_name)
			{
				continue;
			}
			provider_found = true;

			GPlatesAppLogic::TopologyHealthProvider *topology_provider =
					dynamic_cast<GPlatesAppLogic::TopologyHealthProvider *>(provider.get());
			if (topology_provider && command.contains("grid_spacing"))
			{
				const double grid_spacing = command.value("grid_spacing").toDouble();
				topology_provider->set_grid_spacing(grid_spacing);
				if (std::fabs(topology_provider->get_grid_spacing() - grid_spacing) > 1.0e-9)
				{
					fail(result, "\"grid_spacing\" must divide 180 evenly, between 0.1 and 10 degrees.");
					return;
				}
			}

			QJsonObject provider_json;
			provider_json["name"] = provider->name();

			std::vector<GPlatesAppLogic::ModelIssue> issues;
			if (time_range)
			{
				if (!provider->supports_time_range_scan())
				{
					provider_json["skipped"] = "does not support time-range scans";
					providers_json.push_back(provider_json);
					continue;
				}
				issues = provider->collect_issues_over_time_range(application_state, begin_time, end_time, time_step);
			}
			else
			{
				issues = provider->collect_issues(application_state, application_state.get_current_reconstruction_time());
			}

			QJsonArray issues_json;
			for (const GPlatesAppLogic::ModelIssue &issue : issues)
			{
				issues_json.push_back(issue_to_json(issue));
			}
			provider_json["issues"] = issues_json;
			providers_json.push_back(provider_json);
			issue_count += static_cast<int>(issues.size());

			// The topology provider's totals (its analyses are cached, so this is cheap).
			if (topology_provider)
			{
				std::vector<double> times;
				if (time_range)
				{
					const double direction = end_time >= begin_time ? 1.0 : -1.0;
					const int num_steps = static_cast<int>(std::floor(std::fabs(end_time - begin_time) / time_step + 1.0e-6));
					for (int step = 0; step <= num_steps; ++step)
					{
						times.push_back(begin_time + direction * step * time_step);
					}
				}
				else
				{
					times.push_back(application_state.get_current_reconstruction_time());
				}
				for (double time : times)
				{
					topology_summaries.push_back(topology_summary_to_json(
							*topology_provider->analyse(application_state, time)));
				}
			}
		}

		if (!provider_name.isEmpty() && !provider_found)
		{
			QStringList names;
			for (const std::shared_ptr<GPlatesAppLogic::ModelIssueProvider> &provider : providers)
			{
				names.push_back(provider->name());
			}
			fail(result, QString("No issue provider is called '%1' (providers: %2).").arg(provider_name, names.join(", ")));
			return;
		}

		result["ok"] = true;
		result["reconstruction_time"] = application_state.get_current_reconstruction_time();
		result["providers"] = providers_json;
		result["issue_count"] = issue_count;
		if (!topology_summaries.isEmpty())
		{
			result["topology_summaries"] = topology_summaries;
		}
	}
}


QStringList
GPlatesGui::AgentIssueCommands::command_names()
{
	return QStringList() << "get_issues";
}


bool
GPlatesGui::AgentIssueCommands::execute(
		const QString &command_name,
		const QJsonObject &command,
		QJsonObject &result,
		GPlatesAppLogic::ApplicationState &application_state)
{
	if (command_name == "get_issues")
	{
		execute_get_issues(command, result, application_state);
		return true;
	}

	return false;
}
