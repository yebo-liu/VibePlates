/* $Id$ */

/**
 * \file 
 * Contains the definition of class TotalReconstructionSequencesDialog.
 *
 * Most recent change:
 *   $Date$
 * 
 * Copyright (C) 2010 The University of Sydney, Australia
 * Copyright (C) 2011 Geological Survey of Norway
 * Modified for VibePlates by Yebo Liu (Curtin University), 2026.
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

#ifndef GPLATES_QTWIDGETS_TOTALRECONSTRUCTIONSEQUENCESDIALOG_H
#define GPLATES_QTWIDGETS_TOTALRECONSTRUCTIONSEQUENCESDIALOG_H

#include <QDialog>
#include <QPointer>
#include <boost/shared_ptr.hpp>
#include <boost/tuple/tuple.hpp>

#include "ui_TotalReconstructionSequencesDialogUi.h"

#include "GPlatesDialog.h"

#include "app-logic/TRSUtils.h"

#include "file-io/File.h"
#include "file-io/PlatesRotationFileProxy.h"
#include "model/FeatureHandle.h"
#include "model/types.h"

#include "utils/ReferenceCount.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
	class FeatureCollectionFileState;
	class ReconstructionTree;
}

namespace GPlatesGui
{
	class FeatureFocus;
}

namespace GPlatesPresentation
{
	class ViewState;
}

class QCheckBox;
class QLabel;
class QScrollArea;
class QSplitter;

namespace GPlatesQtWidgets
{
	/**
	 * A predicate to filter by plate ID.
	 *
	 * This is the abstract base class in an instance of the Interpreter pattern.
	 *
	 * The concrete derivations are defined in the source file.
	 */
	class PlateIdFilteringPredicate
	{
	public:
		virtual
		~PlateIdFilteringPredicate()
		{  }

		virtual
		bool
		allow_plate_id(
				GPlatesModel::integer_plate_id_type plate_id) const = 0;
	};

	typedef std::map<QTreeWidgetItem*,GPlatesModel::FeatureHandle::weak_ref> tree_item_to_feature_map_type;
	typedef std::map<QTreeWidgetItem*,GPlatesModel::FeatureCollectionHandle::weak_ref> tree_item_to_feature_collection_map_type;

    class CreateTotalReconstructionSequenceDialog;
    class EditTotalReconstructionSequenceDialog;
	class TotalReconstructionSequencesSearchIndex;
	class MetadataDialog;

	class TotalReconstructionSequencesDialog:
		public GPlatesDialog,
		protected Ui_TotalReconstructionSequencesDialog
	{
		Q_OBJECT

	public:
		
		TotalReconstructionSequencesDialog(
				GPlatesAppLogic::FeatureCollectionFileState &file_state,
				GPlatesPresentation::ViewState &view_state,
				QWidget *parent_ = NULL);

                ~TotalReconstructionSequencesDialog();

	public Q_SLOTS:

		/**
		 * Update the dialog (after a file has been loaded or unloaded, for example).
		 */
		void
		update();

		/**
		 * Respond to the "Apply Filter" button.
		 */
		void
		apply_filter();

		/**
		 * Respond to the "Reset Filter" button.
		 */
		void
		reset_filter();

		/**
		 * React when the "current item" of the QTreeWidget has changed.
		 */
		void
		handle_current_item_changed(
				QTreeWidgetItem *current,
				QTreeWidgetItem *previous);

		/**
		 * Respond to the "Edit Sequence" button.                                                                    
		 */
		void
		edit_sequence();

		/**
		 * Respond to the "New Sequence" button.                                                                    
		 */
		void
		create_new_sequence();

		/**
		 * Respond to the "Delete Sequence" button.                                                                    
		 */
		void
		delete_sequence();

		void
		show_metadata();

		void
        disable_enable_pole();

		void
		disable_sequence();

		void
		enable_sequence();

        /**
		 * Update the tree after the TRS feature @a trs_feature has been edited.
		 *
		 * Calls update(), but also restores the state of the tree.
		 */
		void
		update_edited_feature(
				GPlatesModel::FeatureHandle::weak_ref trs_feature);

		/**
		 * Closes the sequence editor (below the list) - discarding unapplied changes.
		 */
		void
		close_sequence_editor();

		/**
		 *  Listen for changes in the file state so that we can update the tree.                                                                   
		 */
		void
		handle_feature_collection_file_state_changed();


		void
		handle_file_reloaded()
		{
			update();
		}


		/*
		* This function should only be used to update pole data from EditTotalReconstructionSequenceDialog.
		* The trs data from EditTotalReconstructionSequenceDialog does not contain metadata.
		* Preserve the original metadata as possible as we could.
		*
		* Updates @a trs_feature (the sequence the editor was opened for - the editor is not modal, so
		* the tree's current item may since have changed).
		*/
		void
		update_sequence(
				GPlatesModel::FeatureHandle::weak_ref trs_feature,
				GPlatesModel::TopLevelProperty::non_null_ptr_type moving_plate_id,
				GPlatesModel::TopLevelProperty::non_null_ptr_type fix_plate_id,
				GPlatesModel::TopLevelProperty::non_null_ptr_type trs);

		bool
		has_metadata(
				GPlatesModel::FeatureCollectionHandle::weak_ref);

		GPlatesModel::FeatureHandle::weak_ref
		get_current_feature();

		/*
		* Insert the feature into rotation file proxy.
		*/
		void
		insert_feature_to_proxy(
				GPlatesModel::FeatureHandle::weak_ref,
				GPlatesFileIO::File::Reference&);

		bool
		is_seq_disabled(
				GPlatesModel::FeatureHandle::weak_ref);

		/**
		 * "Follow selected plate": filter to the focused feature's plate when the focus changes.
		 */
		void
		handle_feature_focus_changed(
				GPlatesGui::FeatureFocus &feature_focus);

		/**
		 * Double-clicking a pole sets the reconstruction time to the pole's time.
		 */
		void
		handle_item_double_clicked(
				QTreeWidgetItem *item,
				int column);

		void
		set_seq_disabled(
				GPlatesModel::FeatureHandle::weak_ref,
				bool flag);

	protected:

		const boost::shared_ptr<PlateIdFilteringPredicate>
		parse_plate_id_filtering_text() const;

		GPlatesFileIO::File::Reference&
		get_current_file_ref();

		GPlatesFileIO::PlatesRotationFileProxy*
		get_current_rotation_file_proxy();

		/**
		 * The rotation file proxy (".grot" files only) of the file containing @a feature_ref.
		 */
		GPlatesFileIO::PlatesRotationFileProxy*
		get_rotation_file_proxy_of_feature(
				GPlatesModel::FeatureHandle::weak_ref feature_ref);

		GPlatesFileIO::PlatesRotationFileProxy*
		get_rotation_file_proxy(
				GPlatesFileIO::File::Reference&);

		/*
		* Remove the feature from rotation file proxy.
		* The @a keep_mprs_header is used to control if the mprs header should be kept.
		*/
		void
		remove_feature_from_proxy(
				GPlatesModel::FeatureHandle::weak_ref,
				bool keep_mprs_header = false);

		/*
		* Insert the feature into rotation file proxy.
		*/
		void
		insert_feature_to_proxy(
				GPlatesModel::FeatureHandle::weak_ref);

		void
		insert_feature_to_proxy(
				GPlatesModel::FeatureHandle::weak_ref,
				GPlatesFileIO::PlatesRotationFileProxy&);

		/*
		*
		*/
		std::vector<GPlatesFileIO::RotationPoleData>
		get_pole_data_from_feature(
				GPlatesModel::FeatureHandle::weak_ref);

		/*
		*
		*/
		GPlatesModel::FeatureCollectionMetadata
		get_current_fc_metadata();


		GPlatesModel::FeatureHandle::iterator
		get_current_metadata_property();

		boost::tuple<
				bool, 
				GPlatesFileIO::File::Reference*>
		get_file_ref(
				GPlatesModel::FeatureCollectionHandle *) const;

	private:
		/**
		 * The loaded feature collection files.
		 */
		GPlatesAppLogic::FeatureCollectionFileState *d_file_state_ptr;

		/**
		 * The search index used to search by plate ID and text-in-comment.
		 */
		boost::shared_ptr<TotalReconstructionSequencesSearchIndex> d_search_index_ptr;


		/**
		 * A map of tree item to model property, so that we can edit the appropriate 
		 * part of the model when we select a TRS tree item.
		 */
		tree_item_to_feature_map_type d_tree_item_to_feature_map;
		/**
		 * The currently selected item in the tree.
		 *
		 * We store this before we edit a TRS so that we can restore the state of the
		 * tree afterwards. 
		 */
		QTreeWidgetItem *d_current_item;

		/**
		 * Whether or not the current item in the tree was expanded.
		 *
		 * Storing this lets us restore the state of the tree after an update.
		 */
		bool d_current_trs_was_expanded;

		/**
		 *                                                                     
		 */
		GPlatesAppLogic::ApplicationState &d_app_state;

		/**
		 * Initialise the signal-slot connections in the constructor.
		 */
		void
		make_signal_slot_connections();

		/**
		 * Connect to signals from a @a FeatureCollectionFileState object.
		 *
		 * FIXME:  Define this function.
		 */
		void
		connect_to_file_state_signals();

		/**
		* The create_trs dialog.
		*/
		boost::scoped_ptr<CreateTotalReconstructionSequenceDialog> d_create_trs_dialog_ptr;


		/**
		* The sequence editor: not modal, shown below the list (in d_editor_area) so the user can
		* change the reconstruction time while editing.
		*/
		QPointer<EditTotalReconstructionSequenceDialog> d_edit_trs_dialog_ptr;

		//! The list (top) and the sequence editor (bottom, when open).
		QSplitter *d_editor_splitter;

		//! Holds the sequence editor; hidden while no sequence is being edited.
		QWidget *d_editor_area;

		//! "Editing 701 rel. 0 (file)" above the sequence editor.
		QLabel *d_editor_title_label;

		//! Holds the sequence editor (so only the editor scrolls sideways in a narrow panel).
		QScrollArea *d_editor_scroll_area;

		/**
		 * Lays the dialog out as the "Rotations" tab of the main window's right-hand column (filter
		 * above the list, buttons below it, the sequence editor under that; no Close button).
		 */
		void
		set_up_as_side_panel();


		/*
		* No need to use boost::scoped_ptr. Set dialog parent properly, 
		* the dialog will be destructed by qt automatically when destructing its parent.
		*/
		MetadataDialog* d_metadata_dlg;

		GPlatesPresentation::ViewState &d_view_state;

		//! "Follow selected plate" (added to the filter row in code).
		QCheckBox *d_follow_selected_plate_checkbox;

		void
		set_up_follow_selected_plate();

		/**
		 * If following, filter to the focused feature's plate and expand its sequences.
		 * Returns false (leaving the filter alone) if not following or no plate is focused.
		 */
		bool
		apply_follow_selected_plate();
	};

}

#endif // GPLATES_QTWIDGETS_TOTALRECONSTRUCTIONSEQUENCESDIALOG_H

