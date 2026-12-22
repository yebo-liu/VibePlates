/* $Id$ */

/**
 * \file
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
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#include <algorithm>
#include <cmath>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include "RotationAdjustDock.h"

#include "AgentPresence.h"
#include "BaselineActions.h"
#include "DockLayout.h"
#include "TotalReconstructionSequencesDialog.h"
#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/BaselineComparison.h"
#include "app-logic/BaselineModel.h"
#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/LayerProxyUtils.h"
#include "app-logic/ReconstructHandle.h"
#include "app-logic/ReconstructedFeatureGeometry.h"
#include "app-logic/StageRotationRates.h"

#include "gui/AgentCommandServer.h"
#include "gui/AnimationController.h"
#include "gui/Dialogs.h"
#include "gui/FeatureFocus.h"
#include "gui/FileIOFeedback.h"
#include "gui/LoadedFileWatcher.h"
#include "gui/PoleFitModel.h"
#include "gui/RotationNavigation.h"

#include "maths/Centroid.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/PolygonOnSphere.h"
#include "maths/Vector3D.h"

#include "model/ModelInterface.h"
#include "model/NotificationGuard.h"
#include "model/TopLevelPropertyInline.h"

#include "presentation/ViewState.h"

#include "property-values/GpmlPlateId.h"


namespace
{
	using GPlatesAppLogic::PlateMove;
	using GPlatesAppLogic::RotationAdjustment;
	using GPlatesMaths::Rotation;

	const char *const CHECK_BOUNDARIES_SETTINGS_KEY = "gplates_cc/adjust_rotation/check_boundaries";
	const char *const STEP_SETTINGS_KEY = "gplates_cc/adjust_rotation/step";

	//! The model follows typing after this long, so that several quick steps are one reconstruction.
	const int APPLY_DELAY_MSEC = 15;

	//! The boundaries are checked when nothing was typed for this long.
	const int CHECK_DELAY_MSEC = 400;

	//! Ages at which boundaries are checked, besides the adjusted age.
	const unsigned int NUM_CHECK_TIMES = 12;
	const unsigned int NUM_CHECK_TIMES_AND_OLDER = 24;


	QString
	format_number(
			double value,
			int decimals)
	{
		QString text = QString::number(value, 'f', decimals);
		if (text.contains('.'))
		{
			while (text.endsWith('0'))
			{
				text.chop(1);
			}
			if (text.endsWith('.'))
			{
				text.chop(1);
			}
		}
		return text == "-0" ? QString("0") : text;
	}


	QString
	format_age(
			double age)
	{
		return format_number(age, 2);
	}


	//! Latitude, longitude and angle.
	void
	get_pole_values(
			const GPlatesMaths::FiniteRotation &pole,
			double values[3])
	{
		if (GPlatesMaths::represents_identity_rotation(pole.unit_quat()))
		{
			values[0] = 90;
			values[1] = 0;
			values[2] = 0;
			return;
		}
		const GPlatesMaths::UnitQuaternion3D::RotationParams params =
				pole.unit_quat().get_rotation_params(pole.axis_hint());
		const GPlatesMaths::LatLonPoint point =
				GPlatesMaths::make_lat_lon_point(GPlatesMaths::PointOnSphere(params.axis));
		values[0] = point.latitude();
		values[1] = point.longitude();
		values[2] = GPlatesMaths::convert_rad_to_deg(params.angle.dval());
	}


	bool
	is_identity(
			const Rotation &rotation)
	{
		return GPlatesMaths::represents_identity_rotation(rotation.quat());
	}


	GPlatesModel::TopLevelProperty::non_null_ptr_type
	create_plate_id_property(
			const char *name,
			GPlatesModel::integer_plate_id_type plate_id)
	{
		return GPlatesModel::TopLevelPropertyInline::create(
				GPlatesModel::PropertyName::create_gpml(name),
				GPlatesPropertyValues::GpmlPlateId::create(plate_id));
	}


	/**
	 * Replaces the poles of a sequence, also in the copy of the file's text that .rot files are saved from.
	 */
	void
	set_sequence(
			GPlatesQtWidgets::ViewportWindow &main_window,
			const GPlatesModel::FeatureHandle::weak_ref &feature,
			const GPlatesModel::TopLevelProperty::non_null_ptr_type &property)
	{
		boost::optional<GPlatesModel::integer_plate_id_type> plate_ids[2];
		const char *const names[2] = { "movingReferenceFrame", "fixedReferenceFrame" };
		for (int n = 0; n < 2; ++n)
		{
			const boost::optional<GPlatesPropertyValues::GpmlPlateId::non_null_ptr_to_const_type> plate_id =
					GPlatesModel::get_property_value<GPlatesPropertyValues::GpmlPlateId>(
							feature, GPlatesModel::PropertyName::create_gpml(names[n]));
			if (!plate_id)
			{
				return;
			}
			plate_ids[n] = plate_id.get()->get_value();
		}
		main_window.dialogs().total_reconstruction_sequences_dialog().update_sequence(
				feature,
				create_plate_id_property(names[0], plate_ids[0].get()),
				create_plate_id_property(names[1], plate_ids[1].get()),
				property);
	}


	QDoubleSpinBox *
	create_spinbox(
			QWidget *parent,
			double limit,
			int decimals,
			const QString &tool_tip)
	{
		QDoubleSpinBox *spinbox = new QDoubleSpinBox(parent);
		spinbox->setRange(-limit, limit);
		spinbox->setDecimals(decimals);
		spinbox->setSuffix(QString::fromUtf8("\302\260"));
		spinbox->setToolTip(tool_tip);
		spinbox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		spinbox->setMinimumWidth(70);
		spinbox->setButtonSymbols(QAbstractSpinBox::NoButtons);
		// "1." or "-" while typing should not move the plate, but "1.2" should.
		spinbox->setKeyboardTracking(true);
		return spinbox;
	}
}


