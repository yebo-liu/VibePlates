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

#include <cmath>
#include <set>
#include <sstream>
#include <string>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QStringList>
#include <QVBoxLayout>

#include "TpwLayerOptionsWidget.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/Layer.h"
#include "app-logic/TpwLayerParams.h"
#include "app-logic/TpwLayerProxy.h"

#include "maths/MathsUtils.h"

#include "presentation/TpwVisualLayerParams.h"
#include "presentation/VisualLayer.h"


GPlatesQtWidgets::LayerOptionsWidget *
GPlatesQtWidgets::TpwLayerOptionsWidget::create(
		GPlatesAppLogic::ApplicationState &application_state,
		GPlatesPresentation::ViewState &view_state,
		ViewportWindow *viewport_window,
		QWidget *parent_)
{
	return new TpwLayerOptionsWidget(application_state, view_state, viewport_window, parent_);
}


GPlatesQtWidgets::TpwLayerOptionsWidget::TpwLayerOptionsWidget(
		GPlatesAppLogic::ApplicationState &application_state,
		GPlatesPresentation::ViewState &view_state,
		ViewportWindow *viewport_window,
		QWidget *parent_) :
	LayerOptionsWidget(parent_),
	d_application_state(application_state),
	d_view_state(view_state),
	d_viewport_window(viewport_window),
	d_delta_time_spinbox(new QDoubleSpinBox(this)),
	d_axis_lat_threshold_spinbox(new QDoubleSpinBox(this)),
	d_grid_spacing_spinbox(new QDoubleSpinBox(this)),
	d_plate_id_subset_edit(new QLineEdit(this)),
	d_anchor_override_edit(new QLineEdit(this)),
	d_show_omega_pole_cb(new QCheckBox(tr("Show \xCF\x89-pole"), this)),
	d_show_com_cb(new QCheckBox(tr("Show COM"), this)),
	d_show_tpw_axis_cb(new QCheckBox(tr("Show TPW axis"), this)),
	d_hud_omega_label(new QLabel(this)),
	d_hud_axis_label(new QLabel(this)),
	d_hud_com_label(new QLabel(this)),
	d_hud_decomp_label(new QLabel(this)),
	d_hud_grid_label(new QLabel(this)),
	d_hud_timer(new QTimer(this))
{
	d_delta_time_spinbox->setRange(0.01, 100.0);
	d_delta_time_spinbox->setSingleStep(0.5);
	d_delta_time_spinbox->setDecimals(2);
	d_delta_time_spinbox->setSuffix(tr(" Myr"));

	d_axis_lat_threshold_spinbox->setRange(0.0, 90.0);
	d_axis_lat_threshold_spinbox->setSingleStep(1.0);
	d_axis_lat_threshold_spinbox->setDecimals(1);
	d_axis_lat_threshold_spinbox->setSuffix(tr(" \xC2\xB0"));

	d_grid_spacing_spinbox->setRange(0.25, 10.0);
	d_grid_spacing_spinbox->setSingleStep(0.25);
	d_grid_spacing_spinbox->setDecimals(2);
	d_grid_spacing_spinbox->setSuffix(tr(" \xC2\xB0"));

	d_plate_id_subset_edit->setPlaceholderText(
			tr("comma-separated plate IDs, blank = all"));

	d_anchor_override_edit->setPlaceholderText(
			tr("blank = inherit session anchor"));

	QFormLayout *form = new QFormLayout();
	form->addRow(tr("Time step:"), d_delta_time_spinbox);
	form->addRow(tr("Axis lat threshold:"), d_axis_lat_threshold_spinbox);
	form->addRow(tr("Grid spacing:"), d_grid_spacing_spinbox);
	form->addRow(tr("Plate IDs:"), d_plate_id_subset_edit);
	form->addRow(tr("Anchor override:"), d_anchor_override_edit);

	QHBoxLayout *toggles = new QHBoxLayout();
	toggles->addWidget(d_show_omega_pole_cb);
	toggles->addWidget(d_show_com_cb);
	toggles->addWidget(d_show_tpw_axis_cb);
	toggles->addStretch();

	QFormLayout *hud_form = new QFormLayout();
	hud_form->addRow(tr("|\xCF\x89|:"), d_hud_omega_label);
	hud_form->addRow(tr("axis (lat,lon):"), d_hud_axis_label);
	hud_form->addRow(tr("COM (lat,lon):"), d_hud_com_label);
	hud_form->addRow(tr("S(spin, COM, \xE2\x8A\xA5):"), d_hud_decomp_label);
	hud_form->addRow(tr("grid:"), d_hud_grid_label);

	QGroupBox *hud_group = new QGroupBox(tr("Current frame"), this);
	hud_group->setLayout(hud_form);

	QVBoxLayout *root = new QVBoxLayout(this);
	root->addLayout(form);
	root->addLayout(toggles);
	root->addWidget(hud_group);
	root->addStretch();

	QObject::connect(
			d_delta_time_spinbox, SIGNAL(valueChanged(double)),
			this, SLOT(handle_delta_time_changed(double)));
	QObject::connect(
			d_axis_lat_threshold_spinbox, SIGNAL(valueChanged(double)),
			this, SLOT(handle_axis_lat_threshold_changed(double)));
	QObject::connect(
			d_grid_spacing_spinbox, SIGNAL(valueChanged(double)),
			this, SLOT(handle_grid_spacing_changed(double)));
	QObject::connect(
			d_plate_id_subset_edit, SIGNAL(editingFinished()),
			this, SLOT(handle_plate_id_subset_edited()));
	QObject::connect(
			d_anchor_override_edit, SIGNAL(editingFinished()),
			this, SLOT(handle_anchor_override_changed()));
	QObject::connect(
			d_show_omega_pole_cb, SIGNAL(toggled(bool)),
			this, SLOT(handle_show_omega_pole_toggled(bool)));
	QObject::connect(
			d_show_com_cb, SIGNAL(toggled(bool)),
			this, SLOT(handle_show_com_toggled(bool)));
	QObject::connect(
			d_show_tpw_axis_cb, SIGNAL(toggled(bool)),
			this, SLOT(handle_show_tpw_axis_toggled(bool)));

	// Poll the layer-proxy result every 250 ms; that's fine for a HUD and
	// avoids coupling the widget to the render lifecycle.
	d_hud_timer->setInterval(250);
	QObject::connect(
			d_hud_timer, SIGNAL(timeout()),
			this, SLOT(handle_hud_refresh()));
	d_hud_timer->start();
}


