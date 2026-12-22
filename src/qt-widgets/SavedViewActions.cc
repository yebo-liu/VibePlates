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

#include <algorithm>
#include <cmath>

#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

#include "SavedViewActions.h"

#include "AgentPresence.h"
#include "GlobeCanvas.h"
#include "ReconstructionViewWidget.h"
#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"

#include "gui/AgentCommandServer.h"
#include "gui/AgentViewCommands.h"
#include "gui/AnimationController.h"
#include "gui/MapTransform.h"
#include "gui/ViewportProjection.h"
#include "gui/ViewportZoom.h"

#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/Rotation.h"
#include "maths/UnitVector3D.h"

#include "presentation/ProjectManifest.h"
#include "presentation/SessionManagement.h"
#include "presentation/ViewState.h"


namespace
{
	typedef GPlatesPresentation::SavedView SavedView;


	//! The orientation of the globe with a position in the centre and north up.
	GPlatesMaths::Rotation
	get_upright_orientation(
			double latitude,
			double longitude)
	{
		// The x axis points at the viewer, the z axis up.
		return GPlatesMaths::Rotation::create(
						GPlatesMaths::UnitVector3D::yBasis(), GPlatesMaths::convert_deg_to_rad(latitude)) *
				GPlatesMaths::Rotation::create(
						GPlatesMaths::UnitVector3D::zBasis(), GPlatesMaths::convert_deg_to_rad(-longitude));
	}


	QString
	get_description(
			const SavedView &view)
	{
		QStringList parts;
		if (view.time)
		{
			parts << QString("%1 Ma").arg(view.time.get());
		}
		if (view.latitude && view.longitude)
		{
			parts << QString("%1%2%3 %4%2%5")
					.arg(std::fabs(view.latitude.get()), 0, 'f', 0).arg(QChar(0x00B0))
					.arg(view.latitude.get() < 0 ? "S" : "N")
					.arg(std::fabs(view.longitude.get()), 0, 'f', 0)
					.arg(view.longitude.get() < 0 ? "W" : "E");
		}
		if (view.anchor_plate_id && view.anchor_plate_id.get() != 0)
		{
			parts << QString("anchor %1").arg(view.anchor_plate_id.get());
		}
		return parts.join(", ");
	}


	std::vector<SavedView>::iterator
	find_view(
			std::vector<SavedView> &views,
			const QString &name)
	{
		return std::find_if(views.begin(), views.end(), [&](const SavedView &view) { return view.name == name; });
	}
}


GPlatesQtWidgets::SavedViewActions *
GPlatesQtWidgets::SavedViewActions::install(
		ViewportWindow &viewport_window)
{
	return new SavedViewActions(viewport_window);
}


GPlatesQtWidgets::SavedViewActions::SavedViewActions(
		ViewportWindow &viewport_window) :
	QObject(&viewport_window),
	d_viewport_window(viewport_window),
	d_menu(new QMenu(tr("Saved V&iews"), &viewport_window))
{
	d_menu->setObjectName("menu_Saved_Views");
	if (QMenu *view_menu = viewport_window.findChild<QMenu *>("menu_View"))
	{
		// After the camera menus.
		QAction *before = NULL;
		if (QMenu *zoom_menu = viewport_window.findChild<QMenu *>("menu_Camera_Zoom"))
		{
			const QList<QAction *> actions = view_menu->actions();
			const int index = static_cast<int>(actions.indexOf(zoom_menu->menuAction()));
			before = index >= 0 && index + 1 < actions.size() ? actions[index + 1] : NULL;
		}
		view_menu->insertMenu(before, d_menu);
	}
	fill_menu();
	QObject::connect(
			&session_management(), &GPlatesPresentation::SessionManagement::saved_views_changed,
			this, [this]() { fill_menu(); });

	GPlatesGui::AgentCommandServer::register_command(
			"views",
			[this](const QJsonObject &command, QJsonObject &result) { execute_agent_command(command, result); });
}


GPlatesPresentation::SessionManagement &
GPlatesQtWidgets::SavedViewActions::session_management() const
{
	return d_viewport_window.get_view_state().get_session_management();
}