GPlatesQtWidgets::RotationAdjustDock::RotationAdjustDock(
		GPlatesGui::DockState &dock_state,
		ViewportWindow &main_window) :
	DockWidget(tr("Adjust Rotation"), dock_state, main_window, QString("RotationAdjust")),
	d_main_window(main_window),
	d_rotation(Rotation::create_identity_rotation()),
	d_centre(GPlatesMaths::PointOnSphere::north_pole),
	d_apply_timer(new QTimer(this)),
	d_check_timer(new QTimer(this)),
	d_is_saving(false),
	d_updating_fields(false)
{
	d_pole[0] = d_pole[1] = d_pole[2] = 0;

	set_up_ui();

	d_apply_timer->setSingleShot(true);
	d_apply_timer->setInterval(APPLY_DELAY_MSEC);
	QObject::connect(d_apply_timer, &QTimer::timeout, this, [this]() { apply_now(); });

	d_check_timer->setSingleShot(true);
	QObject::connect(d_check_timer, &QTimer::timeout, this, [this]()
			{
				if (check_next_time())
				{
					d_check_timer->start(0);  // the next age after the events that are waiting
				}
			});

	GPlatesAppLogic::ApplicationState &application_state = main_window.get_application_state();
	QObject::connect(
			&application_state, &GPlatesAppLogic::ApplicationState::reconstruction_time_changed,
			this, [this]() { update_texts(); });
	QObject::connect(
			&application_state, &GPlatesAppLogic::ApplicationState::anchor_plate_id_changed,
			this, [this]() { handle_anchor_changed(); });
	// Other edits, reloads and unloading. (Our own changes are over when these arrive.)
	QObject::connect(
			&application_state, &GPlatesAppLogic::ApplicationState::reconstructed,
			this, [this]()
			{
				if (d_adjustment && !d_adjustment->is_valid())
				{
					// Not while the model is telling about it.
					QTimer::singleShot(0, this, [this]() { handle_interference(); });
				}
			});

	GPlatesGui::FeatureFocus &feature_focus = main_window.get_view_state().get_feature_focus();
	QObject::connect(
			&feature_focus, &GPlatesGui::FeatureFocus::focus_changed,
			this, [this](GPlatesGui::FeatureFocus &focus)
			{
				const boost::optional<GPlatesModel::integer_plate_id_type> plate_id =
						GPlatesGui::RotationNavigation::get_reconstruction_plate_id(focus.focused_feature());
				if (!d_adjustment && plate_id)
				{
					d_plate_spinbox->setValue(static_cast<int>(plate_id.get()));
				}
			});

	GPlatesGui::FileIOFeedback &file_io_feedback = main_window.file_io_feedback();
	QObject::connect(
			&file_io_feedback, &GPlatesGui::FileIOFeedback::about_to_save_file,
			this, [this]()
			{
				if (d_adjustment && d_adjustment->is_applied() && take_out())
				{
					d_is_saving = true;
				}
			});
	QObject::connect(
			&file_io_feedback, &GPlatesGui::FileIOFeedback::finished_saving_file,
			this, [this]()
			{
				if (d_is_saving)
				{
					d_is_saving = false;
					apply_now();
					d_main_window.status_message(tr(
							"Saved without the change to plate %1, which is still being tried out (Keep it, then save).")
									.arg(d_adjustment ? d_adjustment->get_plate_id() : 0));
				}
			});

	QPointer<RotationAdjustDock> self(this);
	GPlatesGui::AgentCommandServer::register_command(
			"adjust_rotation",
			[self](const QJsonObject &command, QJsonObject &result)
			{
				if (self)
				{
					self->handle_agent_command(command, result);
				}
			});

	update_enabled();
	update_texts();
}


GPlatesQtWidgets::RotationAdjustDock::~RotationAdjustDock()
{  }


