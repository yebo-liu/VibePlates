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

#include <boost/optional.hpp>

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDebug>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QStringList>
#include <QStyle>
#include <QTimer>
#include <QToolBar>

#include "LoadedFileWatcher.h"

#include "FileIOFeedback.h"

#include "file-io/FileInfo.h"

#include "model/FeatureCollectionHandle.h"
#include "model/WeakReferenceCallback.h"

#include "qt-widgets/ViewportWindow.h"


namespace
{
	/**
	 * Act on a file this long after the last change signal (and only once its size and time are
	 * the same as at that signal), so that one save gives one reload.
	 */
	const int DEBOUNCE_MSECS = 400;

	//! How long the status bar shows a message about a reloaded file.
	const int STATUS_MESSAGE_MSECS = 10000;


	/**
	 * Sets a flag when the feature collection it is attached to is modified (or gets new features),
	 * and calls a function (which must be cheap - it is called for every modification).
	 */
	class EditedCallback :
			public GPlatesModel::WeakReferenceCallback<GPlatesModel::FeatureCollectionHandle>
	{
	public:

		EditedCallback(
				bool &edited,
				const std::function<void ()> &edited_callback) :
			d_edited(&edited),
			d_edited_callback(edited_callback)
		{  }

		void
		publisher_modified(
				const weak_reference_type &,
				const modified_event_type &) override
		{
			set_edited();
		}

		void
		publisher_added(
				const weak_reference_type &,
				const added_event_type &) override
		{
			set_edited();
		}

	private:

		void
		set_edited()
		{
			*d_edited = true;
			if (d_edited_callback)
			{
				d_edited_callback();
			}
		}

		bool *d_edited;
		std::function<void ()> d_edited_callback;
	};


	/**
	 * A one-line label that elides its text instead of forcing its width on the layout, so that
	 * the notice bar still fits a narrow (tiled) window. The full text is in the tooltip.
	 */
	class ElidedLabel :
			public QLabel
	{
	public:

		explicit
		ElidedLabel(
				QWidget *parent_) :
			QLabel(parent_)
		{
			setTextFormat(Qt::PlainText);
			setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
		}

		void
		set_full_text(
				const QString &text,
				const QString &tooltip)
		{
			d_full_text = text;
			setToolTip(tooltip);
			update_elided_text();
			updateGeometry();
		}

		QSize
		sizeHint() const override
		{
			return QSize(
					fontMetrics().horizontalAdvance(d_full_text) + 8,
					QLabel::sizeHint().height());
		}

		QSize
		minimumSizeHint() const override
		{
			return QSize(40, QLabel::minimumSizeHint().height());
		}

	protected:

		void
		resizeEvent(
				QResizeEvent *event_) override
		{
			QLabel::resizeEvent(event_);
			update_elided_text();
		}

	private:

		void
		update_elided_text()
		{
			setText(fontMetrics().elidedText(d_full_text, Qt::ElideRight, width()));
		}

		QString d_full_text;
	};
}


GPlatesGui::LoadedFileWatcher::DiskStamp
GPlatesGui::LoadedFileWatcher::DiskStamp::of(
		const QString &path)
{
	DiskStamp stamp;

	// A new QFileInfo, so not a cached stat.
	const QFileInfo file_info(path);
	if (file_info.exists())
	{
		stamp.exists = true;
		stamp.size = file_info.size();
		stamp.modified_msecs = file_info.lastModified().toMSecsSinceEpoch();
	}

	return stamp;
}


bool
GPlatesGui::LoadedFileWatcher::DiskStamp::operator==(
		const DiskStamp &other) const
{
	if (!exists || !other.exists)
	{
		return exists == other.exists;
	}

	return size == other.size && modified_msecs == other.modified_msecs;
}


GPlatesGui::LoadedFileWatcher::EditTracker::EditTracker(
		const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection_,
		const std::function<void ()> &edited_callback) :
	feature_collection(feature_collection_),
	edited(false)
{
	// Attached to our own copy of the weak reference (callbacks are not copied with it).
	feature_collection.attach_callback(new EditedCallback(edited, edited_callback));
}


