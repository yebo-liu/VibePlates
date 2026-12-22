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

#include <map>
#include <set>
#include <QAction>
#include <QApplication>
#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include "BaselineActions.h"

#include "ProblemsDock.h"
#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/ReconstructGraph.h"
#include "app-logic/Reconstruction.h"
#include "app-logic/ReconstructionLayerProxy.h"

#include "file-io/FeatureCollectionFileFormatRegistry.h"
#include "file-io/File.h"
#include "file-io/FileInfo.h"

#include "global/GPlatesException.h"

#include "gui/AgentCommandServer.h"
#include "gui/Colour.h"

#include "presentation/ViewState.h"

#include "view-operations/RenderedGeometryCollection.h"
#include "view-operations/RenderedGeometryFactory.h"
#include "view-operations/RenderedGeometryLayer.h"


namespace
{
	typedef GPlatesAppLogic::BaselineModel::InputFile InputFile;

	const GPlatesGui::Colour OLD_LINE_COLOUR(0.78f, 0.45f, 1.0f, 0.95f);  // violet
	const float OLD_LINE_WIDTH = 2.5f;

	//! The old lines are drawn when the time has not changed for this long (ms).
	const int UPDATE_DELAY_MS = 200;

	const int MAX_LISTED_COMMITS = 300;


	//! A file of the loaded model that the comparison needs.
	struct LoadedFile
	{
		QString path;
		InputFile::Role role;
		GPlatesAppLogic::FeatureCollectionFileState::file_reference file;
	};


	/**
	 * The files of the active layers: the rotation files of the default reconstruction tree, the
	 * topologies, and the features that they may use as sections.
	 */
	std::vector<LoadedFile>
	get_loaded_files(
			GPlatesAppLogic::ApplicationState &application_state)
	{
		std::vector<LoadedFile> files;

		GPlatesAppLogic::ReconstructGraph &graph = application_state.get_reconstruct_graph();
		const GPlatesAppLogic::Layer default_tree = graph.get_default_reconstruction_tree_layer();
		for (GPlatesAppLogic::Layer layer : graph)
		{
			if (!layer.is_valid() || !layer.is_active())
			{
				continue;
			}
			InputFile::Role role;
			switch (layer.get_type())
			{
			case GPlatesAppLogic::LayerTaskType::RECONSTRUCTION:
				if (!default_tree.is_valid() || !(layer == default_tree))
				{
					continue;
				}
				role = InputFile::ROTATIONS;
				break;
			case GPlatesAppLogic::LayerTaskType::RECONSTRUCT:
				role = InputFile::SECTIONS;
				break;
			case GPlatesAppLogic::LayerTaskType::TOPOLOGY_GEOMETRY_RESOLVER:
			case GPlatesAppLogic::LayerTaskType::TOPOLOGY_NETWORK_RESOLVER:
				role = InputFile::TOPOLOGIES;
				break;
			default:
				continue;
			}

			for (const GPlatesAppLogic::Layer::InputConnection &input :
				layer.get_channel_inputs(layer.get_main_input_feature_collection_channel()))
			{
				boost::optional<GPlatesAppLogic::Layer::InputFile> input_file = input.get_input_file();
				if (!input_file)
				{
					continue;
				}
				const GPlatesAppLogic::FeatureCollectionFileState::file_reference file = input_file->get_file();
				const QString path = file.get_file().get_file_info().get_qfileinfo().absoluteFilePath();

				// A file with topologies often has a layer for its other features too.
				bool found = false;
				for (LoadedFile &existing : files)
				{
					if (existing.file == file)
					{
						found = true;
						if (role == InputFile::TOPOLOGIES)
						{
							existing.role = role;
						}
					}
				}
				if (!found)
				{
					files.push_back(LoadedFile{ path, role, file });
				}
			}
		}
		return files;
	}


	bool
	is_gpml(
			const QString &path)
	{
		return path.endsWith(".gpml", Qt::CaseInsensitive) || path.endsWith(".gpmlz", Qt::CaseInsensitive);
	}


