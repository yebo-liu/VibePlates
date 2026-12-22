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

#include <map>
#include <set>
#include <utility>
#include <vector>
#include <boost/optional.hpp>

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>

#include "AgentCommandServer.h"

#include "AgentIssueCommands.h"
#include "AgentViewCommands.h"
#include "ProblemsAgentCommands.h"
#include "InstanceRegistry.h"
#include "LinkedWindows.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/ReconstructGraph.h"

#include "presentation/ProjectManifest.h"
#include "presentation/SessionManagement.h"
#include "presentation/ViewState.h"
#include "presentation/VisualLayers.h"


namespace
{
	//! Commands added by panels with AgentCommandServer::register_command().
	std::map<QString, GPlatesGui::AgentCommandServer::command_handler_type> &
	get_registered_commands()
	{
		static std::map<QString, GPlatesGui::AgentCommandServer::command_handler_type> registered_commands;
		return registered_commands;
	}


	const char *AGENT_COMMANDS_SUBDIR = "agent-commands";
	const char *COMMAND_FILENAME = "command.json";
	const char *RESULT_FILENAME = "result.json";

	//! Saved choice of "Allow AI Agents to Control This Window" (default: off).
	const char *ENABLED_SETTINGS_KEY = "agent/command_channel_enabled";

	//! Registry entry field telling tools whether this window accepts commands.
	const char *REGISTRY_KEY = "agent_channel";