void
GPlatesQtWidgets::RotationAdjustDock::set_up_ui()
{
	QWidget *container = new QWidget(this);
	QVBoxLayout *outer = new QVBoxLayout(container);
	outer->setContentsMargins(6, 6, 6, 6);
	outer->setSpacing(6);

	{
		QHBoxLayout *row = new QHBoxLayout();
		row->addWidget(new QLabel(tr("Plate"), container));
		d_plate_spinbox = new QSpinBox(container);
		d_plate_spinbox->setRange(0, 999999999);
		d_plate_spinbox->setButtonSymbols(QAbstractSpinBox::NoButtons);
		d_plate_spinbox->setMinimumWidth(60);
		d_plate_spinbox->setToolTip(tr("The plate to move (follows the selected feature). Return starts."));
		d_plate_spinbox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		row->addWidget(d_plate_spinbox, 1);
		d_start_button = new QPushButton(tr("Start"), container);
		d_start_button->setToolTip(tr("Start adjusting this plate at the current age."));
		row->addWidget(d_start_button);
		outer->addLayout(row);
	}

	d_check_boundaries_checkbox = new QCheckBox(tr("Check the boundaries"), container);
	d_check_boundaries_checkbox->setToolTip(tr(
			"Compare gaps, overlaps and jumps at the ages that the change affects with the model before the "
			"change. The Problems panel lists them. Starting takes a few seconds longer with a large model."));
	d_check_boundaries_checkbox->setChecked(QSettings().value(CHECK_BOUNDARIES_SETTINGS_KEY, true).toBool());
	outer->addWidget(d_check_boundaries_checkbox);

	const auto create_text = [container]()
			{
				QLabel *label = new QLabel(container);
				label->setWordWrap(true);
				label->setTextFormat(Qt::RichText);
				label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
				label->setTextInteractionFlags(Qt::TextBrowserInteraction);
				return label;
			};
	d_status_label = create_text();
	outer->addWidget(d_status_label);

	d_edit_widget = new QWidget(container);
	QGridLayout *grid = new QGridLayout(d_edit_widget);
	grid->setContentsMargins(0, 0, 0, 0);
	grid->setHorizontalSpacing(6);
	grid->setVerticalSpacing(4);
	for (int column = 0; column < 3; ++column)
	{
		grid->setColumnStretch(column, 1);
	}
	int row = 0;

	const auto add_field = [&](const QString &name, QDoubleSpinBox *spinbox, int column)
			{
				QLabel *label = new QLabel(name, d_edit_widget);
				label->setBuddy(spinbox);
				grid->addWidget(label, row, column);
				grid->addWidget(spinbox, row + 1, column);
			};

	d_north_spinbox = create_spinbox(d_edit_widget, 180, 3,
			tr("Move the plate north (negative: south) by this many degrees of arc, at its centre. Up and Down change it by a step."));
	d_east_spinbox = create_spinbox(d_edit_widget, 180, 3,
			tr("Move the plate east (negative: west) by this many degrees of arc, at its centre. Up and Down change it by a step."));
	d_turn_spinbox = create_spinbox(d_edit_widget, 180, 3,
			tr("Turn the plate clockwise (negative: anticlockwise) about its centre. Up and Down change it by a step."));
	add_field(tr("North"), d_north_spinbox, 0);
	add_field(tr("East"), d_east_spinbox, 1);
	add_field(tr("Clockwise"), d_turn_spinbox, 2);
	row += 2;

	{
		QHBoxLayout *step_row = new QHBoxLayout();
		step_row->addWidget(new QLabel(tr("Step (Up / Down)"), d_edit_widget));
		d_step_combobox = new QComboBox(d_edit_widget);
		for (const double step : { 0.05, 0.1, 0.25, 0.5, 1.0, 2.0, 5.0 })
		{
			d_step_combobox->addItem(format_number(step, 2) + QString::fromUtf8("\302\260"), step);
		}
		const int step_index = d_step_combobox->findData(QSettings().value(STEP_SETTINGS_KEY, 0.5).toDouble());
		d_step_combobox->setCurrentIndex(step_index >= 0 ? step_index : 3);
		step_row->addWidget(d_step_combobox);
		step_row->addStretch(1);
		grid->addLayout(step_row, row++, 0, 1, 3);
	}

	d_pole_caption = create_text();
	grid->addWidget(d_pole_caption, row++, 0, 1, 3);
	const QString pole_names[3] = { tr("Latitude"), tr("Longitude"), tr("Angle") };
	const double pole_limits[3] = { 90, 360, 360 };
	for (int v = 0; v < 3; ++v)
	{
		d_pole_spinboxes[v] = create_spinbox(d_edit_widget, pole_limits[v], 4,
				tr("The total reconstruction pole at this age, as in the rotation file."));
		add_field(pole_names[v], d_pole_spinboxes[v], v);
	}
	row += 2;

	d_scope_combobox = new QComboBox(d_edit_widget);
	d_scope_combobox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	d_scope_combobox->addItem(tr("Change the pole at this age only"));
	d_scope_combobox->addItem(tr("Change this and all older poles"));
	d_scope_combobox->setToolTip(tr(
			"This age only: the plate is back where it was at the next younger and the next older pole.\n"
			"This and all older: the whole older path of the plate gets the same change."));
	grid->addWidget(d_scope_combobox, row++, 0, 1, 3);
	outer->addWidget(d_edit_widget);

	d_effect_label = create_text();
	outer->addWidget(d_effect_label);

	{
		QHBoxLayout *button_row = new QHBoxLayout();
		d_keep_button = new QPushButton(tr("Keep"), container);
		d_keep_button->setToolTip(tr("Keep the change as an unsaved edit of the rotation file (Cmd+Return)."));
		d_cancel_button = new QPushButton(tr("Cancel"), container);
		d_cancel_button->setToolTip(tr("Put the plate back (Escape)."));
		d_undo_button = new QPushButton(tr("Undo Last"), container);
		button_row->addWidget(d_keep_button);
		button_row->addWidget(d_cancel_button);
		button_row->addStretch(1);
		button_row->addWidget(d_undo_button);
		outer->addLayout(button_row);
	}
	outer->addStretch(1);

	setWidget(wrap_in_scroll_area(container, this));

	const auto start_from_ui = [this]()
			{
				QString error;
				if (!d_adjustment && !start(static_cast<GPlatesModel::integer_plate_id_type>(d_plate_spinbox->value()), error))
				{
					d_status_label->setText(QString("<span style=\"color:#d04020\">%1</span>").arg(error.toHtmlEscaped()));
				}
				else
				{
					d_north_spinbox->setFocus();
					d_north_spinbox->selectAll();
				}
			};
	QObject::connect(d_start_button, &QPushButton::clicked, this, start_from_ui);
	QObject::connect(d_check_boundaries_checkbox, &QCheckBox::toggled, this,
			[](bool checked) { QSettings().setValue(CHECK_BOUNDARIES_SETTINGS_KEY, checked); });

	const auto update_step = [this]()
			{
				const double step = d_step_combobox->currentData().toDouble();
				for (QDoubleSpinBox *spinbox : { d_north_spinbox, d_east_spinbox, d_turn_spinbox,
						d_pole_spinboxes[0], d_pole_spinboxes[1], d_pole_spinboxes[2] })
				{
					spinbox->setSingleStep(step);
				}
			};
	update_step();
	QObject::connect(d_step_combobox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
			[this, update_step]()
			{
				update_step();
				QSettings().setValue(STEP_SETTINGS_KEY, d_step_combobox->currentData());
			});

	for (QDoubleSpinBox *spinbox : { d_north_spinbox, d_east_spinbox, d_turn_spinbox })
	{
		QObject::connect(spinbox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
				[this]() { handle_move_edited(); });
	}
	for (QDoubleSpinBox *spinbox : d_pole_spinboxes)
	{
		QObject::connect(spinbox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
				[this]() { handle_pole_edited(); });
	}
	QObject::connect(d_scope_combobox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
			[this]() { if (d_adjustment) { d_apply_timer->start(); } });

	QObject::connect(d_keep_button, &QPushButton::clicked, this, [this]() { keep(); });
	QObject::connect(d_cancel_button, &QPushButton::clicked, this, [this]() { cancel(); });
	QObject::connect(d_undo_button, &QPushButton::clicked, this,
			[this]()
			{
				QString error;
				if (!undo_last(error))
				{
					d_main_window.status_message(error);
				}
			});
	for (QLabel *label : { d_status_label, d_effect_label })
	{
		QObject::connect(label, &QLabel::linkActivated, this,
				[this](const QString &link) { go_to_time(link.toDouble()); });
	}

	// While the keyboard is in this panel.
	const auto add_shortcut = [&](const QKeySequence &key, const std::function<void ()> &function)
			{
				QShortcut *shortcut = new QShortcut(key, container);
				shortcut->setContext(Qt::WidgetWithChildrenShortcut);
				QObject::connect(shortcut, &QShortcut::activated, this, function);
			};
	add_shortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), [this]() { keep(); });
	add_shortcut(QKeySequence(Qt::Key_Escape), [this]() { cancel(); });
	add_shortcut(QKeySequence(Qt::Key_Return), [this, start_from_ui]()
			{
				if (!d_adjustment && d_plate_spinbox->hasFocus())
				{
					d_plate_spinbox->interpretText();
					start_from_ui();
				}
			});
}


void
GPlatesQtWidgets::RotationAdjustDock::adjust_selected_plate()
{
	show();
	raise();
	if (d_adjustment)
	{
		d_north_spinbox->setFocus();
		return;
	}
	const boost::optional<GPlatesModel::integer_plate_id_type> plate_id =
			GPlatesGui::RotationNavigation::get_reconstruction_plate_id(
					d_main_window.get_view_state().get_feature_focus().focused_feature());
	if (!plate_id)
	{
		d_plate_spinbox->setFocus();
		d_plate_spinbox->selectAll();
		return;
	}
	d_plate_spinbox->setValue(static_cast<int>(plate_id.get()));
	d_start_button->click();
}