	//! Files that cannot have topologies or be read as a baseline (eg, shapefiles) are not needed.
	bool
	is_needed(
			const LoadedFile &file)
	{
		return file.role == InputFile::ROTATIONS || is_gpml(file.path);
	}


	//! Runs git in the folder of @a path. Returns whether it succeeded.
	bool
	run_git(
			const QString &path,
			const QStringList &arguments,
			QByteArray &output)
	{
		static const QString GIT = QFileInfo("/usr/bin/git").isExecutable() ? "/usr/bin/git" : "git";
		QProcess git;
		git.start(GIT, QStringList() << "-C" << QFileInfo(path).absolutePath() << arguments);
		if (!git.waitForStarted(5000) || !git.waitForFinished(120000) ||
			git.exitStatus() != QProcess::NormalExit || git.exitCode() != 0)
		{
			git.kill();
			git.waitForFinished(1000);
			return false;
		}
		output = git.readAllStandardOutput();
		return true;
	}


	QString
	format_commit_date(
			const QString &iso_date)
	{
		const QDate date = QDate::fromString(iso_date.left(10), Qt::ISODate);
		return date.isValid() ? date.toString("d MMM yyyy") : iso_date;
	}


	/**
	 * The files of a project. A GPML file's topologies are left out if the project has their layer
	 * turned off.
	 */
	bool
	read_project(
			const QString &project_path,
			std::vector<InputFile> &files,
			QString &error)
	{
		QFile file(project_path);
		if (!file.open(QIODevice::ReadOnly))
		{
			error = QObject::tr("Could not read %1.").arg(project_path);
			return false;
		}
		const QJsonObject project = QJsonDocument::fromJson(file.readAll()).object();
		if (project.value("format").toString() != "vibeplates-project")
		{
			error = QObject::tr("%1 is not a VibePlates project (.vproj).").arg(QFileInfo(project_path).fileName());
			return false;
		}

		const QDir project_dir = QFileInfo(project_path).absoluteDir();
		const auto get_path = [&project_dir](const QString &written)
		{
			return QDir::cleanPath(written.startsWith("~/")
					? QDir::home().filePath(written.mid(2))
					: project_dir.absoluteFilePath(written));
		};

		QStringList paths;
		for (const QJsonValue &written : project.value("files").toArray())
		{
			paths << get_path(written.toString());
		}
		// A layer entry names its file as in "files", or by its name only.
		const auto find_path = [&](const QString &written)
		{
			const QString path = get_path(written);
			if (!paths.contains(path))
			{
				for (const QString &candidate : paths)
				{
					if (QFileInfo(candidate).fileName() == written)
					{
						return candidate;
					}
				}
			}
			return path;
		};

		QStringList rotation_paths;
		std::set<QString> without_topologies;
		for (const QJsonValue &value : project.value("layers").toArray())
		{
			const QJsonObject layer = value.toObject();
			const QString type = layer.value("type").toString();
			const QString path = find_path(layer.value("file").toString());
			if (type.startsWith("TOPOLOGY_") && !layer.value("enabled").toBool(true))
			{
				without_topologies.insert(path);
			}
			if (type == "RECONSTRUCTION" &&
				(rotation_paths.isEmpty() || layer.value("default_reconstruction_tree").toBool()))
			{
				rotation_paths = QStringList();
				for (const QJsonValue &rotation_file : layer.value("rotation_files").toArray())
				{
					rotation_paths << find_path(rotation_file.toString());
				}
				if (rotation_paths.isEmpty())
				{
					rotation_paths << path;
				}
			}
		}
		if (rotation_paths.isEmpty())
		{
			// Without a layer entry the last rotation file loaded makes the default tree.
			for (const QString &path : paths)
			{
				if (path.endsWith(".rot", Qt::CaseInsensitive) || path.endsWith(".grot", Qt::CaseInsensitive))
				{
					rotation_paths = QStringList(path);
				}
			}
		}

		for (const QString &path : rotation_paths)
		{
			files.push_back(InputFile{ path, InputFile::ROTATIONS });
		}
		for (const QString &path : paths)
		{
			if (is_gpml(path) && !rotation_paths.contains(path))
			{
				files.push_back(InputFile{ path, without_topologies.count(path) ? InputFile::SECTIONS : InputFile::TOPOLOGIES });
			}
		}
		return true;
	}
}