GPlatesGui::LoadedFileWatcher::WriteGuard::WriteGuard(
		LoadedFileWatcher &watcher,
		const QString &filename) :
	d_watcher(watcher),
	d_path(absolute_path(filename))
{
	if (!d_path.isEmpty())
	{
		d_watcher.begin_write(d_path);
	}
}


GPlatesGui::LoadedFileWatcher::WriteGuard::~WriteGuard()
{
	if (!d_path.isEmpty())
	{
		d_watcher.end_write(d_path);
	}
}


GPlatesGui::LoadedFileWatcher::LoadedFileWatcher(
		GPlatesAppLogic::FeatureCollectionFileState &file_state,
		FileIOFeedback &file_io_feedback,
		GPlatesQtWidgets::ViewportWindow &viewport_window,
		QObject *parent_) :
	QObject(parent_),
	d_file_state(file_state),
	d_file_io_feedback(file_io_feedback),
	d_viewport_window(viewport_window),
	d_watcher(new QFileSystemWatcher(this)),
	d_debounce_timer(new QTimer(this)),
	d_processing(false),
	d_edited_files_check_pending(false),
	d_had_edited_files(false),
	d_notice_label(NULL),
	d_reload_button(NULL),
	d_keep_button(NULL),
	d_dismiss_button(NULL)
{
	setObjectName("LoadedFileWatcher");

	d_debounce_timer->setSingleShot(true);
	d_debounce_timer->setInterval(DEBOUNCE_MSECS);
	QObject::connect(
			d_debounce_timer, &QTimer::timeout,
			this, &LoadedFileWatcher::process_pending_changes);

	QObject::connect(
			d_watcher, &QFileSystemWatcher::fileChanged,
			this, &LoadedFileWatcher::handle_file_changed);
	QObject::connect(
			d_watcher, &QFileSystemWatcher::directoryChanged,
			this, &LoadedFileWatcher::handle_directory_changed);

	// Emitted after files are loaded or unloaded, and after a file is given a new name (Save As).
	QObject::connect(
			&d_file_state, &GPlatesAppLogic::FeatureCollectionFileState::file_state_changed,
			this, &LoadedFileWatcher::handle_file_state_changed);

	handle_file_state_changed();
}


bool
GPlatesGui::LoadedFileWatcher::confirm_write(
		const GPlatesFileIO::File::Reference &file_ref)
{
	const QString path = absolute_path(file_ref.get_file_info().get_qfileinfo().filePath());
	if (path.isEmpty())
	{
		return true;
	}

	// Only loaded files have a version GPlates knows (a new file, or Save As onto a file that is not
	// loaded, is left to the save dialog's own overwrite question).
	QHash<QString, WatchedFile>::iterator watched_iter = d_watched_files.find(path);
	if (watched_iter == d_watched_files.end())
	{
		return true;
	}

	const DiskStamp disk = DiskStamp::of(path);
	if (disk == watched_iter->baseline)
	{
		return true;
	}

	// Offer to reload only if the feature collection being saved is that loaded file's own.
	boost::optional<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_file;
	if (disk.exists)
	{
		const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
				get_loaded_files_with_path(path);
		for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file : loaded_files)
		{
			if (file.get_file().get_feature_collection().handle_ptr() ==
				file_ref.get_feature_collection().handle_ptr())
			{
				loaded_file = file;
				break;
			}
		}
	}

	const QString filename = QFileInfo(path).fileName();

	QMessageBox message_box(&d_viewport_window);
	message_box.setIcon(QMessageBox::Warning);
	message_box.setWindowTitle(tr("File Changed on Disk"));
	QPushButton *overwrite_button = NULL;
	QPushButton *reload_button = NULL;
	if (disk.exists)
	{
		message_box.setText(
				tr("\"%1\" has changed on disk since GPlates loaded or last saved it.").arg(filename));
		message_box.setInformativeText(
				loaded_file
				? tr("Overwrite replaces the file on disk with the version in GPlates.\n"
					"Reload Instead discards the unsaved changes in GPlates and loads the file from disk.")
				: tr("Overwrite replaces the file on disk with the version in GPlates."));
		overwrite_button = message_box.addButton(tr("Overwrite"), QMessageBox::AcceptRole);
		if (loaded_file)
		{
			reload_button = message_box.addButton(tr("Reload Instead"), QMessageBox::ActionRole);
		}
	}
	else
	{
		message_box.setText(
				tr("\"%1\" was deleted from disk after GPlates loaded it.").arg(filename));
		message_box.setInformativeText(tr("Save re-creates it from the version in GPlates."));
		overwrite_button = message_box.addButton(tr("Save"), QMessageBox::AcceptRole);
	}
	QPushButton *cancel_button = message_box.addButton(QMessageBox::Cancel);
	message_box.setDefaultButton(cancel_button);
	message_box.setEscapeButton(cancel_button);

	// Don't act on changes to this file while asking about it.
	d_busy_paths.insert(path);
	message_box.exec();
	d_busy_paths.remove(path);

	if (message_box.clickedButton() == overwrite_button)
	{
		return true;
	}

	if (reload_button &&
		message_box.clickedButton() == reload_button &&
		loaded_file)
	{
		d_file_io_feedback.reload_file(loaded_file.get());
		show_status_message(
				tr("Reloaded %1 from disk - the unsaved changes in GPlates were discarded").arg(filename));
	}

	return false;
}


