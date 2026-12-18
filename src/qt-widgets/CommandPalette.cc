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
#include <climits>
#include <cstdlib>
#include <boost/shared_ptr.hpp>
#include <boost/weak_ptr.hpp>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include "CommandPalette.h"

#include "CanvasToolBarDockWidget.h"
#include "FeatureSearchDock.h"
#include "GlobeCanvas.h"
#include "MapView.h"
#include "QuickOpenProjectDialog.h"
#include "ReconstructionViewWidget.h"
#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/UserPreferences.h"

#include "gui/AnimationController.h"
#include "gui/CanvasToolWorkflows.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayer.h"
#include "presentation/VisualLayerRegistry.h"
#include "presentation/VisualLayers.h"


namespace
{
	enum Column
	{
		CHECK_COLUMN,  // A check mark for a checked command (as in a menu).
		NAME_COLUMN,
		SHORTCUT_COLUMN,
		NUM_COLUMNS
	};

	//! The item data role holding a row's index into the shown commands.
	const int COMMAND_INDEX_ROLE = Qt::UserRole;

	//! Object name of the palette's own action (left out of the palette).
	const char *const PALETTE_ACTION_OBJECT_NAME = "action_Command_Palette";

	//! QSettings key of the recently used command ids (most recent first), shared by all instances.
	const char *const RECENT_COMMANDS_SETTINGS_KEY = "gplates_cc/command_palette/recent_commands";

	const int MAX_RECENT_COMMANDS = 8;


	//! Rows moved by PageUp/PageDown.
	const int PAGE_STEP = 10;

	// Prefixes of the number command ids (in the recently used list).
	const QString TIME_ID_PREFIX("time:");
	const QString ANCHOR_ID_PREFIX("anchor:");
	const QString PLATE_ID_PREFIX("plate:");


	QString
	check_mark()
	{
		return QString(QChar(0x2713));  // "✓"
	}


	QString
	path_separator()
	{
		return QString(" ") + QChar(0x203A) + " ";  // " › "
	}


	QString
	format_time(
			double time)
	{
		return QString::number(time, 'g', 10);
	}


	/**
	 * Whether @a word occurs in @a text at the start of a word (after a non-letter/digit).
	 */
	bool
	occurs_at_word_start(
			const QString &text,
			const QString &word)
	{
		for (int pos = text.indexOf(word); pos >= 0; pos = text.indexOf(word, pos + 1))
		{
			if (pos == 0 || !text.at(pos - 1).isLetterOrNumber())
			{
				return true;
			}
		}
		return false;
	}


	/**
	 * How well a (lower case) filter word matches a command's (lower case) name and menu path:
	 * 0 = the name starts with it, 1 = a word of the name does, 2 = somewhere in the name,
	 * 3 = a word of the path starts with it, 4 = somewhere in the path, 5 = the word without its
	 * last letter is in the name or path (so "velocity" finds "Velocities"), -1 = no match.
	 */
	int
	get_word_score(
			const QString &word,
			const QString &name,
			const QString &path)
	{
		if (name.startsWith(word))
		{
			return 0;
		}
		if (occurs_at_word_start(name, word))
		{
			return 1;
		}
		if (name.contains(word))
		{
			return 2;
		}
		if (occurs_at_word_start(path, word))
		{
			return 3;
		}
		if (path.contains(word))
		{
			return 4;
		}
		if (word.size() >= 5)
		{
			const QString stem = word.left(word.size() - 1);
			if (name.contains(stem) || path.contains(stem))
			{
				return 5;
			}
		}
		return -1;
	}


	/**
	 * Sum of the word scores (lower is better), or -1 if any word does not match.
	 */
	int
	get_match_score(
			const QStringList &lower_case_words,
			const QString &name,
			const QString &path)
	{
		const QString lower_case_name = name.toLower();
		const QString lower_case_path = path.toLower();

		int score = 0;
		for (const QString &word : lower_case_words)
		{
			const int word_score = get_word_score(word, lower_case_name, lower_case_path);
			if (word_score < 0)
			{
				return -1;
			}
			score += word_score;
		}
		return score;
	}


	QStringList
	split_words(
			const QString &text)
	{
		return text.split(' ',
#if QT_VERSION >= QT_VERSION_CHECK(5,15,0)
				Qt::SkipEmptyParts
#else
				QString::SkipEmptyParts
#endif
				);
	}


	QString
	shortcut_hint()
	{
#if defined(Q_OS_MACOS)
		return QObject::tr("⌃N/⌃P: move     Return: run     Esc: close");
#else
		return QObject::tr("Ctrl+N/Ctrl+P: move     Enter: run     Esc: close");
#endif
	}