const QString &
GPlatesQtWidgets::TpwLayerOptionsWidget::get_title()
{
	static const QString TITLE = tr("True Polar Wander options");
	return TITLE;
}


namespace
{
	QString
	render_plate_subset(const std::set<GPlatesModel::integer_plate_id_type> &subset)
	{
		QStringList parts;
		for (std::set<GPlatesModel::integer_plate_id_type>::const_iterator it = subset.begin();
				it != subset.end(); ++it)
		{
			parts << QString::number(*it);
		}
		return parts.join(QString::fromLatin1(", "));
	}

	std::set<GPlatesModel::integer_plate_id_type>
	parse_plate_subset(const QString &s)
	{
		std::set<GPlatesModel::integer_plate_id_type> out;
		const QStringList parts = s.split(
				QRegularExpression(QString::fromLatin1("[,\\s]+")),
				Qt::SkipEmptyParts);
		for (int i = 0; i < parts.size(); ++i)
		{
			bool ok = false;
			const unsigned int v = parts[i].toUInt(&ok);
			if (ok)
			{
				out.insert(static_cast<GPlatesModel::integer_plate_id_type>(v));
			}
		}
		return out;
	}

	GPlatesAppLogic::TpwLayerParams *
	get_layer_params(const boost::weak_ptr<GPlatesPresentation::VisualLayer> &weak)
	{
		boost::shared_ptr<GPlatesPresentation::VisualLayer> locked = weak.lock();
		if (!locked) return NULL;
		GPlatesAppLogic::Layer layer = locked->get_reconstruct_graph_layer();
		return dynamic_cast<GPlatesAppLogic::TpwLayerParams *>(layer.get_layer_params().get());
	}