void
GPlatesGui::LoadedFileWatcher::about_to_reload(
		const QString &filename)
{
	const QString path = absolute_path(filename);

	QHash<QString, WatchedFile>::iterator watched_iter = d_watched_files.find(path);
	if (watched_iter != d_watched_files.end())
	{
		// Read before the file is read: if it changes while being read, that is seen as a change.
		watched_iter->baseline = DiskStamp::of(path);
		watched_iter->last_seen = watched_iter->baseline;
		watched_iter->reported_missing = !watched_iter->baseline.exists;

		// The reload itself modifies the feature collection (once its notifications are delivered).
		forget_edits_later(path);
	}

	remove_notice(path);
}


void
GPlatesGui::LoadedFileWatcher::handle_file_state_changed()
{
	QSet<QString> loaded_paths;
	const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
			d_file_state.get_loaded_files();
	for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &loaded_file : loaded_files)
	{
		const QString path = absolute_path(loaded_file.get_file().get_file_info().get_qfileinfo().filePath());
		if (!path.isEmpty())
		{
			loaded_paths.insert(path);
		}
	}

	// Forget files that are no longer loaded (unloaded, or renamed by Save As).
	QStringList unloaded_paths;
	for (QHash<QString, WatchedFile>::const_iterator watched_iter = d_watched_files.constBegin();
		watched_iter != d_watched_files.constEnd();
		++watched_iter)
	{
		if (!loaded_paths.contains(watched_iter.key()))
		{
			unloaded_paths.append(watched_iter.key());
		}
	}
	for (const QString &path : unloaded_paths)
	{
		d_watched_files.remove(path);
		d_pending_paths.remove(path);
		remove_notice(path);
	}

	// Start watching newly loaded files, as they are now (they have just been read or written).
	for (const QString &path : loaded_paths)
	{
		QHash<QString, WatchedFile>::iterator watched_iter = d_watched_files.find(path);
		if (watched_iter == d_watched_files.end())
		{
			WatchedFile watched_file;
			watched_file.baseline = DiskStamp::of(path);
			watched_file.last_seen = watched_file.baseline;
			watched_file.reported_missing = !watched_file.baseline.exists;
			watched_iter = d_watched_files.insert(path, watched_file);

			// In case the load's own model notifications are still to be delivered.
			forget_edits_later(path);
		}

		update_edit_trackers(path, watched_iter.value());
	}

	update_watched_paths();

	// Files were unloaded, renamed (Save As) or loaded (eg, a new file holding a new feature).
	schedule_edited_files_check();
}