	//! What a key does in the palette.
	enum KeyAction
	{
		KEY_NOT_HANDLED,
		KEY_RUN,
		KEY_CLOSE,
		KEY_MOVE,
		KEY_SWALLOW
	};


	KeyAction
	get_key_action(
			const QKeyEvent &key_event,
			int &move_delta)
	{
		const Qt::KeyboardModifiers modifiers = key_event.modifiers() & ~Qt::KeypadModifier;

		switch (key_event.key())
		{
		case Qt::Key_Return:
		case Qt::Key_Enter:
			return KEY_RUN;

		case Qt::Key_Escape:
			return KEY_CLOSE;

		case Qt::Key_Up:
			move_delta = -1;
			return KEY_MOVE;
		case Qt::Key_Down:
			move_delta = 1;
			return KEY_MOVE;
		case Qt::Key_PageUp:
			move_delta = -PAGE_STEP;
			return KEY_MOVE;
		case Qt::Key_PageDown:
			move_delta = PAGE_STEP;
			return KEY_MOVE;

		case Qt::Key_N:
		case Qt::Key_P:
			{
				// Emacs-style Ctrl+N / Ctrl+P = next / previous command. On macOS this is the
				// physical Control key, which Qt reports as Meta (Qt::ControlModifier is Command
				// there, so Cmd+N/Cmd+P are left alone) - as in QuickOpenProjectDialog.
#if defined(Q_OS_MACOS)
				const Qt::KeyboardModifier emacs_modifier = Qt::MetaModifier;
#else
				const Qt::KeyboardModifier emacs_modifier = Qt::ControlModifier;
#endif
				if (modifiers == emacs_modifier)
				{
					move_delta = (key_event.key() == Qt::Key_N) ? 1 : -1;
					return KEY_MOVE;
				}
			}
			break;

		case Qt::Key_Tab:
		case Qt::Key_Backtab:
			// Would move the focus out of the palette (and so close it).
			return KEY_SWALLOW;

		default:
			break;
		}

		return KEY_NOT_HANDLED;
	}
}


QString
GPlatesQtWidgets::CommandPalette::Command::get_display_text() const
{
	return path.isEmpty() ? name : path + path_separator() + name;
}


void
GPlatesQtWidgets::CommandPalette::install(
		ViewportWindow &viewport_window)
{
	QAction *action = new QAction(tr("&Command Palette..."), &viewport_window);
	action->setObjectName(PALETTE_ACTION_OBJECT_NAME);
	// Cmd+Shift+P on macOS (Qt::CTRL is the Command key there).
	action->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
	action->setStatusTip(tr("Find a command, canvas tool, layer or project by name and run it"));

	// First item of the View menu (as in VS Code).
	if (QMenu *view_menu = viewport_window.findChild<QMenu *>("menu_View"))
	{
		QAction *first_action = view_menu->actions().isEmpty() ? NULL : view_menu->actions().first();
		view_menu->insertAction(first_action, action);
		view_menu->insertSeparator(first_action);
	}
	else
	{
		viewport_window.addAction(action);
	}

	ViewportWindow *window = &viewport_window;
	QObject::connect(action, &QAction::triggered, window,
			[window]()
			{
				CommandPalette *palette = window->findChild<CommandPalette *>(
						QString(), Qt::FindDirectChildrenOnly);
				if (!palette)
				{
					palette = new CommandPalette(*window);
				}
				palette->pop_up();
			});
}


