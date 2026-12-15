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

#ifndef GPLATES_QT_WIDGETS_BOUNDARYKINEMATICSWIDGET_H
#define GPLATES_QT_WIDGETS_BOUNDARYKINEMATICSWIDGET_H

#include <boost/optional.hpp>
#include <QPointF>
#include <QString>
#include <QWidget>

#include "gui/PointReadout.h"

#include "maths/PointOnSphere.h"


QT_BEGIN_NAMESPACE
class QLabel;
class QToolButton;
QT_END_NAMESPACE

namespace GPlatesGui
{
	class FeatureFocus;
}

namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesQtWidgets
{
	class GlobeAndMapWidget;
	class ViewportWindow;

	/**
	 * Relative plate motion where the user clicked a plate boundary (with the Choose Feature tool):
	 * convergence (orthogonal, + = converging), the parallel component and obliquity, the plates
	 * on each side with their absolute velocities, and for subduction zones the overriding and
	 * subducting plates (from gpml:subductionPolarity). Numbers come from PlateBoundaryStats at
	 * the point on the boundary nearest the click; the text can be selected or copied.
	 *
	 * Self-contained: add it to any layout (it hides its contents when the focused feature is not
	 * a plate boundary). It listens to the feature focus and to clicks on the globe and map.
	 */
	class BoundaryKinematicsWidget :
			public QWidget
	{
		Q_OBJECT

	public:

		BoundaryKinematicsWidget(
				ViewportWindow &viewport_window,
				QWidget *parent_ = nullptr);

	protected:

		void
		showEvent(
				QShowEvent *show_event) override;

	private Q_SLOTS:

		void
		handle_globe_clicked(
				const GPlatesMaths::PointOnSphere &click_pos_on_globe,
				const GPlatesMaths::PointOnSphere &oriented_click_pos_on_globe,
				bool is_on_globe,
				Qt::MouseButton button,
				Qt::KeyboardModifiers modifiers);

		void
		handle_map_clicked(
				const QPointF &click_point_on_scene,
				bool is_on_surface,
				Qt::MouseButton button,
				Qt::KeyboardModifiers modifiers);

		void
		handle_focus_changed(
				GPlatesGui::FeatureFocus &feature_focus);

		void
		update_kinematics();

		void
		copy_text();

	private:

		GPlatesPresentation::ViewState &d_view_state;
		GlobeAndMapWidget &d_globe_and_map_widget;
		GPlatesGui::PointReadout d_point_readout;

		//! Where the user last clicked the globe or map.
		boost::optional<GPlatesMaths::PointOnSphere> d_click_point;
		//! How near the click must be to a plate's edge (radians) for a focused plate to count.
		double d_click_proximity;

		//! An update is waiting (until the widget is shown, or the next event-loop turn).
		bool d_update_pending;

		QWidget *d_contents;
		QLabel *d_text_label;
		QToolButton *d_copy_button;
		QString d_plain_text;

		void
		set_click_point(
				const GPlatesMaths::PointOnSphere &click_point,
				const double &proximity_inclusion_threshold);

		void
		request_update();
	};
}

#endif // GPLATES_QT_WIDGETS_BOUNDARYKINEMATICSWIDGET_H