void
GPlatesGui::LoadedFileWatcher::update_edit_trackers(
		const QString &path,
		WatchedFile &watched_file)
{
	// One tracker per loaded feature collection with this path, keeping existing ones.
	std::vector<boost::shared_ptr<EditTracker> > edit_trackers;
	const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
			get_loaded_files_with_path(path);
	for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &loaded_file : loaded_files)
	{
		const GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection =
				loaded_file.get_file().get_feature_collection();
		if (!feature_collection.is_valid())
		{
			continue;
		}

		boost::shared_ptr<EditTracker> edit_tracker;
		for (const boost::shared_ptr<EditTracker> &existing_edit_tracker : watched_file.edit_trackers)
		{
			if (existing_edit_tracker->feature_collection.handle_ptr() == feature_collection.handle_ptr())
			{
				edit_tracker = existing_edit_tracker;
				break;
			}
		}
		if (!edit_tracker)
		{
			edit_tracker.reset(
					new EditTracker(
							feature_collection,
							[this]() { schedule_edited_files_check(); }));
		}

		edit_trackers.push_back(edit_tracker);
	}

	watched_file.edit_trackers.swap(edit_trackers);
}


bool
GPlatesGui::LoadedFileWatcher::has_unsaved_edits(
		const QString &path) const
{
	QHash<QString, WatchedFile>::const_iterator watched_iter = d_watched_files.constFind(path);
	if (watched_iter == d_watched_files.constEnd())
	{
		return false;
	}

	// Unsaved changes made by the user (a feature collection flagged unsaved only because it was
	// changed while being read, eg upgraded, loses nothing by being reloaded).
	for (const boost::shared_ptr<EditTracker> &edit_tracker : watched_iter->edit_trackers)
	{
		if (edit_tracker->edited &&
			edit_tracker->feature_collection.is_valid() &&
			edit_tracker->feature_collection->contains_unsaved_changes())
		{
			return true;
		}
	}

	return false;
}


void
GPlatesGui::LoadedFileWatcher::forget_edits(
		const QString &path,
		bool only_if_saved)
{
	QHash<QString, WatchedFile>::iterator watched_iter = d_watched_files.find(path);
	if (watched_iter == d_watched_files.end())
	{
		return;
	}

	for (const boost::shared_ptr<EditTracker> &edit_tracker : watched_iter->edit_trackers)
	{
		if (only_if_saved &&
			edit_tracker->feature_collection.is_valid() &&
			edit_tracker->feature_collection->contains_unsaved_changes())
		{
			continue;
		}

		edit_tracker->edited = false;
	}

	schedule_edited_files_check();
}


bool
GPlatesGui::LoadedFileWatcher::is_changed_on_disk(
		const QString &filename) const
{
	const QString path = absolute_path(filename);
	const QHash<QString, WatchedFile>::const_iterator watched_iter = d_watched_files.constFind(path);
	return watched_iter != d_watched_files.constEnd() && DiskStamp::of(path) != watched_iter->baseline;
}


bool
GPlatesGui::LoadedFileWatcher::has_unsaved_edits(
		const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection) const
{
	for (const WatchedFile &watched_file : d_watched_files)
	{
		for (const boost::shared_ptr<EditTracker> &edit_tracker : watched_file.edit_trackers)
		{
			if (edit_tracker->edited &&
				edit_tracker->feature_collection.is_valid() &&
				edit_tracker->feature_collection.handle_ptr() == feature_collection.handle_ptr() &&
				edit_tracker->feature_collection->contains_unsaved_changes())
			{
				return true;
			}
		}
	}
	return false;
}


void
GPlatesGui::LoadedFileWatcher::forget_edits(
		const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection)
{
	for (WatchedFile &watched_file : d_watched_files)
	{
		for (const boost::shared_ptr<EditTracker> &edit_tracker : watched_file.edit_trackers)
		{
			if (edit_tracker->feature_collection.is_valid() &&
				edit_tracker->feature_collection.handle_ptr() == feature_collection.handle_ptr())
			{
				edit_tracker->edited = false;
			}
		}
	}
	schedule_edited_files_check();
}


void
GPlatesGui::LoadedFileWatcher::forget_edits_later(
		const QString &path)
{
	// After the current event (by then any model notifications held back by a NotificationGuard
	// during a load or reload have been delivered).
	QTimer::singleShot(
			0,
			this,
			[this, path]()
			{
				forget_edits(path, false/*only_if_saved*/);
			});
}