GPlatesQtWidgets::CommandPalette::CommandPalette(
		ViewportWindow &viewport_window) :
	QFrame(&viewport_window),
	d_viewport_window(viewport_window),
	d_filter_line_edit(new QLineEdit(this)),
	d_commands_tree(new QTreeWidget(this)),
	d_status_label(new QLabel(this))
{
	setObjectName("CommandPalette");
	// Drawn over the main window (it is a child widget, not a window), so it needs a frame and
	// its own background.
	setFrameShape(QFrame::StyledPanel);
	setFrameShadow(QFrame::Raised);
	setAutoFillBackground(true);
	hide();

	d_filter_line_edit->setPlaceholderText(tr("Type a command - or t 250, a 701, p 101"));
	d_filter_line_edit->setClearButtonEnabled(true);
	// Keys go straight into the box, not through an input method: commands are typed in Latin
	// letters, and with eg Pinyin as the input source the letters would otherwise sit in the
	// input method's composition (not filtering anything) until committed.
	d_filter_line_edit->setAttribute(Qt::WA_InputMethodEnabled, false);

	d_commands_tree->setColumnCount(NUM_COLUMNS);
	d_commands_tree->setHeaderHidden(true);
	d_commands_tree->setRootIsDecorated(false);
	d_commands_tree->setUniformRowHeights(true);
	d_commands_tree->setAlternatingRowColors(true);
	d_commands_tree->setSelectionMode(QAbstractItemView::SingleSelection);
	d_commands_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
	// Long menu paths: keep both the start (path) and the end (name) visible.
	d_commands_tree->setTextElideMode(Qt::ElideMiddle);
	// The keyboard focus stays in the search box (which handles Up/Down, Return, ...).
	d_commands_tree->setFocusPolicy(Qt::NoFocus);
	d_commands_tree->header()->setStretchLastSection(false);
	d_commands_tree->header()->setSectionResizeMode(CHECK_COLUMN, QHeaderView::Fixed);
	d_commands_tree->header()->resizeSection(CHECK_COLUMN, fontMetrics().horizontalAdvance(check_mark()) + 10);
	d_commands_tree->header()->setSectionResizeMode(NAME_COLUMN, QHeaderView::Stretch);
	d_commands_tree->header()->setSectionResizeMode(SHORTCUT_COLUMN, QHeaderView::ResizeToContents);

	QLabel *hint_label = new QLabel(shortcut_hint(), this);
	hint_label->setEnabled(false);  // Greyed out.
	d_status_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	QHBoxLayout *status_layout = new QHBoxLayout();
	status_layout->addWidget(d_status_label, 1);
	status_layout->addWidget(hint_label);

	QVBoxLayout *main_layout = new QVBoxLayout(this);
	main_layout->setContentsMargins(8, 8, 8, 6);
	main_layout->setSpacing(6);
	main_layout->addWidget(d_filter_line_edit);
	main_layout->addWidget(d_commands_tree, 1);
	main_layout->addLayout(status_layout);

	QObject::connect(d_filter_line_edit, &QLineEdit::textChanged,
			this, &CommandPalette::handle_filter_text_changed);
	QObject::connect(d_commands_tree, &QTreeWidget::itemClicked,
			this, [this](QTreeWidgetItem *item, int)
			{
				d_commands_tree->setCurrentItem(item);
				run_selected_command();
			});

	// Close when the focus leaves the palette (another widget clicked, application deactivated).
	QObject::connect(qApp, &QApplication::focusChanged,
			this, &CommandPalette::handle_focus_changed);

	d_filter_line_edit->installEventFilter(this);
	// Follow the main window's size.
	d_viewport_window.installEventFilter(this);
}


QString
GPlatesQtWidgets::CommandPalette::strip_mnemonics(
		const QString &text)
{
	QString result;
	result.reserve(text.size());
	for (int i = 0; i < text.size(); ++i)
	{
		if (text.at(i) == '&')
		{
			// "&&" is a literal '&'; a single '&' marks the mnemonic.
			if (i + 1 < text.size() && text.at(i + 1) == '&')
			{
				result += '&';
				++i;
			}
			continue;
		}
		result += text.at(i);
	}
	return result;
}


void
GPlatesQtWidgets::CommandPalette::pop_up()
{
	gather_commands();

	// An empty search box (clearing a non-empty one re-filters via textChanged - with the signal
	// blocked the box's clear button would stay visible).
	if (d_filter_line_edit->text().isEmpty())
	{
		handle_filter_text_changed();
	}
	else
	{
		d_filter_line_edit->clear();
	}

	update_position();
	show();
	raise();

	// Close on a mouse press anywhere outside the palette (see eventFilter()).
	qApp->removeEventFilter(this);
	qApp->installEventFilter(this);

	d_filter_line_edit->setFocus(Qt::ShortcutFocusReason);
}