void
GPlatesQtWidgets::SavedViewActions::fill_menu()
{
	d_menu->clear();
	QAction *save_action = d_menu->addAction(tr("&Save Current View..."));
	save_action->setStatusTip(tr("Give the current time, position, zoom and projection a name, to come back to it"));
	QObject::connect(save_action, &QAction::triggered, this, [this]() { save_current_view(); });

	const std::vector<SavedView> &views = session_management().get_saved_views();
	if (views.empty())
	{
		return;
	}
	QAction *edit_action = d_menu->addAction(tr("&Edit Saved Views..."));
	edit_action->setStatusTip(tr("Rename, order or delete saved views"));
	QObject::connect(edit_action, &QAction::triggered, this, [this]() { edit_views(); });

	d_menu->addSeparator();
	for (const SavedView &view : views)
	{
		QString text = view.name;
		QAction *action = d_menu->addAction(text.replace('&', "&&"));
		action->setStatusTip(get_description(view));
		QObject::connect(action, &QAction::triggered, this, [this, view]() { show_view(view); });
	}
}


boost::optional<GPlatesPresentation::SavedView>
GPlatesQtWidgets::SavedViewActions::get_current_view(
		const QString &name) const
{
	GPlatesPresentation::ViewState &view_state = d_viewport_window.get_view_state();
	ReconstructionViewWidget &view_widget = d_viewport_window.reconstruction_view_widget();

	const boost::optional<GPlatesMaths::LatLonPoint> centre = view_widget.camera_llp();
	if (!centre)
	{
		return boost::none;
	}

	SavedView view;
	view.name = name;
	view.time = d_viewport_window.get_application_state().get_current_reconstruction_time();
	view.anchor_plate_id = d_viewport_window.get_application_state().get_current_anchored_plate_id();
	view.projection = view_state.get_viewport_projection().get_projection_type();
	view.latitude = centre->latitude();
	view.longitude = centre->longitude();
	view.zoom = view_state.get_viewport_zoom().zoom_percent();
	const boost::optional<GPlatesMaths::Rotation> orientation = view_widget.globe_canvas().orientation();
	if (view_widget.globe_is_active() && orientation)
	{
		// Where the z axis goes that would point up.
		const GPlatesMaths::UnitVector3D up =
				orientation.get() *
				(get_upright_orientation(centre->latitude(), centre->longitude()).get_reverse() *
					GPlatesMaths::UnitVector3D::zBasis());
		view.rotation = GPlatesMaths::convert_rad_to_deg(std::atan2(-up.y().dval(), up.z().dval()));
	}
	else
	{
		view.central_meridian = view_state.get_viewport_projection().get_central_meridian();
		view.rotation = view_state.get_map_transform().get_rotation();
	}
	return view;
}


void
GPlatesQtWidgets::SavedViewActions::show_view(
		const SavedView &view)
{
	GPlatesPresentation::ViewState &view_state = d_viewport_window.get_view_state();
	GPlatesAppLogic::ApplicationState &application_state = d_viewport_window.get_application_state();
	ReconstructionViewWidget &view_widget = d_viewport_window.reconstruction_view_widget();

	{
		// One reconstruction for both.
		GPlatesAppLogic::ApplicationState::ScopedReconstructGuard reconstruct_guard(application_state);
		if (view.anchor_plate_id &&
			view.anchor_plate_id.get() != application_state.get_current_anchored_plate_id())
		{
			application_state.set_anchored_plate_id(view.anchor_plate_id.get());
		}
		if (view.time)
		{
			view_state.get_animation_controller().set_view_time(view.time.get());
		}
	}

	// The projection first: it can switch between the globe and the map.
	GPlatesGui::ViewportProjection &projection = view_state.get_viewport_projection();
	if (view.projection && view.projection.get() != projection.get_projection_type())
	{
		projection.set_projection_type(view.projection.get());
	}
	if (view.central_meridian && view.central_meridian.get() != projection.get_central_meridian())
	{
		projection.set_central_meridian(view.central_meridian.get());
	}
	if (view.zoom)
	{
		view_state.get_viewport_zoom().set_zoom_percent(view.zoom.get());
	}

	if (view_widget.globe_is_active())
	{
		if (view.latitude && view.longitude)
		{
			view_widget.globe_canvas().set_orientation(
					GPlatesMaths::Rotation::create(
							GPlatesMaths::UnitVector3D::xBasis(),
							GPlatesMaths::convert_deg_to_rad(view.rotation ? view.rotation.get() : 0.0)) *
					get_upright_orientation(view.latitude.get(), view.longitude.get()));
		}
	}
	else
	{
		if (view.rotation)
		{
			view_state.get_map_transform().set_rotation(view.rotation.get());
		}
		if (view.latitude && view.longitude)
		{
			view_widget.active_view().set_camera_viewpoint(
					GPlatesMaths::LatLonPoint(view.latitude.get(), view.longitude.get()));
		}
	}
	d_viewport_window.status_message(tr("View \"%1\"").arg(view.name));
}


