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

#ifndef GPLATES_QT_WIDGETS_QUICKOPENPROJECTDIALOG_H
#define GPLATES_QT_WIDGETS_QUICKOPENPROJECTDIALOG_H

#include <QDialog>
#include <QString>
#include <QStringList>


class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace GPlatesAppLogic
{
	class UserPreferences;
}

namespace GPlatesGui
{
	class FileIOFeedback;
}

namespace GPlatesPresentation
{
	class SessionManagement;
}

namespace GPlatesQtWidgets
{
	/**
	 * File > Quick Open Project (Cmd+Shift+O): a searchable list of the project files in a
	 * folder the user chooses (remembered in the user preferences, shared by all instances),
	 * opened either in this window or in a new GPlates instance.
	 *
	 * Lists '.gplatesproj', '.gproj', '.gprojxml' and legacy '.gproj.json' files in the folder
	 * and its immediate subfolders. The folder is rescanned each time the dialog pops up.
	 *
	 * Keys: type to filter (all words must match the name or subfolder), Up/Down (or Ctrl+N/Ctrl+P - the
	 * Control key on macOS too) to move, Enter = open here, Cmd+Enter (Ctrl+Enter elsewhere) = open in a new GPlates instance.
	 */
	class QuickOpenProjectDialog :
			public QDialog
	{
		Q_OBJECT

	public:

		QuickOpenProjectDialog(
				GPlatesAppLogic::UserPreferences &user_preferences,
				GPlatesGui::FileIOFeedback &file_io_feedback,
				GPlatesPresentation::SessionManagement &session_management,
				QWidget *parent_ = NULL);

		/**
		 * Rescans the projects folder and shows the dialog. The first time (no folder set yet,
		 * or it no longer exists) the user is asked to choose a folder.
		 */
		void
		pop_up();

		/**
		 * Lists the project files in @a folder and its immediate subfolders (absolute paths,
		 * sorted by name). Hidden files and folders, and macOS archive junk, are skipped.
		 */
		static
		QStringList
		find_project_files(
				const QString &folder);

		/**
		 * The name a project is shown by: its filename without the project extension
		 * ('MyModel.gplatesproj' and 'MyModel.gproj.json' are both "MyModel").
		 */
		static
		QString
		get_project_display_name(
				const QString &project_filename);

		//! The user preference holding the projects folder (also read by the command palette).
		static const QString FOLDER_PREFERENCE_KEY;

	protected:

		bool
		eventFilter(
				QObject *watched,
				QEvent *event) override;

	private Q_SLOTS:

		void
		handle_filter_text_changed();

		void
		handle_change_folder();

		void
		handle_open_here();

		void
		handle_open_in_new_instance();

		void
		handle_current_item_changed();

	private:

		GPlatesAppLogic::UserPreferences &d_user_preferences;
		GPlatesGui::FileIOFeedback &d_file_io_feedback;
		GPlatesPresentation::SessionManagement &d_session_management;

		QLabel *d_folder_label;
		QPushButton *d_change_folder_button;
		QLineEdit *d_filter_line_edit;
		QTreeWidget *d_projects_tree;
		QLabel *d_status_label;
		QPushButton *d_open_here_button;
		QPushButton *d_open_new_instance_button;

		QString
		get_folder() const;

		/**
		 * Asks the user for the projects folder. Returns false if they cancelled.
		 */
		bool
		choose_folder();

		void
		populate();

		/**
		 * Moves the selection by @a delta visible rows (clamped).
		 */
		void
		move_selection(
				int delta);

		QString
		get_selected_project() const;
	};
}

#endif // GPLATES_QT_WIDGETS_QUICKOPENPROJECTDIALOG_H