GPlatesQtWidgets::BaselineActions *
GPlatesQtWidgets::BaselineActions::install(
		ViewportWindow &viewport_window,
		const std::shared_ptr<GPlatesAppLogic::TopologyHealthProvider> &topology_health)
{
	return new BaselineActions(viewport_window, topology_health);
}


GPlatesQtWidgets::BaselineActions::BaselineActions(
		ViewportWindow &viewport_window,
		const std::shared_ptr<GPlatesAppLogic::TopologyHealthProvider> &topology_health) :
	QObject(&viewport_window),
	d_viewport_window(viewport_window),
	d_provider(std::make_shared<GPlatesAppLogic::BaselineComparisonProvider>(topology_health)),
	d_show_old_lines_action(new QAction(tr("Show Where Changed &Lines Were"), this)),
	d_clear_action(new QAction(tr("&Stop Comparing"), this)),
	d_update_timer(new QTimer(this)),
	d_layer(viewport_window.get_view_state().get_rendered_geometry_collection()
			.create_child_rendered_layer_and_transfer_ownership(
					GPlatesViewOperations::RenderedGeometryCollection::OVERLAY_LAYER))
{
	GPlatesAppLogic::ModelIssueRegistry::instance().register_provider(d_provider);
	d_layer->set_active(false);

	QMenu *menu = new QMenu(tr("Compare with a &Baseline"), &viewport_window);
	menu->setObjectName("menu_Compare_With_Baseline");
	const auto add_action = [&](const QString &text, const QString &tip)
	{
		QAction *action = menu->addAction(text);
		action->setStatusTip(tip);
		return action;
	};
	QObject::connect(
			add_action(tr("The Last &Commit"), tr("Compare the loaded model with its files in the last git commit")),
			&QAction::triggered, this,
			[this]() { run([this](QStringList &warnings, QString &error) { return use_commit("HEAD", warnings, error); }); });
	QObject::connect(
			add_action(tr("An &Earlier Commit..."), tr("Compare the loaded model with its files in a git commit that you choose")),
			&QAction::triggered, this, [this]() { choose_commit(); });
	QObject::connect(
			add_action(tr("Another &Project..."), tr("Compare the loaded model with another project")),
			&QAction::triggered, this, [this]() { choose_project(); });
	QObject::connect(
			add_action(tr("The Model as It Is &Now"), tr("Remember the model as it is now, then edit it and see what that changes")),
			&QAction::triggered, this,
			[this]() { run([this](QStringList &warnings, QString &error) { return use_model_as_it_is_now(warnings, error); }); });
	menu->addSeparator();
	d_show_old_lines_action->setCheckable(true);
	d_show_old_lines_action->setChecked(true);
	d_show_old_lines_action->setStatusTip(tr("Draw where moved and removed boundary lines are in the baseline (violet)"));
	menu->addAction(d_show_old_lines_action);
	menu->addAction(d_clear_action);
	d_show_old_lines_action->setEnabled(false);
	d_clear_action->setEnabled(false);
	QObject::connect(d_show_old_lines_action, &QAction::toggled, this, [this]() { update_old_lines(); });
	QObject::connect(d_clear_action, &QAction::triggered, this, [this]() { clear(); });
	if (QMenu *view_menu = viewport_window.findChild<QMenu *>("menu_View"))
	{
		view_menu->addMenu(menu);
	}

	d_update_timer->setSingleShot(true);
	d_update_timer->setInterval(UPDATE_DELAY_MS);
	QObject::connect(d_update_timer, &QTimer::timeout, this, [this]() { update_old_lines(); });

	GPlatesAppLogic::ApplicationState &application_state = viewport_window.get_application_state();
	QObject::connect(
			&application_state, &GPlatesAppLogic::ApplicationState::reconstructed,
			this,
			[this]()
			{
				if (d_provider->get_baseline())
				{
					clear_old_lines();
					d_update_timer->start();
				}
			});
	// A baseline belongs to the model that was loaded: another project clears the session first.
	QObject::connect(
			&application_state.get_feature_collection_file_state(),
			&GPlatesAppLogic::FeatureCollectionFileState::file_state_changed,
			this,
			[this]()
			{
				if (d_provider->get_baseline() &&
					d_viewport_window.get_application_state().get_feature_collection_file_state().get_loaded_files().empty())
				{
					clear();
				}
			});

	GPlatesGui::AgentCommandServer::register_command(
			"baseline",
			[this](const QJsonObject &command, QJsonObject &result) { handle_agent_command(command, result); });
}