bool
GPlatesGui::LoadedFileWatcher::has_edited_files() const
{
	for (QHash<QString, WatchedFile>::const_iterator watched_iter = d_watched_files.constBegin();
		watched_iter != d_watched_files.constEnd();
		++watched_iter)
	{
		if (has_unsaved_edits(watched_iter.key()))
		{
			return true;
		}
	}

	// New files (not yet saved under a name) hold only what was made in GPlates.
	const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
			d_file_state.get_loaded_files();
	for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &loaded_file : loaded_files)
	{
		if (!loaded_file.get_file().get_file_info().get_qfileinfo().filePath().isEmpty())
		{
			continue;
		}
		const GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection =
				loaded_file.get_file().get_feature_collection();
		if (feature_collection.is_valid() &&
			feature_collection->contains_unsaved_changes())
		{
			return true;
		}
	}

	return false;
}


void
GPlatesGui::LoadedFileWatcher::schedule_edited_files_check()
{
	if (d_edited_files_check_pending)
	{
		return;
	}
	d_edited_files_check_pending = true;

	// After the current event: by then the model notifications of a load or reload have been
	// delivered and forgotten (forget_edits_later() is queued before this when both happen).
	QTimer::singleShot(0, this, [this]() { check_edited_files(); });
}


void
GPlatesGui::LoadedFileWatcher::check_edited_files()
{
	d_edited_files_check_pending = false;

	const bool edited_files = has_edited_files();
	if (edited_files != d_had_edited_files)
	{
		d_had_edited_files = edited_files;
		Q_EMIT edited_files_changed(edited_files);
	}
}


void
GPlatesGui::LoadedFileWatcher::handle_file_changed(
		const QString &path)
{
	// An editor that saves by renaming a new file over the old one drops the watch: re-add it now
	// (rather than after the debounce) so that a write soon after is not missed.
	if (d_watched_files.contains(path) &&
		!d_watcher->files().contains(path) &&
		QFileInfo::exists(path))
	{
		d_watcher->addPath(path);
	}

	schedule_check(path);
}


void
GPlatesGui::LoadedFileWatcher::handle_directory_changed(
		const QString &path)
{
	// Something in the directory of one or more loaded files was added, removed or renamed
	// (eg, a deleted file re-created). Check each loaded file there (only a stat each).
	for (QHash<QString, WatchedFile>::const_iterator watched_iter = d_watched_files.constBegin();
		watched_iter != d_watched_files.constEnd();
		++watched_iter)
	{
		if (QFileInfo(watched_iter.key()).absolutePath() == path)
		{
			schedule_check(watched_iter.key());
		}
	}
}


void
GPlatesGui::LoadedFileWatcher::schedule_check(
		const QString &path)
{
	QHash<QString, WatchedFile>::iterator watched_iter = d_watched_files.find(path);
	if (watched_iter == d_watched_files.end())
	{
		return;
	}

	watched_iter->last_seen = DiskStamp::of(path);
	d_pending_paths.insert(path);

	// (Re)start the timer: act only once the signals stop.
	d_debounce_timer->start();
}


void
GPlatesGui::LoadedFileWatcher::process_pending_changes()
{
	if (d_pending_paths.isEmpty())
	{
		return;
	}

	// Don't reload under a modal dialog (it may be editing a feature of the file, or be our own
	// question about it), nor when re-entered from a dialog opened while handling a change.
	if (d_processing ||
		QApplication::activeModalWidget())
	{
		d_debounce_timer->start();
		return;
	}

	d_processing = true;

	QStringList ready_paths;
	const QSet<QString> pending_paths = d_pending_paths;
	for (const QString &path : pending_paths)
	{
		QHash<QString, WatchedFile>::iterator watched_iter = d_watched_files.find(path);
		if (watched_iter == d_watched_files.end())
		{
			d_pending_paths.remove(path);
			continue;
		}

		// GPlates is writing it: look again later.
		if (d_busy_paths.contains(path))
		{
			continue;
		}

		// Still being written by someone else: wait until it stops changing.
		const DiskStamp disk = DiskStamp::of(path);
		if (disk != watched_iter->last_seen)
		{
			watched_iter->last_seen = disk;
			continue;
		}

		d_pending_paths.remove(path);
		ready_paths.append(path);
	}

	for (const QString &path : ready_paths)
	{
		// An earlier reload could, in principle, have unloaded it.
		if (d_watched_files.contains(path))
		{
			handle_changed_on_disk(path);
		}
	}

	// Re-add watches dropped by rename-over saves (and watch a re-created file again).
	update_watched_paths();

	d_processing = false;

	if (!d_pending_paths.isEmpty())
	{
		d_debounce_timer->start();
	}
}


