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

#ifndef GPLATES_QT_WIDGETS_PROBLEMSDOCK_H
#define GPLATES_QT_WIDGETS_PROBLEMSDOCK_H

#include <memory>
#include <vector>
#include <boost/optional.hpp>
#include <boost/shared_ptr.hpp>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include "DockWidget.h"

#include "app-logic/ModelIssues.h"

#include "maths/GeometryOnSphere.h"
#include "maths/LatLonPoint.h"


class QAction;
class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class QMenu;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QTimer;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace GPlatesAppLogic
{
	class ApplicationState;
	class ReviewListIssueProvider;
}

namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesViewOperations
{
	class RenderedGeometryLayer;
}

namespace GPlatesQtWidgets
{
	class ViewportWindow;

	/**
	 * The Problems panel (a tab of the right-hand column): the issues that the registered
	 * @a ModelIssueProvider s find at the current reconstruction time, plus the items of a loaded
	 * review list, like the Problems list of a code editor.
	 *
	 * Issues are re-collected after each reconstruction, but only while the panel is showing
	 * and after a short pause (so scrubbing and animation do not stall). Choosing an issue (click,
	 * Return, F8 / Shift+F8) sets its time, centres the view on it, focuses its feature and
	 * highlights its geometry in a rendered layer of its own (HIGHLIGHT_LAYER) until another issue
	 * is chosen or the panel is hidden. "Scan…" runs the providers that support it over a range
	 * of times, one step per event-loop turn, and lists the results grouped by time.
	 */
	class ProblemsDock :
			public DockWidget
	{
		Q_OBJECT

	public:

		ProblemsDock(
				GPlatesGui::DockState &dock_state,
				ViewportWindow &main_window);

		~ProblemsDock();

		/**
		 * "Show Problems" (Cmd+Shift+M), "Next Problem" (F8) and "Previous Problem" (Shift+F8),
		 * for the Window menu (their shortcuts work wherever the main window has focus).
		 */
		QList<QAction *>
		get_window_menu_actions() const;

		/**
		 * Loads a review list (JSON or CSV) and lists its items; if @a show_panel, shows the panel.
		 * Returns false with @a error if it could not be loaded (the previous list stays).
		 */
		bool
		load_review_list(
				const QString &path,
				QString &error,
				QStringList &warnings,
				bool show_panel = true);

		GPlatesAppLogic::ReviewListIssueProvider &
		get_review_list()
		{
			return *d_review_list;
		}
		/**
		 * While comparing with a baseline (View > Compare with a Baseline) a line at the top sums up the
		 * comparison, and the list has only the differences unless its box is unticked.
		 */
		void
		set_comparing_with_baseline(
				bool comparing);

	public Q_SLOTS:

		//! Shows the panel, brings its tab to the front and focuses the list.
		void
		show_panel();

		void
		go_to_next_issue();

		void
		go_to_previous_issue();

		void
		choose_review_list();

		void
		choose_scan_time_range();

	private Q_SLOTS:

		void
		handle_show_action_triggered();

		void
		handle_visibility_changed(
				bool visible);

		void
		handle_reconstructed();

		void
		handle_issues_invalidated();

		void
		collect_now();

		void
		rebuild_tree();

		void
		handle_current_item_changed();

		void
		handle_item_clicked(
				QTreeWidgetItem *item);

		void
		scan_next_step();

		void
		cancel_scan();

		void
		clear_scan();

	private:

		struct Entry
		{
			GPlatesAppLogic::ModelIssue issue;
			const GPlatesAppLogic::ModelIssueProvider *provider = nullptr;
			QString provider_name;
			QString key;
			bool is_review = false;
			//! Reconstruction time the issue was collected at (for issues without their own time).
			boost::optional<double> collected_at_time;
		};

		struct ProviderIssues
		{
			std::shared_ptr<GPlatesAppLogic::ModelIssueProvider> provider;
			std::vector<GPlatesAppLogic::ModelIssue> issues;
			double collected_at_time = 0;
			QString error;
		};

		struct Scan
		{
			std::vector<double> times;
			std::size_t next_index = 0;
			double begin_time = 0;
			double end_time = 0;
			double time_step = 0;
			std::vector<std::shared_ptr<GPlatesAppLogic::ModelIssueProvider>> providers;
			std::vector<Entry> entries;
			bool running = false;
			bool cancelled = false;
			QStringList errors;
			QElapsedTimer last_rebuild;
		};

		struct Highlight
		{
			boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> geometry;
			boost::optional<GPlatesMaths::LatLonPoint> point;
			//! Shown only at this time (none = at all times).
			boost::optional<double> time;
		};

		void
		set_up_ui();

		bool
		is_showing() const;

		void
		schedule_collect();

		void
		collect_providers(
				bool review_list_only);

		void
		rebuild_entries();

		void
		update_title_and_status();

		void
		update_review_controls();

		void
		update_scan_controls();

		void
		update_category_menu();

		void
		update_column_visibility();

		//! Shows the panel and brings its tab to the front (and focuses the list if @a focus_list).
		void
		show_and_raise(
				bool focus_list);

		bool
		entry_passes_filter(
				const Entry &entry,
				const QStringList &tokens) const;

		const Entry *
		get_entry(
				QTreeWidgetItem *item) const;

		const Entry *
		current_entry() const;

		void
		select_entry_by_key(
				const QString &key);

		/**
		 * The issue rows (not time-group rows) in display order.
		 */
		QList<QTreeWidgetItem *>
		get_issue_items() const;

		void
		go_to_item(
				QTreeWidgetItem *item);

		void
		go_to_entry(
				const Entry &entry);

		void
		step_issue(
				int direction);

		void
		set_highlight(
				const Highlight &highlight);

		void
		clear_highlight();

		void
		render_highlight();

		//! Records a verdict for the current review item ("accept"/"reject"; same again clears it).
		void
		set_review_verdict(
				const QString &verdict,
				bool advance);

		void
		save_comment();

		bool
		handle_tree_key(
				int key,
				Qt::KeyboardModifiers modifiers,
				bool shortcut_override);

		void
		start_scan(
				double begin_time,
				double end_time,
				double time_step);

		void
		finish_scan();

		boost::optional<double>
		get_oldest_model_time() const;

		std::vector<std::shared_ptr<GPlatesAppLogic::ModelIssueProvider>>
		get_scan_providers() const;

		bool
		eventFilter(
				QObject *watched,
				QEvent *event) override;


		ViewportWindow &d_main_window;
		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesPresentation::ViewState &d_view_state;

		std::shared_ptr<GPlatesAppLogic::ReviewListIssueProvider> d_review_list;

		//! Issues of each provider at the current time (the review list's included).
		std::vector<ProviderIssues> d_provider_issues;

		Scan d_scan;
		bool d_scan_mode;

		//! What is listed: the provider issues (or the scan's) plus the review items.
		std::vector<Entry> d_entries;

		//! Whether the panel is on screen (false while its tab is behind another tab).
		bool d_showing;
		bool d_dirty;
		bool d_collecting;
		qint64 d_last_collect_ms;
		QTimer *d_collect_timer;
		QTimer *d_filter_timer;

		//! Shown columns that have something to show (set by @a rebuild_tree).
		bool d_column_has_content[5];

		QSet<QString> d_hidden_categories;
		bool d_show_severity[3];
		QHash<QString, QString> d_pending_comments;

		//! Key of the issue last selected (kept while a filter hides it).
		QString d_selected_key;

		Highlight d_highlight;
		//! Two child layers of HIGHLIGHT_LAYER (drawn in that order): a black outline, then the colour.
		boost::shared_ptr<GPlatesViewOperations::RenderedGeometryLayer> d_highlight_outline_layer;
		boost::shared_ptr<GPlatesViewOperations::RenderedGeometryLayer> d_highlight_layer;

		QAction *d_show_action;
		QAction *d_next_action;
		QAction *d_previous_action;

		QLineEdit *d_filter_edit;
		QToolButton *d_severity_buttons[3];
		QToolButton *d_category_button;
		QMenu *d_category_menu;
		QToolButton *d_scan_button;
		QToolButton *d_review_button;
		QAction *d_reload_review_action;
		QAction *d_close_review_action;
		QFrame *d_baseline_banner;
		QLabel *d_baseline_label;
		QCheckBox *d_only_differences_check_box;
		QFrame *d_scan_banner;
		QLabel *d_scan_label;
		QProgressBar *d_scan_progress;
		QPushButton *d_scan_cancel_button;
		QPushButton *d_scan_clear_button;
		QTreeWidget *d_tree;
		QScrollArea *d_details_area;
		QLabel *d_details_label;
		QFrame *d_review_box;
		QLineEdit *d_comment_edit;
		QToolButton *d_accept_button;
		QToolButton *d_reject_button;
		QLabel *d_status_label;
	};
}

#endif // GPLATES_QT_WIDGETS_PROBLEMSDOCK_H