void
GPlatesQtWidgets::CommandPalette::gather_commands()
{
	d_commands.clear();

	// The canvas tools' actions (in the tool bar and the Tools menu) have no shortcut of their
	// own: the letter shortcuts are on separate actions with the same text, one per tool, that
	// pick the tool in whichever workflow is active. Show those shortcuts.
	CanvasToolBarDockWidget &canvas_tools = d_viewport_window.canvas_tool_bar_dock_widget();
	d_canvas_tool_shortcuts.clear();
	{
		QHash<QString, QKeySequence> shortcut_by_text;
		const QList<QAction *> canvas_tools_actions = canvas_tools.findChildren<QAction *>();
		for (QAction *action : canvas_tools_actions)
		{
			if (!action->shortcut().isEmpty())
			{
				shortcut_by_text.insert(action->text(), action->shortcut());
			}
		}
		for (unsigned int workflow_index = 0;
			workflow_index < GPlatesGui::CanvasToolWorkflows::NUM_WORKFLOWS;
			++workflow_index)
		{
			const QList<QAction *> tool_actions = canvas_tools.get_workflow_tool_menu_actions(
					static_cast<GPlatesGui::CanvasToolWorkflows::WorkflowType>(workflow_index));
			for (QAction *tool_action : tool_actions)
			{
				if (tool_action->shortcut().isEmpty() && shortcut_by_text.contains(tool_action->text()))
				{
					d_canvas_tool_shortcuts.insert(tool_action, shortcut_by_text.value(tool_action->text()));
				}
			}
		}
	}

	// Every action reachable from the menu bar.
	QSet<QAction *> seen_actions;
	const QList<QAction *> menu_bar_actions = d_viewport_window.menuBar()->actions();
	for (QAction *menu_bar_action : menu_bar_actions)
	{
		QMenu *menu = menu_bar_action->menu();
		if (!menu || !menu_bar_action->isVisible())
		{
			continue;
		}

		// Some menus refresh their items when opened (eg, the Window menu updates the check
		// mark of Show Layers), so refresh them as if they were opened.
		Q_EMIT menu->aboutToShow();

		add_menu_commands(menu, strip_mnemonics(menu_bar_action->text()), menu_bar_action->isEnabled(), seen_actions);
	}

	// The canvas tools (normally also in the Tools menu, so already seen).
	for (unsigned int workflow_index = 0;
		workflow_index < GPlatesGui::CanvasToolWorkflows::NUM_WORKFLOWS;
		++workflow_index)
	{
		const GPlatesGui::CanvasToolWorkflows::WorkflowType workflow =
				static_cast<GPlatesGui::CanvasToolWorkflows::WorkflowType>(workflow_index);
		const QString path = tr("Canvas Tools") + path_separator() +
				strip_mnemonics(canvas_tools.get_workflow_tool_menu_name(workflow));

		const QList<QAction *> tool_actions = canvas_tools.get_workflow_tool_menu_actions(workflow);
		for (QAction *tool_action : tool_actions)
		{
			if (!seen_actions.contains(tool_action))
			{
				seen_actions.insert(tool_action);
				add_action_command(tool_action, path, true/*menu_enabled*/);
			}
		}
	}

	add_layer_commands();
	add_project_commands();
}


void
GPlatesQtWidgets::CommandPalette::add_menu_commands(
		QMenu *menu,
		const QString &path,
		bool menu_enabled,
		QSet<QAction *> &seen_actions)
{
	const QList<QAction *> actions = menu->actions();
	for (QAction *action : actions)
	{
		if (action->isSeparator() || !action->isVisible())
		{
			continue;
		}

		// A submenu: its items, with the submenu title added to the path.
		if (QMenu *submenu = action->menu())
		{
			add_menu_commands(
					submenu,
					path + path_separator() + strip_mnemonics(action->text()),
					menu_enabled && action->isEnabled(),
					seen_actions);
			continue;
		}

		// Menu items that make no sense as commands (eg, the link submenus' "Off" and heading).
		if (seen_actions.contains(action) ||
			action->objectName() == PALETTE_ACTION_OBJECT_NAME ||
			action->property("vibeplates_palette_hidden").toBool())
		{
			continue;
		}
		seen_actions.insert(action);

		add_action_command(action, path, menu_enabled);
	}
}


void
GPlatesQtWidgets::CommandPalette::add_action_command(
		QAction *action,
		const QString &path,
		bool menu_enabled)
{
	Command command;
	command.path = path;
	command.name = strip_mnemonics(action->text()).trimmed();
	if (command.name.isEmpty())
	{
		return;
	}
	command.id = "action:" + command.get_display_text();
	command.shortcut = action->shortcut().isEmpty()
			? d_canvas_tool_shortcuts.value(action).toString(QKeySequence::NativeText)
			: action->shortcut().toString(QKeySequence::NativeText);
	command.tool_tip = action->statusTip();
	command.enabled = menu_enabled && action->isEnabled();
	if (action->isCheckable())
	{
		command.checked = action->isChecked();
	}

	const QPointer<QAction> action_ptr(action);
	command.run = [action_ptr]()
			{
				if (action_ptr)
				{
					action_ptr->trigger();
				}
			};

	d_commands.push_back(command);
}


void
GPlatesQtWidgets::CommandPalette::add_layer_commands()
{
	GPlatesPresentation::ViewState &view_state = d_viewport_window.get_view_state();
	GPlatesPresentation::VisualLayers &visual_layers = view_state.get_visual_layers();
	const GPlatesPresentation::VisualLayerRegistry &visual_layer_registry = view_state.get_visual_layer_registry();

	// Top-most layer first, as in the Layers panel.
	for (std::size_t index = visual_layers.size(); index != 0; --index)
	{
		const boost::weak_ptr<GPlatesPresentation::VisualLayer> visual_layer = visual_layers.visual_layer_at(index - 1);
		const boost::shared_ptr<GPlatesPresentation::VisualLayer> locked_visual_layer = visual_layer.lock();
		if (!locked_visual_layer)
		{
			continue;
		}

		const QString layer_name = locked_visual_layer->get_name();
		const QString layer_type_name = visual_layer_registry.get_name(locked_visual_layer->get_layer_type());

		Command command;
		command.name = tr("Layer: %1 (%2)").arg(layer_name, layer_type_name);
		command.id = "layer:" + layer_name + "|" + layer_type_name;
		command.tool_tip = tr("Show or hide this layer");
		command.checked = locked_visual_layer->is_visible();
		command.run = [visual_layer]()
				{
					if (const boost::shared_ptr<GPlatesPresentation::VisualLayer> layer = visual_layer.lock())
					{
						layer->toggle_visible();
					}
				};

		d_commands.push_back(command);
	}
}