bool
GPlatesQtWidgets::BaselineActions::set_baseline(
		const QString &name,
		const std::vector<InputFile> &files,
		QStringList &warnings,
		QString &error)
{
	GPlatesAppLogic::ApplicationState &application_state = d_viewport_window.get_application_state();
	const bool extend_poles = application_state.get_current_reconstruction()
			.get_default_reconstruction_layer_output()->get_current_reconstruction_params()
			.get_extend_total_reconstruction_poles_to_distant_past();

	const std::shared_ptr<GPlatesAppLogic::BaselineModel> baseline = GPlatesAppLogic::BaselineModel::create(
			name, files, extend_poles, application_state, warnings, error);
	if (!baseline)
	{
		return false;
	}
	d_provider->set_baseline(baseline);
	if (ProblemsDock *problems_dock = d_viewport_window.findChild<ProblemsDock *>())
	{
		problems_dock->set_comparing_with_baseline(true);
	}
	d_show_old_lines_action->setEnabled(true);
	d_clear_action->setEnabled(true);
	d_update_timer->start();
	return true;
}


bool
GPlatesQtWidgets::BaselineActions::use_commit(
		const QString &revision,
		QStringList &warnings,
		QString &error)
{
	QTemporaryDir temporary_dir;
	std::vector<InputFile> files;
	QString commit;
	int file_index = 0;
	for (const LoadedFile &file : get_loaded_files(d_viewport_window.get_application_state()))
	{
		if (!is_needed(file))
		{
			continue;
		}
		const QString file_name = QFileInfo(file.path).fileName();

		QByteArray output;
		if (!run_git(file.path, QStringList() << "rev-parse" << "--verify" << "--quiet" << (revision + "^{commit}"), output))
		{
			// Not in a repository, or in one without this commit.
			warnings << tr("%1 is not in a git repository with that commit, so its present version is used.").arg(file_name);
			files.push_back(InputFile{ file.path, file.role });
			continue;
		}
		const QString hash = QString::fromLatin1(output).trimmed();
		if (commit.isEmpty() &&
			run_git(file.path, QStringList() << "log" << "-1" << "--format=%h%x09%cI" << hash, output))
		{
			const QStringList fields = QString::fromUtf8(output).trimmed().split('\t');
			commit = tr("commit %1 (%2)").arg(fields.value(0), format_commit_date(fields.value(1)));
		}

		if (!run_git(file.path, QStringList() << "show" << (hash + ":./" + file_name), output))
		{
			warnings << tr("%1 is not in that commit, so all of it counts as new.").arg(file_name);
			continue;
		}
		const QString copy_path = QDir(temporary_dir.path()).filePath(QString("%1_%2").arg(file_index++).arg(file_name));
		QFile copy(copy_path);
		if (!copy.open(QIODevice::WriteOnly) || copy.write(output) != output.size())
		{
			error = tr("Could not write to the temporary folder.");
			return false;
		}
		copy.close();
		files.push_back(InputFile{ copy_path, file.role });
	}
	if (commit.isEmpty())
	{
		warnings.clear();  // The error says it.
		error = files.empty()
				? tr("No rotation or topology files are loaded.")
				: tr("The loaded files are not in a git repository with the commit \"%1\".").arg(revision);
		return false;
	}
	return set_baseline(commit, files, warnings, error);
}