GPlatesMaths::PointOnSphere
GPlatesQtWidgets::RotationAdjustDock::find_plate_centre(
		GPlatesModel::integer_plate_id_type plate_id) const
{
	std::vector<GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_type> geometries;
	std::vector<GPlatesAppLogic::ReconstructHandle::type> reconstruct_handles;
	GPlatesAppLogic::LayerProxyUtils::get_reconstructed_feature_geometries(
			geometries,
			reconstruct_handles,
			d_main_window.get_application_state().get_current_reconstruction());

	// Polygons by their area, else the points of anything else.
	GPlatesMaths::Vector3D polygon_sum(0, 0, 0);
	GPlatesMaths::Vector3D point_sum(0, 0, 0);
	for (const GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_type &geometry : geometries)
	{
		if (!geometry->reconstruction_plate_id() || geometry->reconstruction_plate_id().get() != plate_id)
		{
			continue;
		}
		const GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type shape = geometry->reconstructed_geometry();
		if (const GPlatesMaths::PolygonOnSphere *polygon =
				dynamic_cast<const GPlatesMaths::PolygonOnSphere *>(shape.get()))
		{
			polygon_sum = polygon_sum + polygon->get_area() * GPlatesMaths::Vector3D(polygon->get_interior_centroid());
		}
		else if (const GPlatesMaths::PolylineOnSphere *polyline =
				dynamic_cast<const GPlatesMaths::PolylineOnSphere *>(shape.get()))
		{
			point_sum = point_sum + GPlatesMaths::Vector3D(polyline->get_centroid());
		}
		else if (const GPlatesMaths::PointGeometryOnSphere *point =
				dynamic_cast<const GPlatesMaths::PointGeometryOnSphere *>(shape.get()))
		{
			point_sum = point_sum + GPlatesMaths::Vector3D(point->position().position_vector());
		}
	}
	for (const GPlatesMaths::Vector3D &sum : { polygon_sum, point_sum })
	{
		if (sum.magnitude().dval() > 1e-6)
		{
			return GPlatesMaths::PointOnSphere(sum.get_normalisation());
		}
	}

	// Nothing of the plate is drawn: any point will do.
	return GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(0, 0));
}


bool
GPlatesQtWidgets::RotationAdjustDock::start(
		GPlatesModel::integer_plate_id_type plate_id,
		QString &error)
{
	if (d_adjustment)
	{
		error = tr("Plate %1 is being adjusted: keep or cancel that first.").arg(d_adjustment->get_plate_id());
		return false;
	}

	GPlatesAppLogic::ApplicationState &application_state = d_main_window.get_application_state();
	const std::shared_ptr<RotationAdjustment> adjustment = RotationAdjustment::create(
			application_state, plate_id, application_state.get_current_reconstruction_time(), error);
	if (!adjustment)
	{
		return false;
	}

	// The model before the change. A baseline that the user chose stays.
	BaselineActions *baseline_actions = d_main_window.findChild<BaselineActions *>();
	if (baseline_actions && d_check_boundaries_checkbox->isChecked())
	{
		const std::shared_ptr<GPlatesAppLogic::BaselineModel> baseline = baseline_actions->get_provider().get_baseline();
		if (!baseline || baseline == d_own_baseline.lock())
		{
			QStringList warnings;
			QString baseline_error;
			QApplication::setOverrideCursor(Qt::WaitCursor);
			const bool ok = baseline_actions->use_model_as_it_is_now(warnings, baseline_error);
			QApplication::restoreOverrideCursor();
			if (ok)
			{
				d_own_baseline = baseline_actions->get_provider().get_baseline();
			}
			else
			{
				// Rotations without topologies, for example: nothing to check.
				qDebug() << "Adjust Rotation: no boundary checks:" << baseline_error;
			}
		}
	}

	d_adjustment = adjustment;
	d_centre = find_plate_centre(plate_id);
	d_plate_spinbox->setValue(static_cast<int>(plate_id));
	{
		const QSignalBlocker blocker(d_scope_combobox);
		d_scope_combobox->setCurrentIndex(0);
	}

	d_misfits_before.clear();
	if (GPlatesGui::PoleFitModel *pole_fit_model = d_main_window.findChild<GPlatesGui::PoleFitModel *>())
	{
		pole_fit_model->update();
		for (const GPlatesGui::PoleFitModel::Row &pole_row : pole_fit_model->get_rows())
		{
			if (pole_row.fit.fitted)
			{
				d_misfits_before[pole_row.pole.feature_id] = pole_row.fit.misfit;
			}
		}
	}

	set_rotation(Rotation::create_identity_rotation());
	update_enabled();
	update_texts();
	return true;
}


GPlatesAppLogic::RotationAdjustment::Scope
GPlatesQtWidgets::RotationAdjustDock::get_scope() const
{
	return d_scope_combobox->currentIndex() == 1
			? RotationAdjustment::THIS_AGE_AND_OLDER
			: RotationAdjustment::THIS_AGE;
}


void
GPlatesQtWidgets::RotationAdjustDock::set_rotation(
		const GPlatesMaths::Rotation &rotation)
{
	d_rotation = rotation;
	d_move = PlateMove::create(rotation, d_centre);
	get_pole_values(d_adjustment->get_adjusted_pole(rotation), d_pole);
	update_fields();
	d_check_timer->stop();
	d_apply_timer->start();
}


void
GPlatesQtWidgets::RotationAdjustDock::handle_move_edited()
{
	if (!d_adjustment || d_updating_fields)
	{
		return;
	}
	// Only the edited one: the others may have more decimals than their boxes show.
	double *const values[3] = { &d_move.north, &d_move.east, &d_move.turn };
	QDoubleSpinBox *const spinboxes[3] = { d_north_spinbox, d_east_spinbox, d_turn_spinbox };
	for (int v = 0; v < 3; ++v)
	{
		if (spinboxes[v] == sender())
		{
			*values[v] = spinboxes[v]->value();
		}
	}
	const PlateMove move = d_move;
	set_rotation(move.get_rotation(d_centre));
}


void
GPlatesQtWidgets::RotationAdjustDock::handle_pole_edited()
{
	if (!d_adjustment || d_updating_fields)
	{
		return;
	}
	for (int v = 0; v < 3; ++v)
	{
		if (d_pole_spinboxes[v] == sender())
		{
			d_pole[v] = d_pole_spinboxes[v]->value();
		}
	}
	const double typed_pole[3] = { d_pole[0], d_pole[1], d_pole[2] };
	set_rotation(d_adjustment->get_rotation_for_pole(
			GPlatesMaths::FiniteRotation::create(
					GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(typed_pole[0], typed_pole[1])),
					GPlatesMaths::convert_deg_to_rad(typed_pole[2]))));
	// As typed, not the same pole written in another way.
	std::copy(typed_pole, typed_pole + 3, d_pole);
	update_fields();
}