void
GPlatesQtWidgets::CommandPalette::add_project_commands()
{
	// The projects Quick Open Project lists (the user's project folder).
	const QString folder = d_viewport_window.get_application_state().get_user_preferences()
			.get_value(QuickOpenProjectDialog::FOLDER_PREFERENCE_KEY).toString();
	if (folder.isEmpty())
	{
		return;
	}

	ViewportWindow *window = &d_viewport_window;
	const QStringList project_files = QuickOpenProjectDialog::find_project_files(folder);
	for (const QString &project_file : project_files)
	{
		Command command;
		command.name = tr("Open Project: %1").arg(QuickOpenProjectDialog::get_project_display_name(project_file));
		command.id = "project:" + project_file;
		command.tool_tip = QDir::toNativeSeparators(project_file);
		// Same as File > Open Project (asks about unsaved changes first).
		command.run = [window, project_file]() { window->load_project(project_file); };

		d_commands.push_back(command);
	}
}


GPlatesQtWidgets::CommandPalette::Command
GPlatesQtWidgets::CommandPalette::make_time_command(
		double time) const
{
	GPlatesPresentation::ViewState *view_state = &d_viewport_window.get_view_state();
	const double current_time = view_state->get_animation_controller().view_time();

	Command command;
	command.path = tr("Reconstruction");
	command.name = tr("Reconstruct to %1 Ma  (now %2 Ma)").arg(format_time(time), format_time(current_time));
	command.id = TIME_ID_PREFIX + format_time(time);
	command.tool_tip = tr("Set the reconstruction time to %1 Ma").arg(format_time(time));
	command.run = [view_state, time]()
			{
				view_state->get_animation_controller().set_view_time(time);
			};
	return command;
}


GPlatesQtWidgets::CommandPalette::Command
GPlatesQtWidgets::CommandPalette::make_anchor_command(
		unsigned long plate_id) const
{
	GPlatesAppLogic::ApplicationState *application_state = &d_viewport_window.get_application_state();

	Command command;
	command.path = tr("Reconstruction");
	command.name = tr("Set Anchor Plate to %1  (now %2)")
			.arg(plate_id)
			.arg(application_state->get_current_anchored_plate_id());
	command.id = ANCHOR_ID_PREFIX + QString::number(plate_id);
	command.tool_tip = tr("Reconstruct relative to plate %1").arg(plate_id);
	command.run = [application_state, plate_id]()
			{
				application_state->set_anchored_plate_id(plate_id);
			};
	return command;
}


GPlatesQtWidgets::CommandPalette::Command
GPlatesQtWidgets::CommandPalette::make_plate_search_command(
		unsigned long plate_id) const
{
	ViewportWindow *window = &d_viewport_window;

	Command command;
	command.path = tr("Features");
	command.name = tr("Find Plate %1 in Feature Search").arg(plate_id);
	command.id = PLATE_ID_PREFIX + QString::number(plate_id);
	command.tool_tip = tr("Search the loaded features for %1 in the Feature Search panel").arg(plate_id);
	command.run = [window, plate_id]()
			{
				FeatureSearchDock *feature_search_dock = window->findChild<FeatureSearchDock *>();
				if (!feature_search_dock)
				{
					return;
				}
				// As Cmd+F: show the panel (raising its tab in the right-hand column), then search.
				feature_search_dock->show();
				feature_search_dock->raise();
				feature_search_dock->search_for(QString("plate:%1").arg(plate_id));
			};
	return command;
}