void
GPlatesGui::LoadedFileWatcher::handle_changed_on_disk(
		const QString &path)
{
	WatchedFile &watched_file = d_watched_files[path];
	const DiskStamp disk = DiskStamp::of(path);
	const QString filename = QFileInfo(path).fileName();

	if (disk == watched_file.baseline)
	{
		// Not changed since GPlates last read or wrote it (eg, GPlates' own save, a touch-free
		// directory event, or the file was moved away and back).
		if (watched_file.reported_missing)
		{
			watched_file.reported_missing = false;
			remove_notice(path);
		}
		return;
	}

	if (!disk.exists)
	{
		// Keep the file loaded (and its baseline, so that it coming back unchanged is no change).
		if (!watched_file.reported_missing)
		{
			watched_file.reported_missing = true;
			qDebug() << "LoadedFileWatcher:" << path << "was deleted on disk";
			add_notice(path, DELETED);
		}
		return;
	}

	if (watched_file.reported_missing)
	{
		watched_file.reported_missing = false;
		remove_notice(path);
	}

	if (has_unsaved_edits(path))
	{
		// Don't throw away the user's work: ask (without blocking). The baseline stays as it was,
		// so saving still asks before overwriting.
		qDebug() << "LoadedFileWatcher:" << path << "changed on disk but has unsaved changes";
		add_notice(path, CHANGED_WITH_UNSAVED_CHANGES);
		return;
	}

	reload(path);
	show_status_message(tr("Reloaded %1 - changed on disk").arg(filename));
}


void
GPlatesGui::LoadedFileWatcher::reload(
		const QString &path)
{
	// FileIOFeedback::reload_file() keeps the file's layers, styles and the focused feature, and
	// calls about_to_reload() (which updates the baseline and drops any notice).
	const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
			get_loaded_files_with_path(path);
	for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &loaded_file : loaded_files)
	{
		d_file_io_feedback.reload_file(loaded_file);
	}

	// The reload's model notifications have been delivered by now (unless held by an outer guard,
	// which about_to_reload() also covers).
	forget_edits(path, false/*only_if_saved*/);
}


void
GPlatesGui::LoadedFileWatcher::begin_write(
		const QString &path)
{
	d_busy_paths.insert(path);
}


void
GPlatesGui::LoadedFileWatcher::end_write(
		const QString &path)
{
	d_busy_paths.remove(path);

	// Whatever is on disk now is GPlates' own doing (also after a failed write).
	QHash<QString, WatchedFile>::iterator watched_iter = d_watched_files.find(path);
	if (watched_iter != d_watched_files.end())
	{
		watched_iter->baseline = DiskStamp::of(path);
		watched_iter->last_seen = watched_iter->baseline;
		watched_iter->reported_missing = !watched_iter->baseline.exists;

		// Saved: nothing of the user's to lose any more (unless the write failed).
		forget_edits(path, true/*only_if_saved*/);

		remove_notice(path);
		update_watched_paths();
	}
}