void
GPlatesQtWidgets::RotationAdjustDock::update_fields()
{
	d_updating_fields = true;
	const double values[6] = { d_move.north, d_move.east, d_move.turn, d_pole[0], d_pole[1], d_pole[2] };
	QDoubleSpinBox *const spinboxes[6] = { d_north_spinbox, d_east_spinbox, d_turn_spinbox,
			d_pole_spinboxes[0], d_pole_spinboxes[1], d_pole_spinboxes[2] };
	for (int v = 0; v < 6; ++v)
	{
		// Not the box that is being typed in: that would change its text and move the cursor.
		if (spinboxes[v] != sender())
		{
			spinboxes[v]->setValue(values[v]);
		}
	}
	d_updating_fields = false;
}


void
GPlatesQtWidgets::RotationAdjustDock::apply_now()
{
	d_apply_timer->stop();
	if (!d_adjustment || d_is_saving)
	{
		return;
	}

	GPlatesGui::LoadedFileWatcher &watcher = d_main_window.file_io_feedback().loaded_file_watcher();
	if (!d_adjustment->is_applied())
	{
		if (is_identity(d_rotation))
		{
			update_texts();
			return;
		}
		d_had_edits.clear();
		for (const RotationAdjustment::Sequence &sequence : d_adjustment->get_sequences())
		{
			d_had_edits.push_back(
					sequence.feature_collection.is_valid() && watcher.has_unsaved_edits(sequence.feature_collection));
		}
	}

	if (is_identity(d_rotation))
	{
		if (!take_out())
		{
			return;
		}
	}
	else if (!d_adjustment->apply(d_rotation, get_scope()))
	{
		handle_interference();
		return;
	}

	if (GPlatesGui::PoleFitModel *pole_fit_model = d_main_window.findChild<GPlatesGui::PoleFitModel *>())
	{
		if (!d_misfits_before.empty())
		{
			pole_fit_model->update();
		}
	}

	d_boundary_checks.clear();
	d_times_to_check = get_check_times();
	d_check_timer->start(CHECK_DELAY_MSEC);
	update_texts();
}


bool
GPlatesQtWidgets::RotationAdjustDock::take_out()
{
	if (!d_adjustment->is_applied())
	{
		return true;
	}
	if (!d_adjustment->restore())
	{
		handle_interference();
		return false;
	}
	GPlatesGui::LoadedFileWatcher &watcher = d_main_window.file_io_feedback().loaded_file_watcher();
	const std::vector<RotationAdjustment::Sequence> &sequences = d_adjustment->get_sequences();
	for (std::size_t s = 0; s < sequences.size() && s < d_had_edits.size(); ++s)
	{
		if (!d_had_edits[s])
		{
			watcher.forget_edits(sequences[s].feature_collection);
		}
	}
	return true;
}


void
GPlatesQtWidgets::RotationAdjustDock::cancel()
{
	if (!d_adjustment)
	{
		return;
	}
	const GPlatesModel::integer_plate_id_type plate_id = d_adjustment->get_plate_id();
	if (!take_out())
	{
		return;
	}
	// The comparison was only for this.
	BaselineActions *baseline_actions = d_main_window.findChild<BaselineActions *>();
	const std::shared_ptr<GPlatesAppLogic::BaselineModel> own_baseline = d_own_baseline.lock();
	if (baseline_actions && own_baseline && baseline_actions->get_provider().get_baseline() == own_baseline)
	{
		baseline_actions->clear();
	}
	finish(tr("Plate %1 is where it was.").arg(plate_id));
}


void
GPlatesQtWidgets::RotationAdjustDock::keep()
{
	if (!d_adjustment)
	{
		return;
	}
	d_apply_timer->stop();
	if (is_identity(d_rotation))
	{
		cancel();
		return;
	}
	if (!d_adjustment->is_valid())
	{
		handle_interference();
		return;
	}

	const RotationAdjustment::Scope scope = get_scope();
	KeptChange kept_change;
	kept_change.description = tr("plate %1 at %2 Ma")
			.arg(d_adjustment->get_plate_id()).arg(format_age(d_adjustment->get_time()));
	{
		// Back to the original and then the same edit as from the sequence editor, which also updates the
		// copy of a .rot file's text that the file is saved from. One reconstruction.
		GPlatesModel::NotificationGuard model_notification_guard(
				*d_main_window.get_application_state().get_model_interface().access_model());
		d_adjustment->restore();
		for (const RotationAdjustment::Sequence &sequence : d_adjustment->get_sequences())
		{
			if (RotationAdjustment::is_changed(sequence, scope))
			{
				set_sequence(
						d_main_window,
						sequence.feature,
						d_adjustment->create_adjusted_property(sequence, d_rotation, scope));
				kept_change.sequences.push_back(KeptChange::Sequence{
						sequence.feature, sequence.original_property, sequence.feature->revision_id() });
			}
		}
	}
	for (KeptChange::Sequence &sequence : kept_change.sequences)
	{
		sequence.revision_id = sequence.feature->revision_id();
		d_main_window.dialogs().total_reconstruction_sequences_dialog().update_edited_feature(sequence.feature);
	}
	d_kept_change = kept_change;
	d_undo_button->setToolTip(tr("Undo the change to %1.").arg(kept_change.description));

	finish(tr("Changed %1. Save the rotation file to keep it for good.").arg(kept_change.description));
}


bool
GPlatesQtWidgets::RotationAdjustDock::undo_last(
		QString &error)
{
	if (d_adjustment || !d_kept_change)
	{
		error = d_adjustment
				? tr("Keep or cancel the change that is being tried out first.")
				: tr("Nothing to undo.");
		return false;
	}
	const KeptChange kept_change = d_kept_change.get();
	d_kept_change = boost::none;
	update_enabled();
	for (const KeptChange::Sequence &sequence : kept_change.sequences)
	{
		if (!sequence.feature.is_valid() || !(sequence.feature->revision_id() == sequence.revision_id))
		{
			error = tr("The rotations of %1 were changed again since, so this cannot be undone.")
					.arg(kept_change.description);
			return false;
		}
	}
	{
		GPlatesModel::NotificationGuard model_notification_guard(
				*d_main_window.get_application_state().get_model_interface().access_model());
		for (const KeptChange::Sequence &sequence : kept_change.sequences)
		{
			set_sequence(d_main_window, sequence.feature, sequence.original_property->clone());
		}
	}
	for (const KeptChange::Sequence &sequence : kept_change.sequences)
	{
		d_main_window.dialogs().total_reconstruction_sequences_dialog().update_edited_feature(sequence.feature);
	}
	d_status_label->setText(tr("Undid the change to %1.").arg(kept_change.description));
	return true;
}


