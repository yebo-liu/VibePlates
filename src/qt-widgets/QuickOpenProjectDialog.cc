/**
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

#include <algorithm>
#include <cstdlib>

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include "QuickOpenProjectDialog.h"

#include "app-logic/UserPreferences.h"

#include "gui/FileIOFeedback.h"

#include "presentation/SessionManagement.h"


namespace
{
	enum Column
	{
		NAME_COLUMN,
		TYPE_COLUMN,
		FOLDER_COLUMN,
		NUM_COLUMNS
	};

	//! The item data role holding a project's absolute filename.
	const int FILENAME_ROLE = Qt::UserRole;

	/**
	 * Project filename suffixes, longest first so that '.gproj.json' wins over '.json'
	 * (and is not mistaken for '.gproj').
	 */
	const QStringList &
	project_suffixes()
	{
		static const QStringList suffixes{
				".gplatesproj", ".gproj.json", ".gprojxml", ".gproj"};
		return suffixes;
	}

	/**
	 * Returns the project suffix (eg, ".gproj.json") of @a filename, or an empty string if it
	 * is not a project file.
	 */
	QString
	get_project_suffix(
			const QString &filename)
	{
		for (const QString &suffix : project_suffixes())
		{
			if (filename.endsWith(suffix, Qt::CaseInsensitive) &&
				filename.size() > suffix.size())
			{
				return suffix;
			}
		}
		return QString();
	}

	bool
	is_junk_name(
			const QString &name)
	{
		// Hidden files/folders, and macOS archive junk ("._x" resource forks, "__MACOSX").
		return name.startsWith('.') || name == "__MACOSX";
	}

	void
	add_project_files_in_directory(
			const QDir &dir,
			QStringList &project_files)
	{
		const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
		for (const QFileInfo &entry : entries)
		{
			if (!is_junk_name(entry.fileName()) &&
				!get_project_suffix(entry.fileName()).isEmpty())
			{
				project_files.push_back(QDir::cleanPath(entry.absoluteFilePath()));
			}
		}
	}

	QString
	abbreviate_home(
			const QString &path)
	{
		const QString home = QDir::homePath();
		if (path == home)
		{
			return "~";
		}
		if (path.startsWith(home + "/"))
		{
			return "~" + path.mid(home.size());
		}
		return path;
	}

	QString
	shortcut_hint()
	{
#if defined(Q_OS_MACOS)
		return QObject::tr("⌃N/⌃P: move     Return: open here     ⌘Return: open in a new window");
#else
		return QObject::tr("Ctrl+N/Ctrl+P: move     Enter: open here     Ctrl+Enter: open in a new window");
#endif
	}
}


const QString GPlatesQtWidgets::QuickOpenProjectDialog::FOLDER_PREFERENCE_KEY(
		"paths/quick_open_project_folder");