	QString
	agent_commands_base_directory()
	{
		const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
		if (base.isEmpty())
		{
			return QString();
		}
		return base + QDir::separator() + AGENT_COMMANDS_SUBDIR;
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
	 * Adds this window's links: "link_time"/"link_view" (whether this window is linked),
	 * "link_time_mode"/"link_view_mode" (off|all|selected) and "link_time_windows"/
	 * "link_view_windows" (ranks, as in the [N/M] title prefix, of the linked running windows).
	 */
	void
	add_link_fields(
			QJsonObject &result,
			const GPlatesGui::LinkedWindows *linked_windows)
	{
		const std::vector<GPlatesGui::InstanceRegistry::InstanceInfo> instances =
				GPlatesGui::InstanceRegistry::list_running_instances();
		for (const GPlatesGui::LinkedWindows::Channel channel :
			{ GPlatesGui::LinkedWindows::TIME, GPlatesGui::LinkedWindows::VIEW })
		{
			const QString key = (channel == GPlatesGui::LinkedWindows::TIME) ? "link_time" : "link_view";
			if (!linked_windows)
			{
				result[key] = false;
				continue;
			}
			const GPlatesGui::LinkedWindows::Setting &setting = linked_windows->get_setting(channel);
			QJsonArray ranks;
			for (std::size_t i = 0; i < instances.size(); ++i)
			{
				if (setting.mode == GPlatesGui::LinkedWindows::ALL ||
					(setting.mode == GPlatesGui::LinkedWindows::SELECTED && setting.members.count(instances[i].pid)))
				{
					ranks.append(static_cast<int>(i + 1));
				}
			}
			result[key] = linked_windows->is_linked(channel);
			result[key + "_mode"] = GPlatesGui::LinkedWindows::mode_name(setting.mode);
			result[key + "_windows"] = ranks;
		}
	}
}


GPlatesGui::AgentCommandServer::AgentCommandServer(
		GPlatesAppLogic::ApplicationState &application_state,
		GPlatesPresentation::ViewState &view_state,
		QObject *parent_) :
	QObject(parent_),
	d_application_state(application_state),
	d_view_state(view_state),
	d_watcher(NULL),
	d_enable_action(new QAction(tr("Allow AI A&gents to Control This Window"), this)),
	d_linked_windows(NULL)
{
	// Off unless the user has allowed it (the saved choice from Window > Allow AI Agents...).
	if (QSettings().value(ENABLED_SETTINGS_KEY, false).toBool())
	{
		start();
	}

	d_enable_action->setObjectName("action_Allow_AI_Agents");
	d_enable_action->setCheckable(true);
	d_enable_action->setChecked(is_enabled());
	d_enable_action->setStatusTip(tr(
			"Let local tools (such as an AI agent) drive this window through command files: "
			"report and change the time, anchor and view, take screenshots, load and save projects"));
	QObject::connect(
			d_enable_action,
			&QAction::toggled,
			this,
			[this](bool checked) { set_enabled(checked, true/*remember*/); });

	// Remove the command directory on clean shutdown (the destructor also does
	// this, but aboutToQuit fires even when the window is torn down late).
	QObject::connect(
			QCoreApplication::instance(),
			&QCoreApplication::aboutToQuit,
			this,
			&AgentCommandServer::cleanup);

	// Record the state even when it is "off" (tools use it to explain a missing answer).
	GPlatesGui::InstanceRegistry::set_self_entry_field(REGISTRY_KEY, is_enabled());
}


void
GPlatesGui::AgentCommandServer::set_enabled(
		bool enabled,
		bool remember)
{
	if (remember)
	{
		QSettings().setValue(ENABLED_SETTINGS_KEY, enabled);
	}

	if (enabled != is_enabled())
	{
		if (enabled)
		{
			start();
		}
		else
		{
			cleanup();
		}
		GPlatesGui::InstanceRegistry::set_self_entry_field(REGISTRY_KEY, is_enabled());
	}

	QSignalBlocker blocker(d_enable_action);
	d_enable_action->setChecked(is_enabled());
}


void
GPlatesGui::AgentCommandServer::start()
{
	const QString base_dir = agent_commands_base_directory();
	if (base_dir.isEmpty())
	{
		return;
	}

	const QString command_dir = base_dir + QDir::separator() +
			QString::number(QCoreApplication::applicationPid());

	// Wipe any stale content (eg, from a previous process with a recycled PID, or a command
	// written while the channel was off) so we never execute a command that predates this.
	QDir(command_dir).removeRecursively();
	if (!QDir().mkpath(command_dir))
	{
		return;
	}
	d_command_dir = command_dir;

	d_watcher = new QFileSystemWatcher(this);
	d_watcher->addPath(d_command_dir);
	QObject::connect(
			d_watcher,
			&QFileSystemWatcher::directoryChanged,
			this,
			&AgentCommandServer::process_pending_command);
}


GPlatesGui::AgentCommandServer::~AgentCommandServer()
{
	cleanup();
}


void
GPlatesGui::AgentCommandServer::register_command(
		const QString &command_name,
		command_handler_type handler)
{
	get_registered_commands()[command_name] = handler;
}


QString
GPlatesGui::AgentCommandServer::command_directory_for_pid(
		qint64 pid)
{
	const QString base_dir = agent_commands_base_directory();
	if (base_dir.isEmpty())
	{
		return QString();
	}
	return base_dir + QDir::separator() + QString::number(pid);
}


void
GPlatesGui::AgentCommandServer::cleanup()
{
	delete d_watcher;
	d_watcher = NULL;

	if (!d_command_dir.isEmpty())
	{
		QDir(d_command_dir).removeRecursively();
		d_command_dir.clear();
	}
}


void
GPlatesGui::AgentCommandServer::process_pending_command()
{
	if (d_command_dir.isEmpty())
	{
		return;
	}

	const QString command_file_path = d_command_dir + QDir::separator() + COMMAND_FILENAME;
	if (!QFile::exists(command_file_path))
	{
		// Directory changed for some other reason (eg, our own result.json write).
		return;
	}

	QFile command_file(command_file_path);
	if (!command_file.open(QIODevice::ReadOnly))
	{
		return;
	}
	const QByteArray command_bytes = command_file.readAll();
	command_file.close();

	// Consume the command immediately so a failure below cannot loop.
	QFile::remove(command_file_path);

	QJsonObject result;

	QJsonParseError parse_error;
	const QJsonDocument command_document = QJsonDocument::fromJson(command_bytes, &parse_error);
	if (!command_document.isObject())
	{
		result["id"] = QJsonValue();
		result["ok"] = false;
		result["error"] = QString("Could not parse command.json: %1.").arg(parse_error.errorString());
		write_result(result);
		return;
	}

	const QJsonObject command = command_document.object();
	result["id"] = command.value("id");
	result["command"] = command.value("command");

	execute_command(command, result);

	write_result(result);
}


void
GPlatesGui::AgentCommandServer::execute_command(
		const QJsonObject &command,
		QJsonObject &result)
{
	const QString command_name = command.value("command").toString();

	if (command_name == "info")
	{
		QStringList loaded_file_paths;
		const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
				d_application_state.get_feature_collection_file_state().get_loaded_files();
		for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file_ref : loaded_files)
		{
			const QString file_path =
					file_ref.get_file().get_file_info().get_qfileinfo().absoluteFilePath();
			if (!file_path.isEmpty())
			{
				loaded_file_paths.push_back(file_path);
			}
		}

		result["ok"] = true;
		result["pid"] = QCoreApplication::applicationPid();
		result["files"] = to_json_array(loaded_file_paths);
		result["layer_count"] = static_cast<int>(d_view_state.get_visual_layers().size());
		result["reconstruction_time"] = d_application_state.get_current_reconstruction_time();
		result["anchor_plate_id"] =
				static_cast<double>(d_application_state.get_current_anchored_plate_id());

		// Reconstruction trees: which rotation files feed each, and which tree is the default
		// (the one used by every layer not explicitly connected to another tree).
		QJsonArray trees_json;
		GPlatesAppLogic::ReconstructGraph &reconstruct_graph = d_application_state.get_reconstruct_graph();
		const GPlatesAppLogic::Layer default_tree = reconstruct_graph.get_default_reconstruction_tree_layer();
		for (GPlatesAppLogic::Layer layer : reconstruct_graph)
		{
			if (!layer.is_valid() ||
				layer.get_type() != GPlatesAppLogic::LayerTaskType::RECONSTRUCTION)
			{
				continue;
			}

			QStringList rotation_file_paths;
			const std::vector<GPlatesAppLogic::Layer::InputConnection> inputs =
					layer.get_channel_inputs(layer.get_main_input_feature_collection_channel());
			for (const GPlatesAppLogic::Layer::InputConnection &input : inputs)
			{
				boost::optional<GPlatesAppLogic::Layer::InputFile> input_file = input.get_input_file();
				if (input_file)
				{
					rotation_file_paths.push_back(
							input_file->get_file().get_file().get_file_info().get_qfileinfo().absoluteFilePath());
				}
			}

			QJsonObject tree_json;
			tree_json["rotation_files"] = to_json_array(rotation_file_paths);
			tree_json["default"] = default_tree.is_valid() && default_tree == layer;
			trees_json.push_back(tree_json);
		}
		result["reconstruction_trees"] = trees_json;

		// The project file ('.gproj', or '.vproj' manifest) the session is known by, if any.
		const boost::optional<QString> project_filename =
				d_view_state.get_session_management().get_current_project_filename();
		result["project_path"] = project_filename
				? QJsonValue(project_filename.get())
				: QJsonValue();

		// The view (time, anchor, camera, zoom, projection) and this window's links.
		GPlatesGui::AgentViewCommands::add_view_fields(result, d_view_state.get_other_view_state());
		result["agent_channel"] = true;
		add_link_fields(result, d_linked_windows);

		return;
	}