void
GPlatesQtWidgets::RotationAdjustDock::finish(
		const QString &message)
{
	d_adjustment.reset();
	d_apply_timer->stop();
	d_check_timer->stop();
	d_is_saving = false;
	d_times_to_check.clear();
	d_boundary_checks.clear();
	d_rotation = Rotation::create_identity_rotation();
	d_move = PlateMove();
	d_pole[0] = d_pole[1] = d_pole[2] = 0;
	update_fields();
	update_enabled();
	update_texts();
	d_status_label->setText(message);
}


void
GPlatesQtWidgets::RotationAdjustDock::handle_interference()
{
	if (d_adjustment && !d_adjustment->is_valid())
	{
		finish(tr("The rotations of plate %1 were changed or unloaded elsewhere, so this change was dropped.")
				.arg(d_adjustment->get_plate_id()));
	}
}


void
GPlatesQtWidgets::RotationAdjustDock::handle_anchor_changed()
{
	if (!d_adjustment || d_adjustment->get_anchor_plate_id() ==
			d_main_window.get_application_state().get_current_anchored_plate_id())
	{
		return;
	}

	// The same total pole, seen from the new anchor plate.
	const GPlatesMaths::FiniteRotation pole = d_adjustment->get_adjusted_pole(d_rotation);
	const GPlatesModel::integer_plate_id_type fixed_plate_id = d_adjustment->get_sequences().front().fixed_plate_id;
	if (!take_out())
	{
		return;
	}
	QString error;
	const std::shared_ptr<RotationAdjustment> adjustment = RotationAdjustment::create(
			d_main_window.get_application_state(), d_adjustment->get_plate_id(), d_adjustment->get_time(), error);
	if (!adjustment || adjustment->get_sequences().front().fixed_plate_id != fixed_plate_id)
	{
		finish(tr("The change was dropped because of the new anchor plate. %1").arg(error));
		return;
	}
	d_adjustment = adjustment;
	d_misfits_before.clear();  // they are of the other anchor plate
	set_rotation(d_adjustment->get_rotation_for_pole(pole));
}


std::vector<double>
GPlatesQtWidgets::RotationAdjustDock::get_check_times() const
{
	std::vector<double> times;
	const BaselineActions *baseline_actions = d_main_window.findChild<BaselineActions *>();
	if (!baseline_actions ||
		!const_cast<BaselineActions *>(baseline_actions)->get_provider().get_baseline() ||
		!d_adjustment->is_applied())
	{
		return times;
	}

	// The ends are left out: there the plate is where it was.
	const RotationAdjustment::Scope scope = get_scope();
	const bool and_older = (scope == RotationAdjustment::THIS_AGE_AND_OLDER);
	const unsigned int num_times = and_older ? NUM_CHECK_TIMES_AND_OLDER : NUM_CHECK_TIMES;
	const double younger_time = d_adjustment->get_younger_time();
	const double older_time = d_adjustment->get_older_time(scope);
	const double time = d_adjustment->get_time();
	for (unsigned int t = 1; t <= num_times; ++t)
	{
		const double check_time =
				std::round((younger_time + (older_time - younger_time) * t / (num_times + 1)) * 100) / 100;
		if (std::fabs(check_time - time) > 0.05 && check_time > younger_time && check_time < older_time)
		{
			times.push_back(check_time);
		}
	}
	std::sort(times.begin(), times.end(),
			[time](double time1, double time2) { return std::fabs(time1 - time) < std::fabs(time2 - time); });
	times.insert(times.begin(), time);
	return times;
}


bool
GPlatesQtWidgets::RotationAdjustDock::check_next_time()
{
	BaselineActions *baseline_actions = d_main_window.findChild<BaselineActions *>();
	if (!d_adjustment || d_times_to_check.empty() || !baseline_actions)
	{
		return false;
	}
	const double time = d_times_to_check.front();
	d_times_to_check.erase(d_times_to_check.begin());

	const std::shared_ptr<const GPlatesAppLogic::BaselineComparisonProvider::Comparison> comparison =
			baseline_actions->get_provider().compare(d_main_window.get_application_state(), time);
	if (!comparison)
	{
		// The user stopped comparing.
		d_times_to_check.clear();
		update_texts();
		return false;
	}
	d_boundary_checks[time] = BoundaryCheck{
			comparison->num_new_problems, comparison->num_fixed_problems, comparison->changed_area_km2 };
	update_texts();
	return !d_times_to_check.empty();
}


void
GPlatesQtWidgets::RotationAdjustDock::summarise_pole_fit(
		PoleFitSummary &before,
		PoleFitSummary &now) const
{
	const GPlatesGui::PoleFitModel *pole_fit_model = d_main_window.findChild<GPlatesGui::PoleFitModel *>();
	if (!pole_fit_model || !d_adjustment)
	{
		return;
	}
	for (const GPlatesGui::PoleFitModel::Row &pole_row : pole_fit_model->get_rows())
	{
		const std::map<QString, double>::const_iterator before_iter =
				d_misfits_before.find(pole_row.pole.feature_id);
		if (!pole_row.fit.fitted || before_iter == d_misfits_before.end() || !pole_row.pole.age)
		{
			continue;
		}
		// Poles of the plate at the ages that change, and those of plates that it carries.
		const double age = pole_row.pole.age.get();
		if (age <= d_adjustment->get_younger_time() ||
			age > d_adjustment->get_older_time(get_scope()) ||
			(pole_row.pole.plate_id != d_adjustment->get_plate_id() &&
				std::fabs(pole_row.fit.misfit - before_iter->second) < 1e-6))
		{
			continue;
		}
		const double a95 = pole_row.pole.a95 ? pole_row.pole.a95.get() : 0;
		++before.num_poles;
		++now.num_poles;
		before.num_within_a95 += (before_iter->second <= a95);
		now.num_within_a95 += (pole_row.fit.misfit <= a95);
		before.mean_misfit += before_iter->second;
		now.mean_misfit += pole_row.fit.misfit;
	}
	if (now.num_poles)
	{
		before.mean_misfit /= before.num_poles;
		now.mean_misfit /= now.num_poles;
	}
}


