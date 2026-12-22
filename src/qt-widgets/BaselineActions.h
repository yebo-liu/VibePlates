/**
 * \file
 * View > Compare with a Baseline: chooses another version of the loaded model to compare with, and
 * draws the boundary lines that moved.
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

#ifndef GPLATES_QTWIDGETS_BASELINEACTIONS_H
#define GPLATES_QTWIDGETS_BASELINEACTIONS_H

#include <memory>
#include <vector>
#include <QObject>
#include <QString>
#include <QStringList>

#include "app-logic/BaselineComparison.h"
#include "app-logic/BaselineModel.h"

#include "view-operations/RenderedGeometryCollection.h"

class QAction;
class QJsonObject;
class QTimer;

namespace GPlatesQtWidgets
{
	class ViewportWindow;

	/**
	 * A baseline is one of:
	 *  - the loaded files as they are in a git commit (the last one, or a chosen one);
	 *  - the files of another project (.vproj);
	 *  - the model as it is now, including unsaved edits - to edit it and see what that changes.
	 *
	 * The differences are listed by the Problems panel (@a BaselineComparisonProvider). Where moved and
	 * removed lines were is drawn in violet, shortly after the time stops changing.
	 *
	 * Also the agent command "baseline".
	 */
	class BaselineActions :
			public QObject
	{
		Q_OBJECT

	public:

		static
		BaselineActions *
		install(
				ViewportWindow &viewport_window,
				const std::shared_ptr<GPlatesAppLogic::TopologyHealthProvider> &topology_health);

		//! The loaded files as they are in git @a revision (eg, "HEAD").
		bool
		use_commit(
				const QString &revision,
				QStringList &warnings,
				QString &error);

		bool
		use_project(
				const QString &path,
				QStringList &warnings,
				QString &error);

		bool
		use_model_as_it_is_now(
				QStringList &warnings,
				QString &error);

		void
		clear();

		//! What the Problems panel lists; @a get_baseline is null while nothing is compared.
		GPlatesAppLogic::BaselineComparisonProvider &
		get_provider()
		{
			return *d_provider;
		}

	private:

		BaselineActions(
				ViewportWindow &viewport_window,
				const std::shared_ptr<GPlatesAppLogic::TopologyHealthProvider> &topology_health);

		bool
		set_baseline(
				const QString &name,
				const std::vector<GPlatesAppLogic::BaselineModel::InputFile> &files,
				QStringList &warnings,
				QString &error);

		//! Runs one of the use_... functions for the menu: wait cursor, messages, Problems panel.
		template <typename Function>
		void
		run(
				Function use);

		void
		choose_commit();

		void
		choose_project();

		void
		update_old_lines();

		void
		clear_old_lines();

		void
		handle_agent_command(
				const QJsonObject &command,
				QJsonObject &result);

		ViewportWindow &d_viewport_window;
		std::shared_ptr<GPlatesAppLogic::BaselineComparisonProvider> d_provider;

		QAction *d_show_old_lines_action;
		QAction *d_clear_action;
		QTimer *d_update_timer;
		GPlatesViewOperations::RenderedGeometryCollection::child_layer_owner_ptr_type d_layer;
	};
}

#endif // GPLATES_QTWIDGETS_BASELINEACTIONS_H
