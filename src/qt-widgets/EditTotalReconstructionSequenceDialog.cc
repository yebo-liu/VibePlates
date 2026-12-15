/* $Id: EditTimeSequenceWidget.cc 8310 2010-05-06 15:02:23Z rwatson $ */

/**
 * \file 
 * $Revision: 8310 $
 * $Date: 2010-05-06 17:02:23 +0200 (to, 06 mai 2010) $ 
 * 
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
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTimer>

#include "app-logic/TRSUtils.h"
#include "app-logic/TotalReconstructionSequencePlateIdFinder.h"
#include "app-logic/TotalReconstructionSequenceTimePeriodFinder.h"
#include "model/PropertyValueFinder.h"
#include "model/FeatureHandle.h"
#include "model/FeatureVisitor.h"
#include "model/ModelUtils.h"
#include "model/WeakReferenceCallback.h"
#include "property-values/GpmlFiniteRotation.h"
#include "property-values/GpmlIrregularSampling.h"
#include "property-values/GpmlPlateId.h"
#include "qt-widgets/QtWidgetUtils.h"

#include "EditTotalReconstructionSequenceWidget.h"
#include "TotalReconstructionSequencesDialog.h"
#include "EditTotalReconstructionSequenceDialog.h"


namespace{
    /**
	 * Borrowed from the TopologySectionsTable. Will try using it for itemChanged here. 
	 *
	 * Tiny convenience class to help suppress the @a QTableWidget::cellChanged()
	 * notification in situations where we are updating the table data
	 * programatically. This allows @a react_cell_changed() to differentiate
	 * between changes made by us, and changes made by the user.
	 *
	 * For it to work properly, you must declare one in any TopologySectionsTable
	 * method that directly mucks with table cell data.
	 */
	struct TableUpdateGuard :
			public boost::noncopyable
	{
		TableUpdateGuard(
				bool &guard_flag_ref):
			d_guard_flag_ptr(&guard_flag_ref)
		{
			// Nesting these guards is an error.
			Q_ASSERT(*d_guard_flag_ptr == false);
			*d_guard_flag_ptr = true;
		}
		
		~TableUpdateGuard()
		{
			*d_guard_flag_ptr = false;
		}
		
		bool *d_guard_flag_ptr;
	};


	/**
	 * Tells the (non-modal) editor, on the next event-loop turn, that its sequence was modified,
	 * removed or is being destroyed. The model is not touched from inside the notification.
	 */
	class FeatureWatcher :
			public GPlatesModel::WeakReferenceCallback<GPlatesModel::FeatureHandle>
	{
	public:

		explicit
		FeatureWatcher(
				GPlatesQtWidgets::EditTotalReconstructionSequenceDialog *editor) :
			d_editor(editor)
		{  }

		void
		publisher_modified(
				const weak_reference_type &,
				const modified_event_type &) override
		{
			schedule();
		}

		void
		publisher_deactivated(
				const weak_reference_type &,
				const deactivated_event_type &) override
		{
			schedule();
		}

		void
		publisher_about_to_be_destroyed(
				const weak_reference_type &,
				const about_to_be_destroyed_event_type &) override
		{
			schedule();
		}

	private:

		QPointer<GPlatesQtWidgets::EditTotalReconstructionSequenceDialog> d_editor;

		void
		schedule()
		{
			if (!d_editor)
			{
				return;
			}
			GPlatesQtWidgets::EditTotalReconstructionSequenceDialog *editor = d_editor.data();
			QTimer::singleShot(0, editor, [editor]() { editor->handle_feature_changed(); });
		}
	};
}

GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::EditTotalReconstructionSequenceDialog(
	GPlatesModel::FeatureHandle::weak_ref &trs_feature,
	GPlatesQtWidgets::TotalReconstructionSequencesDialog &trs_dialog,
	QWidget *parent_):
		QDialog(parent_,Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowSystemMenuHint),
		d_trs_feature(trs_feature),
		d_trs_dialog(trs_dialog),
		d_edit_widget_ptr(new GPlatesQtWidgets::EditTotalReconstructionSequenceWidget(this)),
		d_changed_elsewhere(false),
		d_status_label(NULL)
{
	setupUi(this);
	
	// Set these to false to prevent buttons from stealing Enter events from the spinboxes
	// in the enclosed widget.
	buttonbox->button(QDialogButtonBox::Apply)->setAutoDefault(false);
	buttonbox->button(QDialogButtonBox::Cancel)->setAutoDefault(false);
	buttonbox->button(QDialogButtonBox::Apply)->setDefault(false);
	buttonbox->button(QDialogButtonBox::Cancel)->setDefault(false);

	buttonbox->button(QDialogButtonBox::Apply)->setText(tr("&Apply"));
	buttonbox->button(QDialogButtonBox::Cancel)->setText(tr("&Cancel"));

	make_connections();

    QtWidgetUtils::add_widget_to_placeholder(d_edit_widget_ptr.get(),widget_placeholder);
	// Shown below the sequence list in the (often narrow) "Rotations" side panel.
	d_edit_widget_ptr->set_compact_layout();
	gridLayout->setContentsMargins(0, 0, 0, 0);

	// A line under the buttons for "changed elsewhere" / "no longer loaded" (the editor is not modal).
	d_status_label = new QLabel(this);
	d_status_label->setWordWrap(true);
	d_status_label->setStyleSheet("QLabel { color: #b35c00; }");
	d_status_label->hide();
	gridLayout->addWidget(d_status_label, 2, 0, 1, 3);

	// Hear about changes made elsewhere while the editor is open.
	d_watched_trs_feature = d_trs_feature;
	d_watched_trs_feature.attach_callback(new FeatureWatcher(this));

	load_from_feature();
}


void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::load_from_feature()
{
	if (!d_trs_feature.is_valid())
	{
		return;
	}

	GPlatesAppLogic::TRSUtils::TRSFinder trs_finder;
	trs_finder.visit_feature(d_trs_feature);

	if (!trs_finder.can_process_trs())
	{
		return;
	}

	d_irregular_sampling_property_iterator = trs_finder.irregular_sampling_property_iterator();	
	d_irregular_sampling = trs_finder.irregular_sampling();
	d_moving_plate_id = trs_finder.moving_ref_frame_plate_id();
	d_fixed_plate_id = trs_finder.fixed_ref_frame_plate_id();
	d_moving_ref_frame_iterator = trs_finder.moving_ref_frame_property_iterator();
	d_fixed_ref_frame_iterator = trs_finder.fixed_ref_frame_property_iterator();

	d_edit_widget_ptr->update_table_widget_from_property(*d_irregular_sampling);
	d_edit_widget_ptr->set_moving_plate_id(*d_moving_plate_id);
	d_edit_widget_ptr->set_fixed_plate_id(*d_fixed_plate_id);
	d_edit_widget_ptr->set_action_widget_in_row(0);

	buttonbox->button(QDialogButtonBox::Apply)->setEnabled(false);

	d_loaded_revision_id = d_trs_feature->revision_id();
	d_changed_elsewhere = false;
	set_status(QString());
}

GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::~EditTotalReconstructionSequenceDialog()
{  }

void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::handle_apply()
{
	//FIXME: should we close the edit dialog on apply?

	if (!d_trs_feature.is_valid())
	{
		QMessageBox::warning(
				this,
				tr("Apply"),
				tr("This sequence is no longer loaded (its file was reloaded or unloaded, or the "
					"sequence was deleted), so the changes cannot be applied. Close the editor "
					"and edit the sequence again."));
		return;
	}
	if (d_changed_elsewhere &&
		QMessageBox::question(
				this,
				tr("Apply"),
				tr("This sequence was changed elsewhere (eg, by the pole manipulation tool) after "
					"it was opened here. Applying replaces that change with the poles in this "
					"editor.\n\nApply anyway?"),
				QMessageBox::Apply | QMessageBox::Cancel,
				QMessageBox::Cancel) != QMessageBox::Apply)
	{
		return;
	}

	d_edit_widget_ptr->sort_table_by_time();

	if (!d_edit_widget_ptr->validate())
	{
		return;
	}

	// Update the irregular sampling property.
	GPlatesModel::TopLevelProperty::non_null_ptr_type trs =
		d_edit_widget_ptr->get_irregular_sampling_property_value_from_table_widget();

	// Update the plate-id properties.
	GPlatesModel::TopLevelProperty::non_null_ptr_type moving_prop = 
		GPlatesModel::TopLevelPropertyInline::create(
		GPlatesModel::PropertyName::create_gpml("movingReferenceFrame"),
		GPlatesPropertyValues::GpmlPlateId::create(d_edit_widget_ptr->moving_plate_id()));

	GPlatesModel::TopLevelProperty::non_null_ptr_type fixed_prop = 
		GPlatesModel::TopLevelPropertyInline::create(
		GPlatesModel::PropertyName::create_gpml("fixedReferenceFrame"),
		GPlatesPropertyValues::GpmlPlateId::create(d_edit_widget_ptr->fixed_plate_id()));

	// The sequence this editor was opened for (not the list's current item, which may since
	// have changed: the editor is not modal).
	d_trs_dialog.update_sequence(d_trs_feature,moving_prop,fixed_prop,trs);
	if (d_trs_feature.is_valid())
	{
		d_loaded_revision_id = d_trs_feature->revision_id();
	}
	d_changed_elsewhere = false;
	set_status(QString());
	d_trs_dialog.update_edited_feature(d_trs_feature);

	buttonbox->button(QDialogButtonBox::Apply)->setEnabled(false);

}