GPlatesQtWidgets::QuickOpenProjectDialog::QuickOpenProjectDialog(
		GPlatesAppLogic::UserPreferences &user_preferences,
		GPlatesGui::FileIOFeedback &file_io_feedback,
		GPlatesPresentation::SessionManagement &session_management,
		QWidget *parent_) :
	QDialog(parent_, Qt::Dialog),
	d_user_preferences(user_preferences),
	d_file_io_feedback(file_io_feedback),
	d_session_management(session_management),
	d_folder_label(new QLabel(this)),
	d_change_folder_button(new QPushButton(tr("Change Folder..."), this)),
	d_filter_line_edit(new QLineEdit(this)),
	d_projects_tree(new QTreeWidget(this)),
	d_status_label(new QLabel(this)),
	d_open_here_button(new QPushButton(tr("Open Here"), this)),
	d_open_new_instance_button(new QPushButton(tr("Open in New Window"), this))
{
	setWindowTitle(tr("Quick Open Project"));
	setObjectName("QuickOpenProjectDialog");
	resize(640, 460);

	// Folder row.
	d_folder_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d_folder_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	QHBoxLayout *folder_layout = new QHBoxLayout();
	folder_layout->addWidget(new QLabel(tr("Folder:"), this));
	folder_layout->addWidget(d_folder_label, 1);
	folder_layout->addWidget(d_change_folder_button);

	// Search box.
	d_filter_line_edit->setPlaceholderText(tr("Type to filter projects..."));
	d_filter_line_edit->setClearButtonEnabled(true);

	// Project list.
	d_projects_tree->setColumnCount(NUM_COLUMNS);
	d_projects_tree->setHeaderLabels(QStringList{tr("Project"), tr("Type"), tr("Subfolder")});
	d_projects_tree->setRootIsDecorated(false);
	d_projects_tree->setUniformRowHeights(true);
	d_projects_tree->setAlternatingRowColors(true);
	d_projects_tree->setSelectionMode(QAbstractItemView::SingleSelection);
	d_projects_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d_projects_tree->header()->setStretchLastSection(false);
	d_projects_tree->header()->setSectionResizeMode(NAME_COLUMN, QHeaderView::Stretch);
	d_projects_tree->header()->setSectionResizeMode(TYPE_COLUMN, QHeaderView::ResizeToContents);
	d_projects_tree->header()->setSectionResizeMode(FOLDER_COLUMN, QHeaderView::ResizeToContents);

	// Bottom row: status + hint, then the buttons.
	QLabel *hint_label = new QLabel(shortcut_hint(), this);
	hint_label->setEnabled(false);  // Greyed out.
	QHBoxLayout *status_layout = new QHBoxLayout();
	status_layout->addWidget(d_status_label, 1);
	status_layout->addWidget(hint_label);

	QPushButton *close_button = new QPushButton(tr("Close"), this);
	// Return is handled by the event filter (here vs new window), not by a default button.
	for (QPushButton *button : {d_change_folder_button, d_open_here_button, d_open_new_instance_button, close_button})
	{
		button->setAutoDefault(false);
		button->setDefault(false);
	}
	QHBoxLayout *button_layout = new QHBoxLayout();
	button_layout->addStretch(1);
	button_layout->addWidget(close_button);
	button_layout->addWidget(d_open_new_instance_button);
	button_layout->addWidget(d_open_here_button);

	QVBoxLayout *main_layout = new QVBoxLayout(this);
	main_layout->addLayout(folder_layout);
	main_layout->addWidget(d_filter_line_edit);
	main_layout->addWidget(d_projects_tree, 1);
	main_layout->addLayout(status_layout);
	main_layout->addLayout(button_layout);

	QObject::connect(d_filter_line_edit, &QLineEdit::textChanged,
			this, &QuickOpenProjectDialog::handle_filter_text_changed);
	QObject::connect(d_change_folder_button, &QPushButton::clicked,
			this, &QuickOpenProjectDialog::handle_change_folder);
	QObject::connect(d_open_here_button, &QPushButton::clicked,
			this, &QuickOpenProjectDialog::handle_open_here);
	QObject::connect(d_open_new_instance_button, &QPushButton::clicked,
			this, &QuickOpenProjectDialog::handle_open_in_new_instance);
	QObject::connect(close_button, &QPushButton::clicked, this, &QDialog::reject);
	QObject::connect(d_projects_tree, &QTreeWidget::itemActivated,
			this, [this](QTreeWidgetItem *, int) { handle_open_here(); });
	QObject::connect(d_projects_tree, &QTreeWidget::currentItemChanged,
			this, &QuickOpenProjectDialog::handle_current_item_changed);

	// Return/Cmd+Return and Up/Down work while typing in the search box, and in the list.
	d_filter_line_edit->installEventFilter(this);
	d_projects_tree->installEventFilter(this);
}