bool
GPlatesQtWidgets::BaselineActions::use_project(
		const QString &path,
		QStringList &warnings,
		QString &error)
{
	std::vector<InputFile> files;
	return read_project(path, files, error) &&
			set_baseline(tr("project %1").arg(QFileInfo(path).completeBaseName()), files, warnings, error);
}


bool
GPlatesQtWidgets::BaselineActions::use_model_as_it_is_now(
		QStringList &warnings,
		QString &error)
{
	QTemporaryDir temporary_dir;
	std::vector<InputFile> files;
	int file_index = 0;
	for (const LoadedFile &file : get_loaded_files(d_viewport_window.get_application_state()))
	{
		if (!is_needed(file))
		{
			continue;
		}
		const GPlatesModel::FeatureCollectionHandle::weak_ref collection = file.file.get_file().get_feature_collection();
		if (!collection->contains_unsaved_changes() && QFileInfo(file.path).exists())
		{
			files.push_back(InputFile{ file.path, file.role });
			continue;
		}

		// Write what is in memory.
		const QString copy_path = QDir(temporary_dir.path()).filePath(
				QString("%1_%2").arg(file_index++).arg(QFileInfo(file.path).fileName()));
		try
		{
			GPlatesFileIO::File::Reference::non_null_ptr_type copy =
					GPlatesFileIO::File::create_file_reference(GPlatesFileIO::FileInfo(copy_path), collection);
			d_viewport_window.get_application_state().get_feature_collection_file_format_registry()
					.write_feature_collection(*copy);
		}
		catch (const GPlatesGlobal::Exception &exception)
		{
			qWarning() << "Baseline:" << exception;
			error = tr("Could not copy %1.").arg(QFileInfo(file.path).fileName());
			return false;
		}
		files.push_back(InputFile{ copy_path, file.role });
	}
	if (files.empty())
	{
		error = tr("No rotation or topology files are loaded.");
		return false;
	}
	return set_baseline(
			tr("the model at %1").arg(QTime::currentTime().toString("HH:mm")), files, warnings, error);
}


void
GPlatesQtWidgets::BaselineActions::clear()
{
	d_provider->set_baseline(std::shared_ptr<GPlatesAppLogic::BaselineModel>());
	if (ProblemsDock *problems_dock = d_viewport_window.findChild<ProblemsDock *>())
	{
		problems_dock->set_comparing_with_baseline(false);
	}
	d_show_old_lines_action->setEnabled(false);
	d_clear_action->setEnabled(false);
	d_update_timer->stop();
	clear_old_lines();
}


template <typename Function>
void
GPlatesQtWidgets::BaselineActions::run(
		Function use)
{
	QStringList warnings;
	QString error;
	QApplication::setOverrideCursor(Qt::WaitCursor);
	d_viewport_window.status_message(tr("Reading the baseline..."), 0);
	const bool ok = use(warnings, error);
	QApplication::restoreOverrideCursor();
	d_viewport_window.status_message(ok
			? tr("Comparing with %1 - see the Problems panel").arg(d_provider->get_baseline()->get_name())
			: QString(), ok ? 8000 : 1);

	if (!ok || !warnings.isEmpty())
	{
		QMessageBox::warning(
				&d_viewport_window,
				tr("Compare with a Baseline"),
				(QStringList() << (ok ? QStringList() : QStringList(error)) << warnings).join("\n\n"));
	}
	if (ok)
	{
		if (ProblemsDock *problems_dock = d_viewport_window.findChild<ProblemsDock *>())
		{
			problems_dock->show_panel();
		}
	}
}