void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::handle_cancel()
{
	reject();
}


void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::make_connections()
{
	QObject::connect(
		buttonbox->button(QDialogButtonBox::Apply),SIGNAL(clicked()),
		this,SLOT(handle_apply()));
	QObject::connect(
		buttonbox->button(QDialogButtonBox::Cancel),SIGNAL(clicked()),
		this,SLOT(handle_cancel()));
	QObject::connect(
		d_edit_widget_ptr.get(),SIGNAL(table_validity_changed(bool)),
		this,SLOT(handle_table_validity_changed(bool)));
	QObject::connect(
		d_edit_widget_ptr.get(),SIGNAL(plate_ids_have_changed()),
		this,SLOT(handle_plate_ids_changed()));
}


void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::handle_table_validity_changed(
	bool valid)
{
	buttonbox->button(QDialogButtonBox::Apply)->setEnabled(valid);
}

void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::handle_plate_ids_changed()
{
	buttonbox->button(QDialogButtonBox::Apply)->setEnabled(true);
}


bool
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::has_unapplied_changes() const
{
	return buttonbox->button(QDialogButtonBox::Apply)->isEnabled();
}


bool
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::confirm_discard_unapplied_changes()
{
	if (!has_unapplied_changes() ||
		!d_trs_feature.is_valid())  // nothing can be applied any more
	{
		return true;
	}

	// (a button of our own: macOS labels QMessageBox::Discard "Don't Save", which reads as if
	// something were about to be saved)
	QMessageBox message_box(
			QMessageBox::Question,
			tr("Discard Changes"),
			tr("The sequence being edited has changes that have not been applied.\n\n"
				"Discard them?"),
			QMessageBox::Cancel,
			this);
	QPushButton *discard_button = message_box.addButton(tr("Discard Changes"), QMessageBox::DestructiveRole);
	message_box.setDefaultButton(QMessageBox::Cancel);
	message_box.exec();
	return message_box.clickedButton() == discard_button;
}


void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::reject()
{
	// Embedded below the sequence list (not modal): Cancel or Escape must not silently drop edits.
	if (!isWindow() &&
		!confirm_discard_unapplied_changes())
	{
		return;
	}
	QDialog::reject();
}


void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::handle_feature_changed()
{
	if (!d_trs_feature.is_valid())
	{
		buttonbox->button(QDialogButtonBox::Apply)->setEnabled(false);
		set_status(tr("This sequence is no longer loaded (its file was reloaded or unloaded, or the "
				"sequence was deleted). Close the editor and edit the sequence again."));
		return;
	}

	if (d_trs_feature->revision_id() == d_loaded_revision_id)
	{
		return;  // our own Apply, or nothing that matters
	}

	if (!has_unapplied_changes())
	{
		// Nothing to lose here: show the sequence as it now is.
		load_from_feature();
		return;
	}

	d_changed_elsewhere = true;
	set_status(tr("This sequence was changed elsewhere (eg, by the pole manipulation tool) after it "
			"was opened here. Apply would replace that change."));
}


void
GPlatesQtWidgets::EditTotalReconstructionSequenceDialog::set_status(
		const QString &text)
{
	if (!d_status_label)
	{
		return;
	}
	d_status_label->setText(text);
	d_status_label->setVisible(!text.isEmpty());
}
