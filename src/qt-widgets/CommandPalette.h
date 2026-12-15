/**
 * Copyright (C) 2026 VIBEPLATES_COPYRIGHT_HOLDER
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

#ifndef GPLATES_QT_WIDGETS_COMMANDPALETTE_H
#define GPLATES_QT_WIDGETS_COMMANDPALETTE_H

#include <functional>
#include <vector>
#include <boost/optional.hpp>
#include <QFrame>
#include <QHash>
#include <QKeySequence>
#include <QSet>
#include <QString>
#include <QStringList>


class QAction;
class QLabel;
class QLineEdit;
class QMenu;
class QMouseEvent;
class QTreeWidget;

namespace GPlatesQtWidgets
{
	class ViewportWindow;

	/**
	 * View > Command Palette (Cmd+Shift+P): a search box over the main window that runs any menu
	 * command, canvas tool, layer visibility toggle or project by typing part of its name.
	 *
	 * It is a child widget of the main window drawn over it (not a separate window, so a tiling
	 * window manager leaves it alone), and closes when it loses focus.
	 *
	 * Contents (gathered each time it pops up): every action reachable from the menu bar (its
	 * menu path is shown as context, e.g. "Reconstruction › Reconstruct to Time..."), the canvas
	 * tools, "Layer: <name>" for each layer (toggles visibility), and the projects listed by
	 * Quick Open Project. Disabled commands are greyed and cannot be selected or run; a checked
	 * one (eg, the current canvas tool, a visible layer) has a check mark, as in a menu.
	 * The search box bypasses input methods (eg, Pinyin): keys are typed as Latin letters.
	 *
	 * Filter: every typed word must appear in the name or the menu path; matches at the start of
	 * the name, then at the start of a word, come first. With an empty box the recently used
	 * commands (remembered in QSettings, shared by all instances) come first.
	 *
	 * Number commands: "t 250" or "250 ma" = reconstruct to 250 Ma, "a 701" = anchor plate 701,
	 * "p 101" = find plate 101 in the Feature Search panel; a bare number offers all three.
	 *
	 * Keys: Up/Down (or Ctrl+N/Ctrl+P - the Control key on macOS too) move, Return runs,
	 * Escape closes. Afterwards focus goes to the globe/map (unless the command moved it).
	 */
	class CommandPalette :
			public QFrame
	{
		Q_OBJECT

	public:

		/**
		 * Adds View > Command Palette (Cmd+Shift+P) to @a viewport_window's menus. The palette
		 * itself is created the first time it is used.
		 */
		static
		void
		install(
				ViewportWindow &viewport_window);

		explicit
		CommandPalette(
				ViewportWindow &viewport_window);

		/**
		 * Gathers the commands and shows the palette with an empty search box.
		 */
		void
		pop_up();

		/**
		 * Removes '&' mnemonics from a menu/action text ("&&" becomes "&").
		 */
		static
		QString
		strip_mnemonics(
				const QString &text);

	protected:

		bool
		eventFilter(
				QObject *watched,
				QEvent *event) override;

		void
		mousePressEvent(
				QMouseEvent *mouse_event) override;

	private Q_SLOTS:

		void
		handle_filter_text_changed();

		void
		handle_focus_changed(
				QWidget *old_focus,
				QWidget *new_focus);

	private:

		struct Command
		{
			//! Identifies the command in the recently-used list.
			QString id;
			//! Menu path (e.g. "Tools › Digitisation"), empty if none.
			QString path;
			QString name;
			QString shortcut;
			QString tool_tip;
			bool enabled = true;
			//! Set if the command is checkable (the check state).
			boost::optional<bool> checked;
			std::function<void ()> run;

			QString
			get_display_text() const;
		};

		ViewportWindow &d_viewport_window;

		QLineEdit *d_filter_line_edit;
		QTreeWidget *d_commands_tree;
		QLabel *d_status_label;

		//! Every command, in natural order (menus, canvas tools, layers, projects).
		std::vector<Command> d_commands;

		//! The commands shown in the list (row i is d_shown_commands[i]).
		std::vector<Command> d_shown_commands;

		//! The shortcuts of the canvas tool actions (which have none of their own).
		QHash<const QAction *, QKeySequence> d_canvas_tool_shortcuts;

		void
		gather_commands();

		void
		add_menu_commands(
				QMenu *menu,
				const QString &path,
				bool menu_enabled,
				QSet<QAction *> &seen_actions);

		void
		add_action_command(
				QAction *action,
				const QString &path,
				bool menu_enabled);

		void
		add_layer_commands();

		void
		add_project_commands();

		/**
		 * The commands for a number typed into the box ("t 250", "a 701", "p 101", "250").
		 */
		std::vector<Command>
		get_number_commands(
				const QString &text) const;

		/**
		 * The command a number command id ("time:250", ...) stands for (for the recently used list).
		 */
		boost::optional<Command>
		get_number_command_from_id(
				const QString &id) const;

		Command
		make_time_command(
				double time) const;

		Command
		make_anchor_command(
				unsigned long plate_id) const;

		Command
		make_plate_search_command(
				unsigned long plate_id) const;

		QStringList
		get_recent_command_ids() const;

		void
		remember_command(
				const QString &id);

		void
		populate_tree();

		void
		move_selection(
				int delta);

		void
		run_selected_command();

		/**
		 * Hides the palette (without moving the focus).
		 */
		void
		dismiss();

		/**
		 * Hides the palette and gives the focus to the globe or map.
		 */
		void
		close_and_focus_view();

		void
		update_position();
	};
}

#endif // GPLATES_QT_WIDGETS_COMMANDPALETTE_H