void
GPlatesQtWidgets::BaselineActions::choose_commit()
{
	QStringList paths;
	for (const LoadedFile &file : get_loaded_files(d_viewport_window.get_application_state()))
	{
		if (is_needed(file))
		{
			paths << file.path;
		}
	}
	// The commits of the first file's repository that changed any of the files in it.
	QByteArray output;
	QString repository;
	QStringList repository_paths;
	for (const QString &path : paths)
	{
		if (run_git(path, QStringList() << "rev-parse" << "--show-toplevel", output))
		{
			const QString top_level = QString::fromUtf8(output).trimmed();
			if (repository.isEmpty())
			{
				repository = top_level;
			}
			if (top_level == repository)
			{
				repository_paths << path;
			}
		}
	}
	if (repository_paths.isEmpty() ||
		!run_git(repository_paths.front(), QStringList()
				<< "log" << "-n" << QString::number(MAX_LISTED_COMMITS) << "--format=%h%x09%cI%x09%s" << "--"
				<< repository_paths, output) ||
		output.trimmed().isEmpty())
	{
		QMessageBox::warning(&d_viewport_window, tr("Compare with a Baseline"),
				tr("The loaded rotation and topology files are not in a git repository."));
		return;
	}

	QDialog dialog(&d_viewport_window);
	dialog.setWindowTitle(tr("Compare with an Earlier Commit"));
	QVBoxLayout *layout = new QVBoxLayout(&dialog);
	layout->addWidget(new QLabel(tr("Commits that changed the loaded files, newest first:"), &dialog));
	QListWidget *list = new QListWidget(&dialog);
	list->setAlternatingRowColors(true);
	for (const QString &line : QString::fromUtf8(output).trimmed().split('\n'))
	{
		const QStringList fields = line.split('\t');
		QListWidgetItem *item = new QListWidgetItem(
				QString("%1   %2").arg(format_commit_date(fields.value(1)), fields.mid(2).join(" ")), list);
		item->setData(Qt::UserRole, fields.value(0));
		item->setToolTip(fields.value(0));
	}
	list->setCurrentRow(0);
	layout->addWidget(list);
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	buttons->button(QDialogButtonBox::Ok)->setText(tr("Compare"));
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	QObject::connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);
	dialog.resize(560, 420);
	if (dialog.exec() == QDialog::Accepted && list->currentItem())
	{
		const QString revision = list->currentItem()->data(Qt::UserRole).toString();
		run([this, revision](QStringList &warnings, QString &error) { return use_commit(revision, warnings, error); });
	}
}


void
GPlatesQtWidgets::BaselineActions::choose_project()
{
	QString folder;
	for (const LoadedFile &file : get_loaded_files(d_viewport_window.get_application_state()))
	{
		folder = QFileInfo(file.path).absolutePath();
	}
	const QString path = QFileDialog::getOpenFileName(
			&d_viewport_window, tr("Compare with Another Project"), folder, tr("VibePlates projects (*.vproj)"));
	if (!path.isEmpty())
	{
		run([this, path](QStringList &warnings, QString &error) { return use_project(path, warnings, error); });
	}
}


void
GPlatesQtWidgets::BaselineActions::clear_old_lines()
{
	if (d_layer->is_active())
	{
		GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;
		d_layer->clear_rendered_geometries();
		d_layer->set_active(false);
	}
}


void
GPlatesQtWidgets::BaselineActions::update_old_lines()
{
	clear_old_lines();
	if (!d_provider->get_baseline() || !d_show_old_lines_action->isChecked())
	{
		return;
	}
	GPlatesAppLogic::ApplicationState &application_state = d_viewport_window.get_application_state();
	const std::shared_ptr<const GPlatesAppLogic::BaselineComparisonProvider::Comparison> comparison =
			d_provider->compare(application_state, application_state.get_current_reconstruction_time());

	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;
	for (const GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type &line : comparison->old_lines)
	{
		d_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_geometry_on_sphere(
						line, OLD_LINE_COLOUR, OLD_LINE_WIDTH + 2, OLD_LINE_WIDTH));
	}
	d_layer->set_active(true);
}


