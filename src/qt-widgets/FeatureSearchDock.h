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

#ifndef GPLATES_QT_WIDGETS_FEATURESEARCHDOCK_H
#define GPLATES_QT_WIDGETS_FEATURESEARCHDOCK_H

#include <vector>
#include <boost/weak_ptr.hpp>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QTimer>

#include "DockWidget.h"

#include "model/FeatureHandle.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesPresentation
{
	class ViewState;
	class VisualLayer;
}


namespace GPlatesQtWidgets
{
	class ViewportWindow;

	/**
	 * Dock panel that lets the user type a query and find features across
	 * loaded feature collections. Search is restricted to a chosen visual
	 * layer's input feature collections, or to "All loaded layers".
	 *
	 * Tokens are space-separated, case-insensitive, ANDed together; each
	 * token must appear somewhere in the searchable fields (feature type,
	 * gml:name, gpml:reconstructionPlateId, feature id, gml:description).
	 *
	 * A single click on a result focuses the feature and, if the current
	 * reconstruction time falls outside the feature's gml:validTime
	 * [begin, end] interval, jumps to the interval midpoint.
	 */
	class FeatureSearchDock :
			public DockWidget
	{
		Q_OBJECT

	public:

		explicit
		FeatureSearchDock(
				GPlatesGui::DockState &dock_state,
				GPlatesAppLogic::ApplicationState &application_state,
				GPlatesPresentation::ViewState &view_state,
				ViewportWindow &main_window);

	public Q_SLOTS:

		/**
		 * Move keyboard focus into the search QLineEdit. Used by the
		 * Cmd+F shortcut in @a ViewportWindow.
		 */
		void
		focus_search_field();

		/**
		 * Puts @a query in the search box, searches straight away (no debounce) and focuses the
		 * search box. Used by the command palette ("p 101" = find plate 101).
		 */
		void
		search_for(
				const QString &query);

	private Q_SLOTS:

		// Triggered whenever the visual-layer set or ordering changes;
		// we just rebuild the dropdown contents.
		void
		rebuild_layer_combo();

		// User edited the search box. We don't search here — we just
		// kick the debounce timer.
		void
		handle_text_changed(
				const QString &);

		// Fired by @a d_debounce_timer 150 ms after the last keystroke;
		// performs the actual search.
		void
		perform_search();

		// User clicked a result row.
		void
		handle_result_clicked(
				QListWidgetItem *item);

	private:

		void
		set_up_ui();

		// Returns the visual layer currently selected in the dropdown, or
		// an empty weak_ptr if "All loaded layers" is selected (or if the
		// previously-selected layer has since gone away).
		boost::weak_ptr<GPlatesPresentation::VisualLayer>
		current_scope_layer() const;


		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesPresentation::ViewState &d_view_state;

		QComboBox *d_layer_combo;
		QLineEdit *d_search_edit;
		QCheckBox *d_active_only_checkbox;
		QListWidget *d_results_list;
		QLabel *d_status_label;

		// 150 ms debounce so we don't re-search on every keystroke.
		QTimer *d_debounce_timer;

		// Parallel to @a d_layer_combo's items, starting at index 1 (index 0
		// is the "All loaded layers" entry which has no associated layer).
		// We rebuild this whenever VisualLayers emits add/remove/reorder/modify.
		std::vector<boost::weak_ptr<GPlatesPresentation::VisualLayer> > d_combo_layers;

		// Parallel to @a d_results_list's rows: weak_ref to the feature for
		// each result, in display order. We need the weak_ref to focus the
		// feature when its row is clicked.
		std::vector<GPlatesModel::FeatureHandle::weak_ref> d_result_features;
	};
}

#endif // GPLATES_QT_WIDGETS_FEATURESEARCHDOCK_H