QStringList
GPlatesQtWidgets::QuickOpenProjectDialog::find_project_files(
		const QString &folder)
{
	QStringList project_files;

	const QDir root(folder);
	if (folder.isEmpty() || !root.exists())
	{
		return project_files;
	}

	// The folder itself and its immediate subfolders (not deeper - a model folder can hold
	// thousands of files, and its authors' own project files several levels down).
	add_project_files_in_directory(root, project_files);

	const QFileInfoList subfolders = root.entryInfoList(
			QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name);
	for (const QFileInfo &subfolder : subfolders)
	{
		if (!is_junk_name(subfolder.fileName()))
		{
			add_project_files_in_directory(QDir(subfolder.absoluteFilePath()), project_files);
		}
	}

	// Sort by the name the user sees, then by path.
	std::stable_sort(project_files.begin(), project_files.end(),
			[](const QString &a, const QString &b)
			{
				const int c = QString::compare(
						get_project_display_name(a), get_project_display_name(b), Qt::CaseInsensitive);
				if (c != 0)
				{
					return c < 0;
				}
				return QString::compare(a, b, Qt::CaseInsensitive) < 0;
			});

	return project_files;
}


QString
GPlatesQtWidgets::QuickOpenProjectDialog::get_project_display_name(
		const QString &project_filename)
{
	const QString file_name = QFileInfo(project_filename).fileName();
	const QString suffix = get_project_suffix(file_name);
	return suffix.isEmpty() ? file_name : file_name.left(file_name.size() - suffix.size());
}


void
GPlatesQtWidgets::QuickOpenProjectDialog::pop_up()
{
	if (!QDir(get_folder()).exists() || get_folder().isEmpty())
	{
		if (!choose_folder())
		{
			return;
		}
	}

	populate();

	d_filter_line_edit->clear();  // Also re-applies the (empty) filter.
	handle_filter_text_changed();

	show();
	// In case the dialog is already showing, bring it to the front.
	raise();
	activateWindow();
	d_filter_line_edit->setFocus();
}


QString
GPlatesQtWidgets::QuickOpenProjectDialog::get_folder() const
{
	return d_user_preferences.get_value(FOLDER_PREFERENCE_KEY).toString();
}


bool
GPlatesQtWidgets::QuickOpenProjectDialog::choose_folder()
{
	const QString current_folder = get_folder();
	const QString folder = QFileDialog::getExistingDirectory(
			parentWidget() ? parentWidget() : this,
			tr("Choose the Folder Holding Your GPlates Projects"),
			QDir(current_folder).exists() ? current_folder : QDir::homePath());
	if (folder.isEmpty())
	{
		return false;
	}

	// Shared by all GPlates instances (user preferences live in QSettings).
	d_user_preferences.set_value(FOLDER_PREFERENCE_KEY, QDir::cleanPath(folder));
	return true;
}


void
GPlatesQtWidgets::QuickOpenProjectDialog::populate()
{
	const QString folder = get_folder();
	d_folder_label->setText(abbreviate_home(QDir::toNativeSeparators(folder)));
	d_folder_label->setToolTip(QDir::toNativeSeparators(folder));

	// The project this window has open (if any) is shown in bold.
	QString current_project;
	const boost::optional<QString> current_project_filename =
			d_session_management.get_current_project_filename();
	if (current_project_filename)
	{
		current_project = QDir::cleanPath(QFileInfo(current_project_filename.get()).absoluteFilePath());
	}

	d_projects_tree->clear();

	const QDir root(folder);
	const QStringList project_files = find_project_files(folder);
	for (const QString &project_file : project_files)
	{
		const QFileInfo file_info(project_file);
		const QString suffix = get_project_suffix(file_info.fileName());

		QString subfolder = root.relativeFilePath(file_info.absolutePath());
		if (subfolder == ".")
		{
			subfolder.clear();
		}

		QTreeWidgetItem *item = new QTreeWidgetItem(d_projects_tree);
		item->setText(NAME_COLUMN, get_project_display_name(project_file));
		item->setText(TYPE_COLUMN, suffix.mid(1));
		item->setText(FOLDER_COLUMN, subfolder);
		item->setData(NAME_COLUMN, FILENAME_ROLE, project_file);
		item->setToolTip(NAME_COLUMN, QDir::toNativeSeparators(project_file));

		if (project_file == current_project)
		{
			item->setText(NAME_COLUMN, item->text(NAME_COLUMN) + tr("  (open in this window)"));
			QFont font = item->font(NAME_COLUMN);
			font.setBold(true);
			item->setFont(NAME_COLUMN, font);
		}
	}
}


