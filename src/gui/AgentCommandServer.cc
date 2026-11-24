/* $Id$ */

/**
 * \file
 * $Revision$
 * $Date$
 *
 * Copyright (C) 2026 The University of Sydney, Australia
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

#include <vector>
#include <boost/optional.hpp>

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
#include <QStandardPaths>

#include "AgentCommandServer.h"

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
	const char *AGENT_COMMANDS_SUBDIR = "agent-commands";
	const char *COMMAND_FILENAME = "command.json";
	const char *RESULT_FILENAME = "result.json";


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
}


GPlatesGui::AgentCommandServer::AgentCommandServer(
		GPlatesAppLogic::ApplicationState &application_state,
		GPlatesPresentation::ViewState &view_state,
		QObject *parent_) :
	QObject(parent_),
	d_application_state(application_state),
	d_view_state(view_state),
	d_watcher(NULL)
{
	const QString base_dir = agent_commands_base_directory();
	if (base_dir.isEmpty())
	{
		return;
	}

	d_command_dir = base_dir + QDir::separator() +
			QString::number(QCoreApplication::applicationPid());

	// Wipe any stale content (eg, from a previous process with a recycled PID)
	// so we never execute a command that predates this process.
	QDir(d_command_dir).removeRecursively();
	if (!QDir().mkpath(d_command_dir))
	{
		d_command_dir.clear();
		return;
	}

	d_watcher = new QFileSystemWatcher(this);
	d_watcher->addPath(d_command_dir);
	QObject::connect(
			d_watcher,
			&QFileSystemWatcher::directoryChanged,
			this,
			&AgentCommandServer::process_pending_command);

	// Remove the command directory on clean shutdown (the destructor also does
	// this, but aboutToQuit fires even when the window is torn down late).
	QObject::connect(
			QCoreApplication::instance(),
			&QCoreApplication::aboutToQuit,
			this,
			&AgentCommandServer::cleanup);
}


GPlatesGui::AgentCommandServer::~AgentCommandServer()
{
	cleanup();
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

		// The project file ('.gproj', or '.gplatesproj' manifest) the session is known by, if any.
		const boost::optional<QString> project_filename =
				d_view_state.get_session_management().get_current_project_filename();
		result["project_path"] = project_filename
				? QJsonValue(project_filename.get())
				: QJsonValue();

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

	result["ok"] = false;
	result["error"] = QString(
			"Unknown command '%1' (valid: info, save_project_manifest, load_project_manifest).")
			.arg(command_name);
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