void
GPlatesQtWidgets::BaselineActions::handle_agent_command(
		const QJsonObject &command,
		QJsonObject &result)
{
	const QString action = command.value("action").toString("compare");
	QStringList warnings;
	QString error;
	bool ok = true;
	if (action == "commit")
	{
		ok = use_commit(command.value("revision").toString("HEAD"), warnings, error);
	}
	else if (action == "project")
	{
		ok = use_project(command.value("path").toString(), warnings, error);
	}
	else if (action == "now")
	{
		ok = use_model_as_it_is_now(warnings, error);
	}
	else if (action == "clear")
	{
		clear();
	}
	else if (action != "compare")
	{
		ok = false;
		error = "\"action\" is one of: commit (with \"revision\"), project (with \"path\"), now, compare, clear.";
	}
	if (command.contains("show_old_lines"))
	{
		d_show_old_lines_action->setChecked(command.value("show_old_lines").toBool());
	}

	if (ok && command.value("show").toBool())
	{
		if (ProblemsDock *problems_dock = d_viewport_window.findChild<ProblemsDock *>())
		{
			problems_dock->show_panel();
		}
	}

	result["ok"] = ok;
	if (!ok)
	{
		result["error"] = error;
	}
	if (!warnings.isEmpty())
	{
		result["warnings"] = QJsonArray::fromStringList(warnings);
	}
	result["baseline"] = d_provider->get_baseline() ? QJsonValue(d_provider->get_baseline()->get_name()) : QJsonValue();
	if (!ok || !d_provider->get_baseline())
	{
		return;
	}

	// The comparison at each time; get_issues with "provider": "Baseline" lists the differences.
	GPlatesAppLogic::ApplicationState &application_state = d_viewport_window.get_application_state();
	std::vector<double> times;
	if (command.value("times").isArray())
	{
		for (const QJsonValue &time : command.value("times").toArray())
		{
			times.push_back(time.toDouble());
		}
	}
	else
	{
		times.push_back(command.value("time").toDouble(application_state.get_current_reconstruction_time()));
	}
	const auto to_json = [](const GPlatesAppLogic::TopologyHealthProvider::Analysis &analysis)
	{
		QJsonObject json;
		json["gap_km2"] = qRound64(analysis.gap_area_km2);
		json["overlap_km2"] = qRound64(analysis.overlap_area_km2);
		json["jumps"] = static_cast<int>(analysis.num_jumps);
		json["failed_topologies"] = static_cast<int>(analysis.num_failed_topologies);
		json["plate_polygons"] = static_cast<int>(analysis.num_plate_polygons);
		return json;
	};
	QJsonArray comparisons;
	for (double time : times)
	{
		const auto comparison = d_provider->compare(application_state, time);
		QJsonObject json;
		json["time"] = time;
		json["different"] = comparison->is_different();
		json["now"] = to_json(*comparison->now);
		json["before"] = to_json(*comparison->baseline);
		json["new_problems"] = static_cast<int>(comparison->num_new_problems);
		json["fixed_problems"] = static_cast<int>(comparison->num_fixed_problems);
		json["changed_area_km2"] = qRound64(comparison->changed_area_km2);
		json["rotated_plates"] = static_cast<int>(comparison->num_moved_plates);
		json["lines_added"] = static_cast<int>(comparison->num_added_lines);
		json["lines_removed"] = static_cast<int>(comparison->num_removed_lines);
		json["lines_moved"] = static_cast<int>(comparison->num_moved_lines);
		comparisons.push_back(json);
	}
	result["comparisons"] = comparisons;
}