	GPlatesAppLogic::TpwLayerProxy *
	get_layer_proxy(const boost::weak_ptr<GPlatesPresentation::VisualLayer> &weak)
	{
		boost::shared_ptr<GPlatesPresentation::VisualLayer> locked = weak.lock();
		if (!locked) return NULL;
		GPlatesAppLogic::Layer layer = locked->get_reconstruct_graph_layer();
		boost::optional<GPlatesAppLogic::LayerProxy::non_null_ptr_type> output = layer.get_layer_output();
		if (!output) return NULL;
		return dynamic_cast<GPlatesAppLogic::TpwLayerProxy *>(output->get());
	}
}


void
GPlatesQtWidgets::TpwLayerOptionsWidget::set_data(
		const boost::weak_ptr<GPlatesPresentation::VisualLayer> &visual_layer)
{
	d_current_visual_layer = visual_layer;

	GPlatesAppLogic::TpwLayerParams *layer_params = get_layer_params(d_current_visual_layer);
	if (!layer_params)
	{
		return;
	}
	const GPlatesAppLogic::TpwParams &p = layer_params->get_tpw_params();

	// Repopulate controls without re-firing signals (otherwise we'd loop back
	// through mutate_params -> set_tpw_params on every set_data call).
	d_delta_time_spinbox->blockSignals(true);
	d_axis_lat_threshold_spinbox->blockSignals(true);
	d_grid_spacing_spinbox->blockSignals(true);
	d_plate_id_subset_edit->blockSignals(true);
	d_anchor_override_edit->blockSignals(true);
	d_show_omega_pole_cb->blockSignals(true);
	d_show_com_cb->blockSignals(true);
	d_show_tpw_axis_cb->blockSignals(true);

	d_delta_time_spinbox->setValue(p.get_delta_time());
	d_axis_lat_threshold_spinbox->setValue(p.get_axis_lat_threshold_degrees());
	d_grid_spacing_spinbox->setValue(p.get_grid_spacing_degrees());
	d_plate_id_subset_edit->setText(render_plate_subset(p.get_plate_id_subset()));
	d_anchor_override_edit->setText(
			p.get_anchor_plate_id_override()
					? QString::number(*p.get_anchor_plate_id_override())
					: QString());
	d_show_omega_pole_cb->setChecked(p.get_show_omega_pole());
	d_show_com_cb->setChecked(p.get_show_com());
	d_show_tpw_axis_cb->setChecked(p.get_show_tpw_axis());

	d_delta_time_spinbox->blockSignals(false);
	d_axis_lat_threshold_spinbox->blockSignals(false);
	d_grid_spacing_spinbox->blockSignals(false);
	d_plate_id_subset_edit->blockSignals(false);
	d_anchor_override_edit->blockSignals(false);
	d_show_omega_pole_cb->blockSignals(false);
	d_show_com_cb->blockSignals(false);
	d_show_tpw_axis_cb->blockSignals(false);

	refresh_hud();
}


template <typename Mutator>
void
GPlatesQtWidgets::TpwLayerOptionsWidget::mutate_params(Mutator mutator)
{
	GPlatesAppLogic::TpwLayerParams *layer_params = get_layer_params(d_current_visual_layer);
	if (!layer_params)
	{
		return;
	}
	GPlatesAppLogic::TpwParams p = layer_params->get_tpw_params();
	mutator(p);
	layer_params->set_tpw_params(p);
}


namespace
{
	struct SetDeltaTime { double v; void operator()(GPlatesAppLogic::TpwParams &p) const { p.set_delta_time(v); } };
	struct SetAxisLatThresh { double v; void operator()(GPlatesAppLogic::TpwParams &p) const { p.set_axis_lat_threshold_degrees(v); } };
	struct SetGridSpacing { double v; void operator()(GPlatesAppLogic::TpwParams &p) const { p.set_grid_spacing_degrees(v); } };
	struct SetShowOmega { bool v; void operator()(GPlatesAppLogic::TpwParams &p) const { p.set_show_omega_pole(v); } };
	struct SetShowCom { bool v; void operator()(GPlatesAppLogic::TpwParams &p) const { p.set_show_com(v); } };
	struct SetShowAxis { bool v; void operator()(GPlatesAppLogic::TpwParams &p) const { p.set_show_tpw_axis(v); } };
}


void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_delta_time_changed(double v)
{
	SetDeltaTime m = { v }; mutate_params(m);
}