std::vector<GPlatesQtWidgets::CommandPalette::Command>
GPlatesQtWidgets::CommandPalette::get_number_commands(
		const QString &text) const
{
	std::vector<Command> commands;

	const QString number = "(\\d+(?:\\.\\d*)?|\\.\\d+)";
	const QRegularExpression::PatternOption case_insensitive = QRegularExpression::CaseInsensitiveOption;

	// "t 250", "t250", "time 250", "t=250", "t 250 ma".
	static const QRegularExpression time_regex("^(?:t|time)\\s*=?\\s*" + number + "\\s*(?:ma?)?$", case_insensitive);
	// "250 ma", "250ma" (and "250 m" while typing it).
	static const QRegularExpression time_ma_regex("^" + number + "\\s*ma?$", case_insensitive);
	// "a 701", "anchor 701".
	static const QRegularExpression anchor_regex("^(?:a|anchor)\\s*=?\\s*(\\d+)$", case_insensitive);
	// "p 101", "plate 101".
	static const QRegularExpression plate_regex("^(?:p|plate)\\s*=?\\s*(\\d+)$", case_insensitive);
	// "250": all of the above.
	static const QRegularExpression bare_number_regex("^" + number + "$");

	const QString trimmed_text = text.trimmed();

	boost::optional<double> time;
	boost::optional<QString> plate_id_text;
	bool anchor = false;
	bool plate_search = false;

	QRegularExpressionMatch match;
	if ((match = time_regex.match(trimmed_text)).hasMatch() ||
		(match = time_ma_regex.match(trimmed_text)).hasMatch())
	{
		time = match.captured(1).toDouble();
	}
	else if ((match = anchor_regex.match(trimmed_text)).hasMatch())
	{
		plate_id_text = match.captured(1);
		anchor = true;
	}
	else if ((match = plate_regex.match(trimmed_text)).hasMatch())
	{
		plate_id_text = match.captured(1);
		plate_search = true;
	}
	else if ((match = bare_number_regex.match(trimmed_text)).hasMatch())
	{
		time = match.captured(1).toDouble();
		if (!match.captured(1).contains('.'))
		{
			plate_id_text = match.captured(1);
			anchor = true;
			plate_search = true;
		}
	}

	if (time && GPlatesGui::AnimationController::is_valid_reconstruction_time(time.get()))
	{
		commands.push_back(make_time_command(time.get()));
	}

	if (plate_id_text)
	{
		bool ok = false;
		const unsigned long plate_id = plate_id_text->toULong(&ok);
		if (ok)
		{
			if (anchor)
			{
				commands.push_back(make_anchor_command(plate_id));
			}
			if (plate_search)
			{
				commands.push_back(make_plate_search_command(plate_id));
			}
		}
	}

	return commands;
}


boost::optional<GPlatesQtWidgets::CommandPalette::Command>
GPlatesQtWidgets::CommandPalette::get_number_command_from_id(
		const QString &id) const
{
	bool ok = false;
	if (id.startsWith(TIME_ID_PREFIX))
	{
		const double time = id.mid(TIME_ID_PREFIX.size()).toDouble(&ok);
		if (ok && GPlatesGui::AnimationController::is_valid_reconstruction_time(time))
		{
			return make_time_command(time);
		}
	}
	else if (id.startsWith(ANCHOR_ID_PREFIX))
	{
		const unsigned long plate_id = id.mid(ANCHOR_ID_PREFIX.size()).toULong(&ok);
		if (ok)
		{
			return make_anchor_command(plate_id);
		}
	}
	else if (id.startsWith(PLATE_ID_PREFIX))
	{
		const unsigned long plate_id = id.mid(PLATE_ID_PREFIX.size()).toULong(&ok);
		if (ok)
		{
			return make_plate_search_command(plate_id);
		}
	}
	return boost::none;
}


QStringList
GPlatesQtWidgets::CommandPalette::get_recent_command_ids() const
{
	return QSettings().value(RECENT_COMMANDS_SETTINGS_KEY).toStringList();
}


void
GPlatesQtWidgets::CommandPalette::remember_command(
		const QString &id)
{
	QStringList ids = get_recent_command_ids();
	ids.removeAll(id);
	ids.prepend(id);
	while (ids.size() > MAX_RECENT_COMMANDS)
	{
		ids.removeLast();
	}
	QSettings().setValue(RECENT_COMMANDS_SETTINGS_KEY, ids);
}