boost::optional<QString>
GPlatesQtWidgets::SavedViewActions::get_manifest_filename() const
{
	const boost::optional<QString> filename = session_management().get_current_project_filename();
	if (filename &&
		GPlatesPresentation::ProjectManifest::is_manifest_filename(filename.get()) &&
		QFileInfo(filename.get()).isFile())
	{
		return filename;
	}
	return boost::none;
}


bool
GPlatesQtWidgets::SavedViewActions::get_views(
		std::vector<SavedView> &views,
		QString &error) const
{
	const boost::optional<QString> filename = get_manifest_filename();
	if (!filename)
	{
		views = session_management().get_saved_views();
		return true;
	}
	const GPlatesPresentation::ProjectManifest::Result result =
			GPlatesPresentation::ProjectManifest::read_saved_views(filename.get(), views);
	error = result.error;
	return result.success;
}


bool
GPlatesQtWidgets::SavedViewActions::set_views(
		const std::vector<SavedView> &views,
		QString &error)
{
	if (const boost::optional<QString> filename = get_manifest_filename())
	{
		const GPlatesPresentation::ProjectManifest::Result result =
				GPlatesPresentation::ProjectManifest::write_saved_views(filename.get(), views);
		if (!result.success)
		{
			error = result.error;
			return false;
		}
	}
	session_management().set_saved_views(views);
	return true;
}


bool
GPlatesQtWidgets::SavedViewActions::add_view(
		const SavedView &view,
		QString &error)
{
	std::vector<SavedView> views;
	if (!get_views(views, error))
	{
		return false;
	}
	const std::vector<SavedView>::iterator existing = find_view(views, view.name);
	if (existing != views.end())
	{
		*existing = view;
	}
	else
	{
		views.push_back(view);
	}
	return set_views(views, error);
}


void
GPlatesQtWidgets::SavedViewActions::save_current_view()
{
	const QString title = tr("Save Current View");
	if (!get_current_view(QString()))
	{
		QMessageBox::information(&d_viewport_window, title,
				tr("The centre of the view is not on the map. Move the map so that it is, then save the view."));
		return;
	}

	bool ok = false;
	const QString name = QInputDialog::getText(
			&d_viewport_window, title, tr("Name of this view:"), QLineEdit::Normal,
			tr("%1 Ma").arg(d_viewport_window.get_application_state().get_current_reconstruction_time()),
			&ok).trimmed();
	if (!ok || name.isEmpty())
	{
		return;
	}

	QString error;
	std::vector<SavedView> views;
	if (get_views(views, error) &&
		find_view(views, name) != views.end() &&
		QMessageBox::question(&d_viewport_window, title,
				tr("There is already a view \"%1\". Replace it?").arg(name)) != QMessageBox::Yes)
	{
		return;
	}

	const boost::optional<SavedView> view = get_current_view(name);
	if (!error.isEmpty() || !view || !add_view(view.get(), error))
	{
		QMessageBox::warning(&d_viewport_window, title, error);
		return;
	}
	const boost::optional<QString> filename = get_manifest_filename();
	d_viewport_window.status_message(filename
			? tr("View \"%1\" saved in %2").arg(name, QFileInfo(filename.get()).fileName())
			: tr("View \"%1\" saved for this session - save the project as .vproj to keep it").arg(name));
}