QString
GPlatesQtWidgets::RotationAdjustDock::get_baseline_name() const
{
	BaselineActions *baseline_actions = d_main_window.findChild<BaselineActions *>();
	const std::shared_ptr<GPlatesAppLogic::BaselineModel> baseline =
			baseline_actions ? baseline_actions->get_provider().get_baseline() : nullptr;
	return !baseline ? QString() :
			(baseline == d_own_baseline.lock()) ? tr("the model before the change") : baseline->get_name();
}


void
GPlatesQtWidgets::RotationAdjustDock::update_enabled()
{
	const bool active = static_cast<bool>(d_adjustment);
	d_plate_spinbox->setEnabled(!active);
	d_start_button->setEnabled(!active);
	d_check_boundaries_checkbox->setEnabled(!active);
	d_edit_widget->setEnabled(active);
	d_keep_button->setEnabled(active);
	d_cancel_button->setEnabled(active);
	d_undo_button->setEnabled(!active && d_kept_change);
}


void
GPlatesQtWidgets::RotationAdjustDock::update_texts()
{
	const QString degrees = QString::fromUtf8("\302\260");
	const QString arrow = QString::fromUtf8(" \342\206\222 ");

	if (!d_adjustment)
	{
		d_status_label->setText(tr("Moves a plate at the current age. Everything follows while you type; "
				"nothing is kept until you say so."));
		d_pole_caption->setText(tr("Total pole"));
		d_effect_label->clear();
		return;
	}

	const double time = d_adjustment->get_time();
	const double current_time = d_main_window.get_application_state().get_current_reconstruction_time();
	QString status = tr("<b>Plate %1 at %2 Ma</b>").arg(d_adjustment->get_plate_id()).arg(format_age(time));
	if (std::fabs(current_time - time) > 1e-6)
	{
		status += tr(" (you are at %1 Ma, <a href=\"%2\">go back</a>)")
				.arg(format_age(current_time)).arg(QString::number(time, 'g', 15));
	}
	if (!d_adjustment->has_pole_at_time())
	{
		status += tr("<br>There is no pole at this age, so one is added.");
	}
	d_status_label->setText(status);

	QStringList fixed_plates;
	for (const RotationAdjustment::Sequence &sequence : d_adjustment->get_sequences())
	{
		if (!sequence.only_older)
		{
			fixed_plates << QString::number(sequence.fixed_plate_id);
		}
	}
	d_pole_caption->setText(fixed_plates.size() > 1
			? tr("Total pole relative to plate %1 (the sequence relative to %2 follows)")
					.arg(fixed_plates.front(), QStringList(fixed_plates.mid(1)).join(", "))
			: tr("Total pole relative to plate %1").arg(fixed_plates.front()));

	QStringList effects;

	// How fast the plate now moves to and from the new position.
	const RotationAdjustment::Scope scope = get_scope();
	const RotationAdjustment::Rates rates_before =
			d_adjustment->get_rates(Rotation::create_identity_rotation(), scope);
	const RotationAdjustment::Rates rates = d_adjustment->get_rates(d_rotation, scope);
	QStringList rate_texts;
	const auto add_rate = [&](
			const boost::optional<double> &before, const boost::optional<double> &now, const QString &range)
			{
				if (!before || !now)
				{
					return;
				}
				QString text = tr("%1 Ma: %2").arg(range, format_number(before.get(), 2));
				if (std::fabs(before.get() - now.get()) > 0.005)
				{
					const QString now_text = format_number(now.get(), 2);
					text += arrow + (now.get() > GPlatesAppLogic::StageRotationRates::SPIKE_THRESHOLD_DEG_PER_MYR
							? QString("<span style=\"color:#d04020\"><b>%1</b></span>").arg(now_text) : now_text);
				}
				rate_texts << text;
			};
	const QString dash = QString::fromUtf8("\342\200\223");
	add_rate(rates_before.younger, rates.younger,
			format_age(d_adjustment->get_younger_time()) + dash + format_age(time));
	add_rate(rates_before.older, rates.older,
			format_age(time) + dash + format_age(d_adjustment->get_older_time(RotationAdjustment::THIS_AGE)));
	if (!rate_texts.isEmpty())
	{
		effects << tr("<b>Rate</b> (%1/Myr) %2").arg(degrees, rate_texts.join("; "));
	}

	PoleFitSummary poles_before, poles;
	summarise_pole_fit(poles_before, poles);
	if (poles.num_poles)
	{
		const auto change = [&](const QString &before, const QString &now)
				{
					return before == now ? before : before + arrow + now;
				};
		effects << tr("<b>Paleomagnetic poles</b> %1 moved; within A95: %2; mean misfit: %3")
				.arg(poles.num_poles)
				.arg(change(QString::number(poles_before.num_within_a95), QString::number(poles.num_within_a95)))
				.arg(change(
						format_number(poles_before.mean_misfit, 1) + degrees,
						format_number(poles.mean_misfit, 1) + degrees));
	}

	const QString baseline_name = get_baseline_name();
	if (!baseline_name.isEmpty() && d_adjustment->is_applied())
	{
		QStringList new_problems, fixed_problems;
		for (QMap<double, BoundaryCheck>::const_iterator iter = d_boundary_checks.constBegin();
			iter != d_boundary_checks.constEnd();
			++iter)
		{
			const auto add = [&](QStringList &texts, unsigned int count)
					{
						if (count)
						{
							texts << QString("<a href=\"%1\">%2</a> (%3)")
									.arg(QString::number(iter.key(), 'g', 15), format_age(iter.key())).arg(count);
						}
					};
			add(new_problems, iter->num_new_problems);
			add(fixed_problems, iter->num_fixed_problems);
		}
		const int num_checked = static_cast<int>(d_boundary_checks.size());
		const int num_times = num_checked + static_cast<int>(d_times_to_check.size());
		QString text = tr("<b>Boundaries</b> compared with %1, ").arg(baseline_name.toHtmlEscaped());
		text += (num_checked < num_times)
				? tr("%1 of %2 ages so far").arg(num_checked).arg(num_times)
				: tr("%1 ages, %2%3%4 Ma").arg(num_times)
						.arg(format_age(d_boundary_checks.isEmpty() ? time : d_boundary_checks.firstKey()))
						.arg(dash)
						.arg(format_age(d_boundary_checks.isEmpty() ? time : d_boundary_checks.lastKey()));
		if (num_checked)
		{
			text += "<br>" + (new_problems.isEmpty()
					? tr("No new problems")
					: tr("New problems at Ma: %1").arg(new_problems.join(", ")));
			if (!fixed_problems.isEmpty())
			{
				text += "<br>" + tr("Fixed at Ma: %1").arg(fixed_problems.join(", "));
			}
		}
		effects << text;
	}

	d_effect_label->setText(effects.join("<br><br>"));
}


