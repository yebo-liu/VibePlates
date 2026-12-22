/* $Id$ */

/**
 * \file
 * Watches the files of the loaded feature collections for changes made outside GPlates
 * (text editors, scripts, AI agents rewriting GPML), reloads them, and guards saving over them.
 *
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

#ifndef GPLATES_GUI_LOADEDFILEWATCHER_H
#define GPLATES_GUI_LOADEDFILEWATCHER_H

#include <functional>
#include <vector>
#include <boost/noncopyable.hpp>
#include <boost/shared_ptr.hpp>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>

#include "app-logic/FeatureCollectionFileState.h"

#include "file-io/File.h"

#include "model/FeatureCollectionHandle.h"


class QFileSystemWatcher;
class QLabel;
class QPushButton;
class QTimer;
class QToolBar;

namespace GPlatesQtWidgets
{
	class ViewportWindow;
}

namespace GPlatesGui
{
	class FileIOFeedback;


	/**
	 * Watches the file of every loaded feature collection for changes made outside GPlates.
	 *
	 * When a file changes on disk:
	 *  - if the user has not edited its feature collection since GPlates loaded, reloaded or saved
	 *    it, it is reloaded (keeping layers, styles and the focused feature - see
	 *    FileIOFeedback::reload_file) and the status bar says so;
	 *  - otherwise a non-blocking bar at the top of the main window offers
	 *    "Reload from disk (discard my changes)" or "Keep mine";
	 *  - if it was deleted, the bar says so (the file stays loaded).
	 *
	 * Before GPlates writes over a loaded file (every save path goes through
	 * FileIOFeedback::save_file), @a confirm_write asks Overwrite / Reload Instead / Cancel if the file
	 * changed on disk since GPlates loaded or last saved it.
	 *
	 * Edits, not the "unsaved changes" flag alone, decide: many files are flagged unsaved as soon as
	 * they are read (eg, an old GPML version is upgraded, or a rotation file's poles are adjusted to
	 * the short path), and reloading those loses nothing. A model callback on each loaded feature
	 * collection records whether it was modified after its file was read or written.
	 *
	 * A change is detected by comparing the file's size and modification time with those recorded
	 * when GPlates last read or wrote it (the "baseline"), so GPlates' own saves are not changes.
	 * Editors save by writing a new file and renaming it over the old one, which drops a
	 * QFileSystemWatcher file watch, so the file is re-added after each signal and its directory is
	 * watched too (which also catches a deleted file being re-created). Signals are debounced, and a
	 * file is only acted on once its size and time stop changing, so one save gives one reload.
	 *
	 * Owned by FileIOFeedback.
	 */
	class LoadedFileWatcher :
			public QObject
	{
		Q_OBJECT

	public:

		LoadedFileWatcher(
				GPlatesAppLogic::FeatureCollectionFileState &file_state,
				FileIOFeedback &file_io_feedback,
				GPlatesQtWidgets::ViewportWindow &viewport_window,
				QObject *parent_ = NULL);


		/**
		 * Called just before GPlates writes the feature collection of @a file_ref to its file.
		 *
		 * If that file is a loaded file that changed on disk since GPlates loaded or last saved it,
		 * asks the user whether to Overwrite it, Reload Instead (discarding the unsaved changes in
		 * GPlates; only offered when @a file_ref is that loaded file's own feature collection) or
		 * Cancel.
		 *
		 * Returns true if the write should go ahead.
		 */
		bool
		confirm_write(
				const GPlatesFileIO::File::Reference &file_ref);


		/**
		 * Brackets GPlates' own write of @a filename: changes seen while it is being written are
		 * not acted on, and afterwards the file's size and time become its new baseline.
		 */
		class WriteGuard :
				private boost::noncopyable
		{
		public:
			WriteGuard(
					LoadedFileWatcher &watcher,
					const QString &filename);

			~WriteGuard();

		private:
			LoadedFileWatcher &d_watcher;
			QString d_path;
		};


		/**
		 * Called just before GPlates re-reads @a filename (any reload, automatic or from
		 * Manage Feature Collections): the file's current size and time become its baseline,
		 * and any notice about it is dropped.
		 */
		void
		about_to_reload(
				const QString &filename);


		/**
		 * Whether any loaded file was edited in GPlates since it was loaded, reloaded or saved (and
		 * still has unsaved changes), or is a new file (no filename) with unsaved changes.
		 *
		 * Unlike UnsavedChangesTracker::has_unsaved_feature_collections() this ignores files that
		 * were only flagged unsaved by being read (eg, an old GPML version upgraded, rotation poles
		 * adjusted), so it is what the window title's "unsaved" bullet shows.
		 */
		bool
		has_edited_files() const;


		//! Whether the loaded file @a filename changed on disk since it was loaded, reloaded or saved.
		bool
		is_changed_on_disk(
				const QString &filename) const;


		/**
		 * Whether @a feature_collection (of a loaded file) has unsaved changes made in GPlates.
		 */
		bool
		has_unsaved_edits(
				const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection) const;

		/**
		 * Forgets that @a feature_collection was edited: the edits were all taken back.
		 */
		void
		forget_edits(
				const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection);

	Q_SIGNALS:

		/**
		 * Emitted when @a has_edited_files changes (checked once per event-loop turn, after the
		 * model notifications of a load or reload have been delivered and forgotten).
		 */
		void
		edited_files_changed(
				bool has_edited_files);

	private Q_SLOTS:

		void
		handle_file_state_changed();

		void
		handle_file_changed(
				const QString &path);

		void
		handle_directory_changed(
				const QString &path);

		void
		process_pending_changes();

	private:

		/**
		 * What GPlates knows of a file on disk: whether it exists, its size and modification time.
		 */
		struct DiskStamp
		{
			DiskStamp() :
				exists(false),
				size(0),
				modified_msecs(0)
			{  }

			static
			DiskStamp
			of(
					const QString &path);

			bool
			operator==(
					const DiskStamp &other) const;

			bool
			operator!=(
					const DiskStamp &other) const
			{
				return !(*this == other);
			}

			bool exists;
			qint64 size;
			qint64 modified_msecs;
		};

		/**
		 * Whether a loaded feature collection was modified since GPlates read or wrote its file.
		 *
		 * Held by pointer because the model callback that sets @a edited is attached to (and owned by)
		 * this copy of the weak reference, and points at @a edited.
		 */
		struct EditTracker :
				private boost::noncopyable
		{
			EditTracker(
					const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection_,
					const std::function<void ()> &edited_callback);

			GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection;
			bool edited;
		};

		struct WatchedFile
		{
			WatchedFile() :
				reported_missing(false)
			{  }

			//! One per loaded file with this path (usually one).
			std::vector<boost::shared_ptr<EditTracker> > edit_trackers;

			//! The file as GPlates last read or wrote it.
			DiskStamp baseline;

			//! The file when a change was last seen (to wait until it stops changing).
			DiskStamp last_seen;

			//! True once the file was reported deleted (until it re-appears).
			bool reported_missing;
		};

		enum NoticeKind
		{
			CHANGED_WITH_UNSAVED_CHANGES,
			DELETED
		};

		struct Notice
		{
			QString path;
			NoticeKind kind;
		};


		static
		QString
		absolute_path(
				const QString &filename);

		std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference>
		get_loaded_files_with_path(
				const QString &path);

		void
		schedule_check(
				const QString &path);

		void
		update_edit_trackers(
				const QString &path,
				WatchedFile &watched_file);

		bool
		has_unsaved_edits(
				const QString &path) const;

		void
		forget_edits(
				const QString &path,
				bool only_if_saved);

		void
		forget_edits_later(
				const QString &path);

		void
		schedule_edited_files_check();

		void
		check_edited_files();

		void
		begin_write(
				const QString &path);

		void
		end_write(
				const QString &path);

		void
		handle_changed_on_disk(
				const QString &path);

		void
		reload(
				const QString &path);

		void
		update_watched_paths();

		void
		add_notice(
				const QString &path,
				NoticeKind kind);

		void
		remove_notice(
				const QString &path);

		void
		update_notice_bar();

		void
		create_notice_bar();

		void
		handle_reload_notice_clicked();

		void
		handle_keep_notice_clicked();

		void
		handle_dismiss_notice_clicked();

		void
		show_status_message(
				const QString &message);


		GPlatesAppLogic::FeatureCollectionFileState &d_file_state;
		FileIOFeedback &d_file_io_feedback;
		GPlatesQtWidgets::ViewportWindow &d_viewport_window;

		QFileSystemWatcher *d_watcher;
		QTimer *d_debounce_timer;

		//! The loaded files, by absolute path.
		QHash<QString, WatchedFile> d_watched_files;

		//! Files that changed (or may have) and are waiting for the debounce timer.
		QSet<QString> d_pending_paths;

		//! Files GPlates is writing, or asking the user about, right now.
		QSet<QString> d_busy_paths;

		//! Guards against re-entering @a process_pending_changes (eg, from a modal error dialog).
		bool d_processing;

		//! A check of @a has_edited_files is scheduled.
		bool d_edited_files_check_pending;

		//! @a has_edited_files at the last check.
		bool d_had_edited_files;

		//! Notices shown in the notice bar, oldest first (at most one per file).
		QList<Notice> d_notices;

		QPointer<QToolBar> d_notice_bar;
		QLabel *d_notice_label;
		QPushButton *d_reload_button;
		QPushButton *d_keep_button;
		QPushButton *d_dismiss_button;
	};
}

#endif // GPLATES_GUI_LOADEDFILEWATCHER_H