void
GPlatesQtWidgets::SavedViewActions::edit_views()
{
	const QString title = tr("Saved Views");
	QString error;
	std::vector<SavedView> views;
	if (!get_views(views, error))
	{
		QMessageBox::warning(&d_viewport_window, title, error);
		return;
	}

	QDialog dialog(&d_viewport_window);
	dialog.setWindowTitle(title);
	QVBoxLayout *layout = new QVBoxLayout(&dialog);
	QLabel *hint = new QLabel(tr("Double-click a name to change it, drag to change the order."), &dialog);
	hint->setWordWrap(true);
	layout->addWidget(hint);

	QListWidget *list = new QListWidget(&dialog);
	list->setDragDropMode(QAbstractItemView::InternalMove);
	list->setSelectionMode(QAbstractItemView::ExtendedSelection);
	for (std::size_t v = 0; v < views.size(); ++v)
	{
		QListWidgetItem *item = new QListWidgetItem(views[v].name, list);
		item->setFlags((item->flags() | Qt::ItemIsEditable) & ~Qt::ItemIsDropEnabled);
		item->setData(Qt::UserRole, static_cast<int>(v));
		item->setToolTip(get_description(views[v]));
	}
	list->setCurrentRow(0);
	layout->addWidget(list);

	QHBoxLayout *button_layout = new QHBoxLayout();
	QPushButton *delete_button = new QPushButton(tr("Delete"), &dialog);
	delete_button->setAutoDefault(false);
	QObject::connect(delete_button, &QPushButton::clicked, list, [list]() { qDeleteAll(list->selectedItems()); });
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	button_layout->addWidget(delete_button);
	button_layout->addWidget(buttons);
	layout->addLayout(button_layout);

	if (dialog.exec() != QDialog::Accepted)
	{
		return;
	}

	std::vector<SavedView> new_views;
	QSet<QString> names;
	for (int row = 0; row < list->count(); ++row)
	{
		SavedView view = views[list->item(row)->data(Qt::UserRole).toInt()];
		const QString new_name = list->item(row)->text().trimmed();
		const QString base_name = new_name.isEmpty() ? view.name : new_name;
		view.name = base_name;
		for (int n = 2; names.contains(view.name); ++n)
		{
			view.name = QString("%1 (%2)").arg(base_name).arg(n);
		}
		names.insert(view.name);
		new_views.push_back(view);
	}
	if (!set_views(new_views, error))
	{
		QMessageBox::warning(&d_viewport_window, title, error);
	}
}


void
GPlatesQtWidgets::SavedViewActions::execute_agent_command(
		const QJsonObject &command,
		QJsonObject &result)
{
	const QString action = command.value("action").toString("list");
	const QString name = command.value("name").toString().trimmed();
	const auto fail = [&result](const QString &error)
			{
				result["ok"] = false;
				result["error"] = error;
			};

	QString error;
	std::vector<SavedView> views;
	if (!get_views(views, error))
	{
		fail(error);
		return;
	}

	if (action == "save" || action == "delete" || action == "show")
	{
		if (name.isEmpty())
		{
			fail(QString("views %1 needs \"name\".").arg(action));
			return;
		}
		const std::vector<SavedView>::iterator existing = find_view(views, name);
		if (action != "save" && existing == views.end())
		{
			QStringList names;
			for (const SavedView &view : views)
			{
				names << view.name;
			}
			fail(QString("There is no view \"%1\" (views: %2).").arg(name, names.join(", ")));
			return;
		}

		if (action == "show")
		{
			show_view(*existing);
			GPlatesGui::AgentViewCommands::add_view_fields(result, d_viewport_window);
		}
		else
		{
			AgentPresence *presence = d_viewport_window.findChild<AgentPresence *>();
			if (presence && !presence->check_agent_has_control(result))
			{
				return;
			}
			if (action == "save")
			{
				const boost::optional<SavedView> view = get_current_view(name);
				if (!view)
				{
					fail("The centre of the view is not on the map.");
					return;
				}
				if (existing != views.end())
				{
					*existing = view.get();
				}
				else
				{
					views.push_back(view.get());
				}
			}
			else
			{
				views.erase(existing);
			}
			if (!set_views(views, error))
			{
				fail(error);
				return;
			}
			const boost::optional<QString> filename = get_manifest_filename();
			result["written_to"] = filename ? QJsonValue(filename.get()) : QJsonValue();
		}
	}
	else if (action != "list")
	{
		fail("\"action\" must be list, save, show or delete.");
		return;
	}
	result["ok"] = true;
	result["views"] = GPlatesPresentation::saved_views_to_json(views);
}