void
GPlatesQtWidgets::RotationAdjustDock::go_to_time(
		const double &time)
{
	d_main_window.get_view_state().get_animation_controller().set_view_time(time);
}


void
GPlatesQtWidgets::RotationAdjustDock::handle_agent_command(
		const QJsonObject &command,
		QJsonObject &result)
{
	const QString action = command.value("action").toString("state");
	const auto fail = [&result](const QString &error)
			{
				result["ok"] = false;
				result["error"] = error;
			};

	if (action != "state")
	{
		AgentPresence *presence = d_main_window.findChild<AgentPresence *>();
		if (presence && !presence->check_agent_has_control(result))
		{
			return;
		}
	}
	if (command.value("show").toBool())
	{
		show();
		raise();
	}

	QString error;
	if (action == "start")
	{
		if (!command.value("plate_id").isDouble())
		{
			fail("\"plate_id\" is needed.");
			return;
		}
		if (command.value("time").isDouble() && !d_adjustment)
		{
			go_to_time(command.value("time").toDouble());
		}
		if (command.contains("check_boundaries"))
		{
			const QSignalBlocker blocker(d_check_boundaries_checkbox);  // do not change the user's setting
			d_check_boundaries_checkbox->setChecked(command.value("check_boundaries").toBool());
		}
		if (!start(static_cast<GPlatesModel::integer_plate_id_type>(command.value("plate_id").toInt()), error))
		{
			fail(error);
			return;
		}
	}
	else if (action == "undo")
	{
		if (!undo_last(error))
		{
			fail(error);
			return;
		}
	}
	else if (action != "state" && action != "set" && action != "keep" && action != "cancel")
	{
		fail("Unknown action (start, set, state, keep, cancel, undo).");
		return;
	}
	else if (action != "state" && !d_adjustment)
	{
		fail("No plate is being adjusted (use start).");
		return;
	}

	if (d_adjustment && (action == "start" || action == "set"))
	{
		if (command.contains("scope"))
		{
			const QString scope = command.value("scope").toString();
			if (scope != "this_age" && scope != "this_age_and_older")
			{
				fail("\"scope\" is this_age or this_age_and_older.");
				return;
			}
			d_scope_combobox->setCurrentIndex(scope == "this_age_and_older" ? 1 : 0);
		}
		// Through the boxes, as if typed.
		if (command.contains("north") || command.contains("east") || command.contains("clockwise"))
		{
			d_north_spinbox->setValue(command.value("north").toDouble(d_move.north));
			d_east_spinbox->setValue(command.value("east").toDouble(d_move.east));
			d_turn_spinbox->setValue(command.value("clockwise").toDouble(d_move.turn));
		}
		else if (command.value("pole").isObject())
		{
			const QJsonObject pole = command.value("pole").toObject();
			const char *const names[3] = { "lat", "lon", "angle" };
			for (int v = 0; v < 3; ++v)
			{
				if (pole.value(names[v]).isDouble())
				{
					d_pole_spinboxes[v]->setValue(pole.value(names[v]).toDouble());
				}
			}
		}
		apply_now();
		d_check_timer->stop();
		while (check_next_time())
		{  }
	}
	else if (action == "keep")
	{
		keep();
	}
	else if (action == "cancel")
	{
		cancel();
	}

	result["ok"] = true;
	result["active"] = static_cast<bool>(d_adjustment);
	result["can_undo"] = static_cast<bool>(d_kept_change);
	if (!d_adjustment)
	{
		result["message"] = d_status_label->text();
		return;
	}
	const RotationAdjustment::Scope scope = get_scope();
	result["plate_id"] = static_cast<int>(d_adjustment->get_plate_id());
	result["time"] = d_adjustment->get_time();
	result["north"] = d_move.north;
	result["east"] = d_move.east;
	result["clockwise"] = d_move.turn;
	result["scope"] = (scope == RotationAdjustment::THIS_AGE_AND_OLDER) ? "this_age_and_older" : "this_age";
	const GPlatesMaths::LatLonPoint centre = GPlatesMaths::make_lat_lon_point(d_centre);
	result["centre"] = QJsonObject{ { "lat", centre.latitude() }, { "lon", centre.longitude() } };
	result["pole"] = QJsonObject{ { "lat", d_pole[0] }, { "lon", d_pole[1] }, { "angle", d_pole[2] } };
	result["adds_pole"] = !d_adjustment->has_pole_at_time();
	result["affects"] = QJsonArray{ d_adjustment->get_younger_time(), d_adjustment->get_older_time(scope) };
	QJsonArray sequences;
	for (const RotationAdjustment::Sequence &sequence : d_adjustment->get_sequences())
	{
		if (RotationAdjustment::is_changed(sequence, scope))
		{
			sequences.append(QJsonObject{
					{ "fixed_plate_id", static_cast<int>(sequence.fixed_plate_id) },
					{ "begin", sequence.begin_time },
					{ "end", sequence.end_time } });
		}
	}
	result["sequences"] = sequences;

	const auto rates_to_json = [](const RotationAdjustment::Rates &rates)
			{
				QJsonObject json;
				json["younger"] = rates.younger ? QJsonValue(rates.younger.get()) : QJsonValue();
				json["older"] = rates.older ? QJsonValue(rates.older.get()) : QJsonValue();
				return json;
			};
	result["rates_before"] = rates_to_json(d_adjustment->get_rates(Rotation::create_identity_rotation(), scope));
	result["rates"] = rates_to_json(d_adjustment->get_rates(d_rotation, scope));

	PoleFitSummary poles_before, poles;
	summarise_pole_fit(poles_before, poles);
	const auto poles_to_json = [](const PoleFitSummary &summary)
			{
				return QJsonObject{
						{ "count", static_cast<int>(summary.num_poles) },
						{ "within_a95", static_cast<int>(summary.num_within_a95) },
						{ "mean_misfit", summary.mean_misfit } };
			};
	result["poles_before"] = poles_to_json(poles_before);
	result["poles"] = poles_to_json(poles);

	result["compared_with"] = get_baseline_name();
	QJsonArray checks;
	for (QMap<double, BoundaryCheck>::const_iterator iter = d_boundary_checks.constBegin();
		iter != d_boundary_checks.constEnd();
		++iter)
	{
		checks.append(QJsonObject{
				{ "time", iter.key() },
				{ "new_problems", static_cast<int>(iter->num_new_problems) },
				{ "fixed_problems", static_cast<int>(iter->num_fixed_problems) },
				{ "changed_area_km2", iter->changed_area_km2 } });
	}
	result["boundaries"] = checks;
}