void
GPlatesGui::LoadedFileWatcher::update_watched_paths()
{
	QSet<QString> wanted_files;
	QSet<QString> wanted_directories;
	for (QHash<QString, WatchedFile>::const_iterator watched_iter = d_watched_files.constBegin();
		watched_iter != d_watched_files.constEnd();
		++watched_iter)
	{
		const QFileInfo file_info(watched_iter.key());
		if (file_info.exists())
		{
			wanted_files.insert(watched_iter.key());
		}

		const QString directory = file_info.absolutePath();
		if (QFileInfo(directory).isDir())
		{
			wanted_directories.insert(directory);
		}
	}

	const QStringList watched_files = d_watcher->files();
	const QStringList watched_directories = d_watcher->directories();

	QStringList remove_paths;
	for (const QString &path : watched_files)
	{
		if (!wanted_files.contains(path))
		{
			remove_paths.append(path);
		}
	}
	for (const QString &path : watched_directories)
	{
		if (!wanted_directories.contains(path))
		{
			remove_paths.append(path);
		}
	}
	if (!remove_paths.isEmpty())
	{
		d_watcher->removePaths(remove_paths);
	}

	QStringList add_paths;
	for (const QString &path : wanted_files)
	{
		if (!watched_files.contains(path))
		{
			add_paths.append(path);
		}
	}
	for (const QString &path : wanted_directories)
	{
		if (!watched_directories.contains(path))
		{
			add_paths.append(path);
		}
	}
	if (!add_paths.isEmpty())
	{
		d_watcher->addPaths(add_paths);
	}
}


QString
GPlatesGui::LoadedFileWatcher::absolute_path(
		const QString &filename)
{
	if (filename.isEmpty())
	{
		return QString();
	}

	return QFileInfo(filename).absoluteFilePath();
}


std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference>
GPlatesGui::LoadedFileWatcher::get_loaded_files_with_path(
		const QString &path)
{
	std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> files_with_path;

	const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
			d_file_state.get_loaded_files();
	for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &loaded_file : loaded_files)
	{
		if (absolute_path(loaded_file.get_file().get_file_info().get_qfileinfo().filePath()) == path)
		{
			files_with_path.push_back(loaded_file);
		}
	}

	return files_with_path;
}


void
GPlatesGui::LoadedFileWatcher::add_notice(
		const QString &path,
		NoticeKind kind)
{
	// At most one notice per file (the latest).
	for (Notice &notice : d_notices)
	{
		if (notice.path == path)
		{
			notice.kind = kind;
			update_notice_bar();
			return;
		}
	}

	Notice notice;
	notice.path = path;
	notice.kind = kind;
	d_notices.append(notice);

	update_notice_bar();
}


void
GPlatesGui::LoadedFileWatcher::remove_notice(
		const QString &path)
{
	bool removed = false;
	for (int n = d_notices.size() - 1; n >= 0; --n)
	{
		if (d_notices[n].path == path)
		{
			d_notices.removeAt(n);
			removed = true;
		}
	}

	if (removed)
	{
		update_notice_bar();
	}
}


void
GPlatesGui::LoadedFileWatcher::update_notice_bar()
{
	if (d_notices.isEmpty())
	{
		if (d_notice_bar)
		{
			d_notice_bar->hide();
		}
		return;
	}

	if (!d_notice_bar)
	{
		// Created before, so destroyed with the main window (GPlates is closing).
		if (d_notice_label)
		{
			return;
		}

		create_notice_bar();
	}

	const Notice &notice = d_notices.front();
	const QString filename = QFileInfo(notice.path).fileName();

	QString text = (notice.kind == CHANGED_WITH_UNSAVED_CHANGES)
			? tr("%1 changed on disk, but it has unsaved changes in GPlates.").arg(filename)
			: tr("%1 was deleted from disk. GPlates keeps it loaded; saving re-creates it.").arg(filename);
	if (d_notices.size() > 1)
	{
		text.prepend(tr("(1 of %1) ").arg(d_notices.size()));
	}

	static_cast<ElidedLabel *>(d_notice_label)->set_full_text(text, text + "\n" + notice.path);

	d_reload_button->setVisible(notice.kind == CHANGED_WITH_UNSAVED_CHANGES);
	d_keep_button->setVisible(notice.kind == CHANGED_WITH_UNSAVED_CHANGES);
	d_dismiss_button->setVisible(notice.kind == DELETED);

	d_notice_bar->show();
}