void
GPlatesQtWidgets::QuickOpenProjectDialog::handle_filter_text_changed()
{
	// Every whitespace-separated word must appear in the name or the subfolder.
	const QStringList words = d_filter_line_edit->text().split(' ',
#if QT_VERSION >= QT_VERSION_CHECK(5,15,0)
			Qt::SkipEmptyParts
#else
			QString::SkipEmptyParts
#endif
			);

	int num_visible = 0;
	QTreeWidgetItem *first_visible = NULL;
	for (int i = 0; i < d_projects_tree->topLevelItemCount(); ++i)
	{
		QTreeWidgetItem *item = d_projects_tree->topLevelItem(i);
		const QString haystack = item->text(NAME_COLUMN) + " " + item->text(FOLDER_COLUMN);

		bool matches = true;
		for (const QString &word : words)
		{
			if (!haystack.contains(word, Qt::CaseInsensitive))
			{
				matches = false;
				break;
			}
		}

		item->setHidden(!matches);
		if (matches)
		{
			++num_visible;
			if (!first_visible)
			{
				first_visible = item;
			}
		}
	}

	// Keep the selection on a visible row (the first match when the old one was filtered out).
	QTreeWidgetItem *current = d_projects_tree->currentItem();
	if (!current || current->isHidden())
	{
		d_projects_tree->setCurrentItem(first_visible);
	}
	if (d_projects_tree->currentItem())
	{
		d_projects_tree->scrollToItem(d_projects_tree->currentItem());
	}

	const int num_total = d_projects_tree->topLevelItemCount();
	if (num_total == 0)
	{
		d_status_label->setText(tr("No project files in this folder or its subfolders."));
	}
	else if (num_visible == num_total)
	{
		d_status_label->setText(tr("%1 project(s)").arg(num_total));
	}
	else
	{
		d_status_label->setText(tr("%1 of %2 project(s)").arg(num_visible).arg(num_total));
	}

	handle_current_item_changed();
}


void
GPlatesQtWidgets::QuickOpenProjectDialog::handle_current_item_changed()
{
	const bool has_selection = !get_selected_project().isEmpty();
	d_open_here_button->setEnabled(has_selection);
	d_open_new_instance_button->setEnabled(has_selection);
}


void
GPlatesQtWidgets::QuickOpenProjectDialog::handle_change_folder()
{
	if (choose_folder())
	{
		populate();
		handle_filter_text_changed();
	}
	d_filter_line_edit->setFocus();
}


QString
GPlatesQtWidgets::QuickOpenProjectDialog::get_selected_project() const
{
	const QTreeWidgetItem *item = d_projects_tree->currentItem();
	if (!item || item->isHidden())
	{
		return QString();
	}
	return item->data(NAME_COLUMN, FILENAME_ROLE).toString();
}


void
GPlatesQtWidgets::QuickOpenProjectDialog::handle_open_here()
{
	const QString project_filename = get_selected_project();
	if (project_filename.isEmpty())
	{
		return;
	}

	// Close first so the dialog is out of the way of any prompts (unsaved changes, warnings).
	accept();

	// Same as File > Open Project: asks about unsaved changes, saves the current session to
	// the recent sessions, and handles every project format.
	d_file_io_feedback.open_project(project_filename);
}