void
GPlatesQtWidgets::CommandPalette::handle_filter_text_changed()
{
	const QString text = d_filter_line_edit->text();
	const QStringList words = split_words(text.toLower());
	const QStringList recent_ids = get_recent_command_ids();

	d_shown_commands.clear();

	if (words.isEmpty())
	{
		// The recently used commands first, then all in their natural order.
		std::vector<bool> shown(d_commands.size(), false);
		for (const QString &id : recent_ids)
		{
			if (const boost::optional<Command> number_command = get_number_command_from_id(id))
			{
				d_shown_commands.push_back(number_command.get());
				continue;
			}
			for (std::size_t n = 0; n < d_commands.size(); ++n)
			{
				if (!shown[n] && d_commands[n].id == id)
				{
					d_shown_commands.push_back(d_commands[n]);
					shown[n] = true;
					break;
				}
			}
		}
		for (std::size_t n = 0; n < d_commands.size(); ++n)
		{
			if (!shown[n])
			{
				d_shown_commands.push_back(d_commands[n]);
			}
		}
	}
	else
	{
		// A number ("t 250", "a 701", "p 101", "250") comes first.
		d_shown_commands = get_number_commands(text);

		// Then every command matching all the words: best match first, then recently used first,
		// then in natural order.
		struct Match
		{
			int score;
			int recent_rank;
			std::size_t index;
		};
		std::vector<Match> matches;
		for (std::size_t n = 0; n < d_commands.size(); ++n)
		{
			const Command &command = d_commands[n];
			const int score = get_match_score(words, command.name, command.path);
			if (score >= 0)
			{
				const int recent_index = recent_ids.indexOf(command.id);
				matches.push_back(Match{ score, (recent_index >= 0) ? recent_index : INT_MAX, n });
			}
		}
		std::stable_sort(matches.begin(), matches.end(),
				[](const Match &a, const Match &b)
				{
					if (a.score != b.score)
					{
						return a.score < b.score;
					}
					return a.recent_rank < b.recent_rank;
				});
		for (const Match &match : matches)
		{
			d_shown_commands.push_back(d_commands[match.index]);
		}
	}

	populate_tree();

	const int num_shown = static_cast<int>(d_shown_commands.size());
	if (words.isEmpty())
	{
		d_status_label->setText(recent_ids.isEmpty()
				? tr("%1 commands").arg(num_shown)
				: tr("%1 commands, recently used first").arg(num_shown));
	}
	else if (num_shown == 0)
	{
		d_status_label->setText(tr("No matching commands"));
	}
	else
	{
		d_status_label->setText(tr("%1 of %2 commands").arg(num_shown).arg(d_commands.size()));
	}
}


void
GPlatesQtWidgets::CommandPalette::populate_tree()
{
	d_commands_tree->clear();

	QList<QTreeWidgetItem *> items;
	items.reserve(static_cast<int>(d_shown_commands.size()));
	for (std::size_t n = 0; n < d_shown_commands.size(); ++n)
	{
		const Command &command = d_shown_commands[n];

		QTreeWidgetItem *item = new QTreeWidgetItem();
		item->setText(NAME_COLUMN, command.get_display_text());
		item->setText(SHORTCUT_COLUMN, command.shortcut);
		item->setTextAlignment(SHORTCUT_COLUMN, Qt::AlignRight | Qt::AlignVCenter);
		item->setData(NAME_COLUMN, COMMAND_INDEX_ROLE, static_cast<int>(n));
		if (!command.tool_tip.isEmpty())
		{
			item->setToolTip(NAME_COLUMN, command.tool_tip);
		}

		// A disabled command is greyed out and can't be selected (so can't be run).
		Qt::ItemFlags flags = Qt::ItemIsSelectable | Qt::ItemNeverHasChildren;
		if (command.enabled)
		{
			flags |= Qt::ItemIsEnabled;
		}
		item->setFlags(flags);

		// A checked command shows a check mark, as in a menu. (Not an item check box: the macOS
		// style draws those only on the selected row.)
		if (command.checked && command.checked.get())
		{
			item->setText(CHECK_COLUMN, check_mark());
			item->setTextAlignment(CHECK_COLUMN, Qt::AlignCenter);
		}

		items.push_back(item);
	}
	d_commands_tree->addTopLevelItems(items);

	// Select the first command that can run.
	for (QTreeWidgetItem *item : items)
	{
		if (item->flags() & Qt::ItemIsEnabled)
		{
			d_commands_tree->setCurrentItem(item);
			break;
		}
	}
	d_commands_tree->scrollToTop();
}


void
GPlatesQtWidgets::CommandPalette::move_selection(
		int delta)
{
	const int num_rows = d_commands_tree->topLevelItemCount();
	QTreeWidgetItem *item = d_commands_tree->currentItem();

	// Walk |delta| enabled rows in the requested direction, stopping at the ends.
	const int step = (delta < 0) ? -1 : 1;
	int index = item ? d_commands_tree->indexOfTopLevelItem(item) : (step > 0 ? -1 : num_rows);
	QTreeWidgetItem *target = item;
	for (int remaining = std::abs(delta); remaining > 0; )
	{
		index += step;
		if (index < 0 || index >= num_rows)
		{
			break;
		}
		QTreeWidgetItem *candidate = d_commands_tree->topLevelItem(index);
		if (candidate->flags() & Qt::ItemIsEnabled)
		{
			target = candidate;
			--remaining;
		}
	}

	if (target)
	{
		d_commands_tree->setCurrentItem(target);
		d_commands_tree->scrollToItem(target);
	}
}