void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_axis_lat_threshold_changed(double v)
{
	SetAxisLatThresh m = { v }; mutate_params(m);
}

void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_grid_spacing_changed(double v)
{
	SetGridSpacing m = { v }; mutate_params(m);
}

void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_plate_id_subset_edited()
{
	GPlatesAppLogic::TpwLayerParams *layer_params = get_layer_params(d_current_visual_layer);
	if (!layer_params)
	{
		return;
	}
	const std::set<GPlatesModel::integer_plate_id_type> subset =
			parse_plate_subset(d_plate_id_subset_edit->text());
	GPlatesAppLogic::TpwParams p = layer_params->get_tpw_params();
	p.set_plate_id_subset(subset);
	layer_params->set_tpw_params(p);
}

void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_anchor_override_changed()
{
	GPlatesAppLogic::TpwLayerParams *layer_params = get_layer_params(d_current_visual_layer);
	if (!layer_params)
	{
		return;
	}
	const QString text = d_anchor_override_edit->text().trimmed();
	GPlatesAppLogic::TpwParams p = layer_params->get_tpw_params();
	if (text.isEmpty())
	{
		p.set_anchor_plate_id_override(boost::none);
	}
	else
	{
		bool ok = false;
		const unsigned int v = text.toUInt(&ok);
		if (ok)
		{
			p.set_anchor_plate_id_override(static_cast<GPlatesModel::integer_plate_id_type>(v));
		}
	}
	layer_params->set_tpw_params(p);
}

void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_show_omega_pole_toggled(bool checked)
{
	SetShowOmega m = { checked }; mutate_params(m);
}

void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_show_com_toggled(bool checked)
{
	SetShowCom m = { checked }; mutate_params(m);
}

void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_show_tpw_axis_toggled(bool checked)
{
	SetShowAxis m = { checked }; mutate_params(m);
}


void
GPlatesQtWidgets::TpwLayerOptionsWidget::handle_hud_refresh()
{
	refresh_hud();
}


void
GPlatesQtWidgets::TpwLayerOptionsWidget::refresh_hud()
{
	GPlatesAppLogic::TpwLayerProxy *proxy = get_layer_proxy(d_current_visual_layer);
	if (!proxy)
	{
		const QString dash = QString::fromUtf8("\xE2\x80\x94");
		d_hud_omega_label->setText(dash);
		d_hud_axis_label->setText(dash);
		d_hud_com_label->setText(dash);
		d_hud_decomp_label->setText(dash);
		d_hud_grid_label->setText(dash);
		return;
	}

	boost::optional<GPlatesAppLogic::TpwResult> r = proxy->get_tpw_result();
	if (!r || !r->valid)
	{
		const QString dash = QString::fromUtf8("\xE2\x80\x94");
		d_hud_omega_label->setText(dash);
		d_hud_axis_label->setText(dash);
		d_hud_com_label->setText(dash);
		d_hud_decomp_label->setText(dash);
		d_hud_grid_label->setText(r ? QString::number(r->n_grid_points) : dash);
		return;
	}

	const double omega_deg = GPlatesMaths::convert_rad_to_deg(r->omega_magnitude);
	d_hud_omega_label->setText(
			QString::fromUtf8("%1 \xC2\xB0/Myr").arg(omega_deg, 0, 'f', 4));
	d_hud_axis_label->setText(
			QString::fromUtf8("%1\xC2\xB0, %2\xC2\xB0")
					.arg(r->axis_lat_deg, 0, 'f', 2)
					.arg(r->axis_lon_deg, 0, 'f', 2));
	d_hud_com_label->setText(
			QString::fromUtf8("%1\xC2\xB0, %2\xC2\xB0")
					.arg(r->com_lat_deg, 0, 'f', 2)
					.arg(r->com_lon_deg, 0, 'f', 2));
	d_hud_decomp_label->setText(
			QString::fromUtf8("%1 / %2 / %3 rad/Myr")
					.arg(r->s_spin, 0, 'g', 4)
					.arg(r->s_eq_com, 0, 'g', 4)
					.arg(r->s_eq_perp, 0, 'g', 4));
	d_hud_grid_label->setText(QString::number(r->n_grid_points));
}
