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

#ifndef GPLATES_QT_WIDGETS_HOVERREADOUTWIDGET_H
#define GPLATES_QT_WIDGETS_HOVERREADOUTWIDGET_H

#include <boost/optional.hpp>
#include <QLabel>
#include <QStringList>
#include <QTimer>

#include "gui/PointReadout.h"

#include "maths/LatLonPoint.h"
#include "maths/PointOnSphere.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesQtWidgets
{
	/**
	 * The view bar's readout of what is under the mouse: plate ID and name, the plate's absolute
	 * velocity, and a visible raster's value. The tooltip has the full details.
	 *
	 * Smooth by design: updates at most 20 times a second (only while the mouse moves or after a
	 * reconstruction), the visible layers' outputs are gathered once per reconstruction, and the
	 * text shortens to fit a narrow window.
	 */
	class HoverReadoutWidget :
			public QLabel
	{
		Q_OBJECT

	public:

		explicit
		HoverReadoutWidget(
				GPlatesPresentation::ViewState &view_state,
				QWidget *parent_ = nullptr);

		QSize
		minimumSizeHint() const override;

		QSize
		sizeHint() const override;

		/**
		 * The view bar's mouse coordinates: while a narrow window hides them, the readout starts
		 * with the mouse position instead.
		 */
		void
		set_coordinates_widget(
				QWidget *coordinates_widget);

	public Q_SLOTS:

		//! Mouse moved over the globe.
		void
		set_globe_pointer_position(
				const GPlatesMaths::PointOnSphere &position,
				bool is_on_globe);

		//! Mouse moved over the map.
		void
		set_map_pointer_position(
				const boost::optional<GPlatesMaths::LatLonPoint> &position,
				bool is_on_map);

	protected:

		void
		resizeEvent(
				QResizeEvent *resize_event) override;

		void
		showEvent(
				QShowEvent *show_event) override;

		bool
		eventFilter(
				QObject *watched,
				QEvent *event) override;

	private Q_SLOTS:

		void
		update_readout();

		void
		handle_reconstructed(
				GPlatesAppLogic::ApplicationState &application_state);

		void
		handle_layers_changed();

	private:

		//! At most this many milliseconds between updates (20 per second).
		static const int UPDATE_INTERVAL_MS = 50;

		GPlatesGui::PointReadout d_point_readout;

		QTimer d_update_timer;

		//! Where the mouse is (none if off the globe/map).
		boost::optional<GPlatesMaths::PointOnSphere> d_pointer_position;

		//! The readout no longer matches the mouse position or the reconstruction.
		bool d_out_of_date;

		//! One-line texts, longest first; the longest that fits is shown.
		QStringList d_compact_texts;

		//! The mouse coordinates (if any) - see @a set_coordinates_widget.
		QWidget *d_coordinates_widget;

		bool
		are_coordinates_hidden() const;

		void
		set_pointer_position(
				const boost::optional<GPlatesMaths::PointOnSphere> &position);

		void
		request_update();

		void
		show_compact_text();
	};
}

#endif // GPLATES_QT_WIDGETS_HOVERREADOUTWIDGET_H