	if (command_name == "link")
	{
		if (!d_linked_windows)
		{
			result["ok"] = false;
			result["error"] = "Window linking is not available.";
			return;
		}

		// "time" / "view": true or "all" (every window), false or "off", "selected" (the windows
		// given by "windows": ranks as in the [N/M] title prefix, and/or "pids").
		const std::vector<GPlatesGui::InstanceRegistry::InstanceInfo> instances =
				GPlatesGui::InstanceRegistry::list_running_instances();
		std::set<qint64> selected;
		for (const QJsonValue rank_json : command.value("windows").toArray())
		{
			const int rank = rank_json.toInt(0);
			if (rank < 1 || rank > static_cast<int>(instances.size()))
			{
				result["ok"] = false;
				result["error"] = QString("\"windows\" are ranks 1 to %1 (the N in [N/M] window titles).")
						.arg(instances.size());
				return;
			}
			selected.insert(instances[rank - 1].pid);
		}
		for (const QJsonValue pid_json : command.value("pids").toArray())
		{
			selected.insert(static_cast<qint64>(pid_json.toDouble(-1)));
		}

		std::vector<std::pair<GPlatesGui::LinkedWindows::Channel, GPlatesGui::LinkedWindows::Setting> > changes;
		for (const GPlatesGui::LinkedWindows::Channel channel :
			{ GPlatesGui::LinkedWindows::TIME, GPlatesGui::LinkedWindows::VIEW })
		{
			const QString key = (channel == GPlatesGui::LinkedWindows::TIME) ? "time" : "view";
			if (!command.contains(key))
			{
				continue;
			}
			const QJsonValue value = command.value(key);
			boost::optional<GPlatesGui::LinkedWindows::Mode> mode;
			if (value.isBool())
			{
				mode = value.toBool() ? GPlatesGui::LinkedWindows::ALL : GPlatesGui::LinkedWindows::OFF;
			}
			else
			{
				mode = GPlatesGui::LinkedWindows::mode_from_name(value.toString());
			}
			if (!mode)
			{
				result["ok"] = false;
				result["error"] = QString("\"%1\" must be true, false, \"all\", \"off\" or \"selected\".").arg(key);
				return;
			}
			GPlatesGui::LinkedWindows::Setting setting;
			setting.mode = mode.get();
			if (setting.mode == GPlatesGui::LinkedWindows::SELECTED)
			{
				if (selected.empty())
				{
					result["ok"] = false;
					result["error"] = QString("\"%1\": \"selected\" needs \"windows\" (ranks) or \"pids\".").arg(key);
					return;
				}
				setting.members = selected;
			}
			changes.push_back(std::make_pair(channel, setting));
		}
		for (const auto &change : changes)
		{
			d_linked_windows->set_setting(change.first, change.second);
		}

		// "dialog": true opens Window > Link Windows... for the user.
		if (command.value("dialog").toBool(false))
		{
			d_linked_windows->show_dialog();
		}

		result["ok"] = true;
		add_link_fields(result, d_linked_windows);
		return;
	}