void
GPlatesQtWidgets::QuickOpenProjectDialog::handle_open_in_new_instance()
{
	const QString project_filename = get_selected_project();
	if (project_filename.isEmpty())
	{
		return;
	}

	// Start another copy of this GPlates with the project on its command line.
	if (!QProcess::startDetached(
			QCoreApplication::applicationFilePath(),
			QStringList{project_filename},
			QFileInfo(project_filename).absolutePath()))
	{
		QMessageBox::warning(this, tr("Quick Open Project"),
				tr("Could not start a new GPlates to open '%1'.")
						.arg(QDir::toNativeSeparators(project_filename)));
		return;
	}

	accept();
}


void
GPlatesQtWidgets::QuickOpenProjectDialog::move_selection(
		int delta)
{
	QTreeWidgetItem *item = d_projects_tree->currentItem();
	if (!item || item->isHidden())
	{
		item = NULL;
	}

	// Walk |delta| visible rows in the requested direction, stopping at the ends.
	const int step = (delta < 0) ? -1 : 1;
	int index = item ? d_projects_tree->indexOfTopLevelItem(item) : (step > 0 ? -1 : d_projects_tree->topLevelItemCount());
	QTreeWidgetItem *target = item;
	for (int remaining = std::abs(delta); remaining > 0; )
	{
		index += step;
		if (index < 0 || index >= d_projects_tree->topLevelItemCount())
		{
			break;
		}
		QTreeWidgetItem *candidate = d_projects_tree->topLevelItem(index);
		if (!candidate->isHidden())
		{
			target = candidate;
			--remaining;
		}
	}

	if (target)
	{
		d_projects_tree->setCurrentItem(target);
		d_projects_tree->scrollToItem(target);
	}
}


bool
GPlatesQtWidgets::QuickOpenProjectDialog::eventFilter(
		QObject *watched,
		QEvent *event)
{
	if (event->type() == QEvent::KeyPress &&
		(watched == d_filter_line_edit || watched == d_projects_tree))
	{
		QKeyEvent *key_event = static_cast<QKeyEvent *>(event);
		switch (key_event->key())
		{
		case Qt::Key_Return:
		case Qt::Key_Enter:
			// Qt::ControlModifier is the Command key on macOS.
			if (key_event->modifiers() & Qt::ControlModifier)
			{
				handle_open_in_new_instance();
			}
			else
			{
				handle_open_here();
			}
			return true;

		case Qt::Key_Up:
		case Qt::Key_Down:
		case Qt::Key_PageUp:
		case Qt::Key_PageDown:
			if (watched == d_filter_line_edit)
			{
				const int page = 10;
				const int key = key_event->key();
				move_selection(
						key == Qt::Key_Up ? -1 :
						key == Qt::Key_Down ? 1 :
						key == Qt::Key_PageUp ? -page : page);
				return true;
			}
			break;

		case Qt::Key_N:
		case Qt::Key_P:
			// Emacs-style Ctrl+N / Ctrl+P = next / previous project (in the search box or the
			// list). On macOS this is the physical Control key, which Qt reports as Meta
			// (Qt::ControlModifier is Command there, so Cmd+N/Cmd+P are left alone).
			{
#if defined(Q_OS_MACOS)
				const Qt::KeyboardModifier emacs_modifier = Qt::MetaModifier;
#else
				const Qt::KeyboardModifier emacs_modifier = Qt::ControlModifier;
#endif
				const Qt::KeyboardModifiers modifiers =
						key_event->modifiers() & ~Qt::KeypadModifier;
				if (modifiers == emacs_modifier)
				{
					move_selection(key_event->key() == Qt::Key_N ? 1 : -1);
					return true;
				}
			}
			break;

		default:
			// Typing while the list has focus goes to the search box.
			if (watched == d_projects_tree &&
				!key_event->text().isEmpty() &&
				key_event->text().at(0).isPrint() &&
				!(key_event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
			{
				d_filter_line_edit->setFocus();
				d_filter_line_edit->insert(key_event->text());
				return true;
			}
			break;
		}
	}

	return QDialog::eventFilter(watched, event);
}