void
GPlatesGui::LoadedFileWatcher::create_notice_bar()
{
	// A slim, full-width bar at the top of the main window (a QToolBar in the top tool bar area,
	// so no layout of the main window has to change). Created on first use.
	d_notice_bar = new QToolBar(tr("File Changed on Disk"), &d_viewport_window);
	d_notice_bar->setObjectName("LoadedFileWatcherNoticeBar");
	d_notice_bar->setMovable(false);
	d_notice_bar->setFloatable(false);
	d_notice_bar->setContextMenuPolicy(Qt::PreventContextMenu);
	// Not listed in the main window's context menu of tool bars and docks.
	d_notice_bar->toggleViewAction()->setVisible(false);

	QWidget *content = new QWidget(d_notice_bar);
	content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	QHBoxLayout *layout = new QHBoxLayout(content);
	layout->setContentsMargins(4, 1, 4, 1);
	layout->setSpacing(6);

	QLabel *icon_label = new QLabel(content);
	const int icon_size = content->style()->pixelMetric(QStyle::PM_SmallIconSize);
	icon_label->setPixmap(
			content->style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(icon_size, icon_size));
	layout->addWidget(icon_label);

	d_notice_label = new ElidedLabel(content);
	layout->addWidget(d_notice_label, 1/*stretch*/);

	d_reload_button = new QPushButton(tr("Reload from disk (discard my changes)"), content);
	d_keep_button = new QPushButton(tr("Keep mine"), content);
	d_dismiss_button = new QPushButton(tr("Dismiss"), content);
	QPushButton *const buttons[] = { d_reload_button, d_keep_button, d_dismiss_button };
	for (QPushButton *button : buttons)
	{
		button->setAutoDefault(false);
		button->setAttribute(Qt::WA_MacSmallSize);
		layout->addWidget(button);
	}
	d_reload_button->setToolTip(
			tr("Discard the unsaved changes in GPlates and load the file as it is now on disk."));
	d_keep_button->setToolTip(
			tr("Keep the version in GPlates. Saving it will replace the file on disk."));

	QObject::connect(
			d_reload_button, &QPushButton::clicked,
			this, &LoadedFileWatcher::handle_reload_notice_clicked);
	QObject::connect(
			d_keep_button, &QPushButton::clicked,
			this, &LoadedFileWatcher::handle_keep_notice_clicked);
	QObject::connect(
			d_dismiss_button, &QPushButton::clicked,
			this, &LoadedFileWatcher::handle_dismiss_notice_clicked);

	d_notice_bar->addWidget(content);
	d_viewport_window.addToolBar(Qt::TopToolBarArea, d_notice_bar);
}


void
GPlatesGui::LoadedFileWatcher::handle_reload_notice_clicked()
{
	if (d_notices.isEmpty())
	{
		return;
	}
	const QString path = d_notices.front().path;

	reload(path);
	show_status_message(
			tr("Reloaded %1 from disk - the unsaved changes in GPlates were discarded")
					.arg(QFileInfo(path).fileName()));

	// In case it could not be reloaded (reload_file() normally removes the notice).
	remove_notice(path);
}


void
GPlatesGui::LoadedFileWatcher::handle_keep_notice_clicked()
{
	if (d_notices.isEmpty())
	{
		return;
	}
	const QString path = d_notices.front().path;

	// The user has seen this version on disk and chose theirs: saving now should not ask again
	// (it will if the file changes on disk again).
	QHash<QString, WatchedFile>::iterator watched_iter = d_watched_files.find(path);
	if (watched_iter != d_watched_files.end())
	{
		watched_iter->baseline = DiskStamp::of(path);
		watched_iter->last_seen = watched_iter->baseline;
	}

	remove_notice(path);
	show_status_message(
			tr("Kept the changes in GPlates to %1 - saving will replace the file on disk")
					.arg(QFileInfo(path).fileName()));
}


void
GPlatesGui::LoadedFileWatcher::handle_dismiss_notice_clicked()
{
	if (d_notices.isEmpty())
	{
		return;
	}

	remove_notice(d_notices.front().path);
}


void
GPlatesGui::LoadedFileWatcher::show_status_message(
		const QString &message)
{
	qDebug() << "LoadedFileWatcher:" << message;

	d_viewport_window.status_message(message, STATUS_MESSAGE_MSECS);
}