	if (GPlatesGui::AgentViewCommands::execute(
			command_name, command, result, d_view_state.get_other_view_state()))
	{
		return;
	}

	if (GPlatesGui::AgentIssueCommands::execute(command_name, command, result, d_application_state))
	{
		return;
	}

	// load_review_list (the Problems panel).
	if (GPlatesGui::ProblemsAgentCommands::execute(
			command_name, command, result, d_view_state.get_other_view_state()))
	{
		return;
	}

	if (command_name == "save_project_manifest" ||
		command_name == "load_project_manifest")
	{
		const QString path = command.value("path").toString();
		if (path.isEmpty() || !QFileInfo(path).isAbsolute())
		{
			result["ok"] = false;
			result["error"] = QString("Command '%1' needs an absolute \"path\".").arg(command_name);
			return;
		}
		result["path"] = path;

		GPlatesPresentation::ProjectManifest::Result manifest_result;
		if (command_name == "save_project_manifest")
		{
			manifest_result = GPlatesPresentation::ProjectManifest::save(path);

			// By default a save is a side-effect-free snapshot. With "make_current" the session
			// becomes known by the saved manifest (like "Save Project As" in the GUI) so that the
			// main window's title shows its name.
			if (manifest_result.success &&
				command.value("make_current").toBool(false))
			{
				d_view_state.get_session_management().set_project_manifest_filename(
						QFileInfo(path).absoluteFilePath());
			}
		}
		else
		{
			if (!QFileInfo(path).exists())
			{
				result["ok"] = false;
				result["error"] = QString("Manifest '%1' does not exist.").arg(path);
				return;
			}

			// Save the current session to the recent-sessions list before replacing it,
			// mirroring what an interactive project load does.
			try
			{
				manifest_result = GPlatesPresentation::ProjectManifest::load(
						path, true/*save_current_session*/);
			}
			catch (std::exception &exc)
			{
				result["ok"] = false;
				result["error"] = QString("Exception while loading manifest: %1").arg(exc.what());
				return;
			}
			catch (...)
			{
				result["ok"] = false;
				result["error"] = "Unknown exception while loading manifest.";
				return;
			}
		}

		result["ok"] = manifest_result.success;
		if (!manifest_result.success)
		{
			result["error"] = manifest_result.error;
		}
		if (!manifest_result.warnings.isEmpty())
		{
			result["warnings"] = to_json_array(manifest_result.warnings);
		}

		return;
	}

	// Commands registered by panels.
	const auto registered_command = get_registered_commands().find(command_name);
	if (registered_command != get_registered_commands().end())
	{
		registered_command->second(command, result);
		return;
	}

	QStringList valid_commands = QStringList()
			<< "info" << "save_project_manifest" << "load_project_manifest" << "link"
			<< GPlatesGui::AgentViewCommands::command_names()
			<< GPlatesGui::AgentIssueCommands::command_names()
			<< GPlatesGui::ProblemsAgentCommands::command_names();
	for (const auto &registered : get_registered_commands())
	{
		valid_commands << registered.first;
	}
	result["ok"] = false;
	result["error"] = QString("Unknown command '%1' (valid: %2).")
			.arg(command_name, valid_commands.join(", "));
}


void
GPlatesGui::AgentCommandServer::write_result(
		const QJsonObject &result)
{
	if (d_command_dir.isEmpty())
	{
		return;
	}

	// QSaveFile writes to a temporary file and renames on commit, so readers
	// polling result.json never observe a partially-written file.
	QSaveFile result_file(d_command_dir + QDir::separator() + RESULT_FILENAME);
	if (!result_file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		return;
	}
	result_file.write(QJsonDocument(result).toJson(QJsonDocument::Indented));
	result_file.commit();
}