void
GPlatesQtWidgets::CommandPalette::run_selected_command()
{
	const QTreeWidgetItem *item = d_commands_tree->currentItem();
	if (!item || !(item->flags() & Qt::ItemIsEnabled))
	{
		return;
	}
	const int index = item->data(NAME_COLUMN, COMMAND_INDEX_ROLE).toInt();
	if (index < 0 || index >= static_cast<int>(d_shown_commands.size()))
	{
		return;
	}

	const Command command = d_shown_commands[index];
	if (!command.enabled || !command.run)
	{
		return;
	}

	remember_command(command.id);

	// Out of the way first (and the focus back on the globe/map), then run the command once
	// back in the event loop - it may open a dialog, or move the focus itself (eg, Reconstruct
	// to Time focuses the time box).
	close_and_focus_view();
	QTimer::singleShot(0, &d_viewport_window, command.run);
}


void
GPlatesQtWidgets::CommandPalette::dismiss()
{
	qApp->removeEventFilter(this);
	if (!isVisible())
	{
		return;
	}
	hide();

	// Don't hold on to actions, layers, etc.
	d_commands_tree->clear();
	d_shown_commands.clear();
	d_commands.clear();
	d_canvas_tool_shortcuts.clear();
}


void
GPlatesQtWidgets::CommandPalette::close_and_focus_view()
{
	dismiss();

	ReconstructionViewWidget &reconstruction_view_widget = d_viewport_window.reconstruction_view_widget();
	if (reconstruction_view_widget.map_is_active())
	{
		reconstruction_view_widget.map_view().setFocus(Qt::OtherFocusReason);
	}
	else
	{
		reconstruction_view_widget.globe_canvas().setFocus(Qt::OtherFocusReason);
	}
}


void
GPlatesQtWidgets::CommandPalette::handle_focus_changed(
		QWidget *,
		QWidget *new_focus)
{
	if (!isVisible())
	{
		return;
	}

	// Still inside the palette, or a popup of it (eg, the search box's context menu).
	if (new_focus &&
		(new_focus == this || isAncestorOf(new_focus) ||
			new_focus->window()->windowType() == Qt::Popup))
	{
		return;
	}

	dismiss();
}


void
GPlatesQtWidgets::CommandPalette::update_position()
{
	const QWidget *main_window = parentWidget();
	if (!main_window)
	{
		return;
	}

	// Centred at the top of the main window's central area (like VS Code); at most 640 x 420,
	// and narrower/shorter in a small window.
	const int margin = 8;
	int top = margin;
	if (const QWidget *central_widget = d_viewport_window.centralWidget())
	{
		top += central_widget->geometry().top();
	}
	const int width = std::min(640, std::max(0, main_window->width() - 2 * margin));
	const int height = std::min(420, std::max(0, main_window->height() - top - margin));

	setGeometry((main_window->width() - width) / 2, top, width, height);
}


void
GPlatesQtWidgets::CommandPalette::mousePressEvent(
		QMouseEvent *mouse_event)
{
	// Don't let a click on the palette's background reach the main window underneath (which would
	// look like a click outside the palette, and close it).
	mouse_event->accept();
}


bool
GPlatesQtWidgets::CommandPalette::eventFilter(
		QObject *watched,
		QEvent *event)
{
	switch (event->type())
	{
	case QEvent::ShortcutOverride:
	case QEvent::KeyPress:
		if (watched == d_filter_line_edit)
		{
			QKeyEvent *key_event = static_cast<QKeyEvent *>(event);
			int move_delta = 0;
			const KeyAction key_action = get_key_action(*key_event, move_delta);
			if (key_action == KEY_NOT_HANDLED)
			{
				break;
			}

			// Claim the key before any shortcut does (eg, Escape leaving full screen mode).
			if (event->type() == QEvent::ShortcutOverride)
			{
				event->accept();
				return true;
			}

			switch (key_action)
			{
			case KEY_RUN:
				run_selected_command();
				break;
			case KEY_CLOSE:
				close_and_focus_view();
				break;
			case KEY_MOVE:
				move_selection(move_delta);
				break;
			default:
				break;
			}
			return true;
		}
		break;

	case QEvent::MouseButtonPress:
		// (Only seen while the palette is showing - it filters the application's events then.)
		if (QWidget *widget = qobject_cast<QWidget *>(watched))
		{
			if (isVisible() &&
				widget != this &&
				!isAncestorOf(widget) &&
				widget->window()->windowType() != Qt::Popup)
			{
				dismiss();
			}
		}
		break;

	case QEvent::Resize:
		if (watched == &d_viewport_window && isVisible())
		{
			update_position();
		}
		break;

	default:
		break;
	}

	return QFrame::eventFilter(watched, event);
}
