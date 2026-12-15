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

#include <algorithm>
#include <vector>
#include <QAction>
#include <QChar>
#include <QMenu>

#include "TopologyHealthOverlay.h"

#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/ModelIssues.h"
#include "app-logic/TopologyHealth.h"

#include "gui/Colour.h"

#include "maths/LatLonPoint.h"
#include "maths/PolygonOnSphere.h"

#include "presentation/ViewState.h"

#include "utils/GeometryCreationUtils.h"

#include "view-operations/RenderedGeometryCollection.h"
#include "view-operations/RenderedGeometryFactory.h"
#include "view-operations/RenderedGeometryLayer.h"
#include "view-operations/RenderedGeometryParameters.h"


const char *const GPlatesQtWidgets::TopologyHealthOverlay::SHOW_ACTION_OBJECT_NAME =
		"action_Show_Gaps_And_Overlaps";
const char *const GPlatesQtWidgets::TopologyHealthOverlay::FINE_GRID_ACTION_OBJECT_NAME =
		"action_Fine_Gap_And_Overlap_Grid";


namespace
{
	const GPlatesViewOperations::RenderedGeometryCollection::MainLayerType OVERLAY_LAYER =
			GPlatesViewOperations::RenderedGeometryCollection::TOPOLOGY_HEALTH_LAYER;

	const double COARSE_GRID_SPACING_DEGREES = 1.0;
	const double FINE_GRID_SPACING_DEGREES = 0.5;

	//! Longest run of cells (along a row) drawn as one polygon.
	const double MAX_RUN_DEGREES = 60.0;

	const float REGION_CENTRE_POINT_SIZE = 5.0f;

	GPlatesGui::Colour
	get_fill_colour(
			GPlatesAppLogic::TopologyHealthProvider::Region::Type type)
	{
		switch (type)
		{
		case GPlatesAppLogic::TopologyHealthProvider::Region::GAP:
			return GPlatesGui::Colour(0.95f, 0.05f, 0.05f, 0.55f);  // red
		case GPlatesAppLogic::TopologyHealthProvider::Region::OVERLAP:
			return GPlatesGui::Colour(1.0f, 0.55f, 0.0f, 0.6f);     // orange
		case GPlatesAppLogic::TopologyHealthProvider::Region::NETWORK_OVERLAP:
		default:
			return GPlatesGui::Colour(1.0f, 0.9f, 0.1f, 0.5f);      // yellow
		}
	}


	/**
	 * A polygon covering the cells @a first_column to @a last_column (inclusive) of grid row @a row,
	 * with a vertex at every cell corner so the edges follow the parallels closely.
	 */
	boost::optional<GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type>
	create_cell_run_polygon(
			double spacing,
			unsigned int row,
			unsigned int first_column,
			unsigned int last_column)
	{
		const double south = -90.0 + row * spacing;
		const double north = south + spacing;

		std::vector<GPlatesMaths::PointOnSphere> points;
		if (south <= -90.0 + 1.0e-9)
		{
			points.push_back(GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(-90.0, 0.0)));
		}
		else
		{
			for (unsigned int column = first_column; column <= last_column + 1; ++column)
			{
				points.push_back(GPlatesMaths::make_point_on_sphere(
						GPlatesMaths::LatLonPoint(south, -180.0 + column * spacing)));
			}
		}
		if (north >= 90.0 - 1.0e-9)
		{
			points.push_back(GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(90.0, 0.0)));
		}
		else
		{
			for (unsigned int column = last_column + 1; column + 1 > first_column; --column)
			{
				points.push_back(GPlatesMaths::make_point_on_sphere(
						GPlatesMaths::LatLonPoint(north, -180.0 + column * spacing)));
				if (column == 0)
				{
					break;
				}
			}
		}

		GPlatesUtils::GeometryConstruction::GeometryConstructionValidity validity;
		boost::optional<GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type> polygon =
				GPlatesUtils::create_polygon_on_sphere(points, validity);
		if (validity != GPlatesUtils::GeometryConstruction::VALID)
		{
			return boost::none;
		}
		return polygon;
	}
}


GPlatesQtWidgets::TopologyHealthOverlay *
GPlatesQtWidgets::TopologyHealthOverlay::install(
		ViewportWindow &viewport_window)
{
	TopologyHealthOverlay *overlay = new TopologyHealthOverlay(viewport_window);

	GPlatesAppLogic::ModelIssueRegistry::instance().register_provider(overlay->d_provider);

	if (QMenu *view_menu = viewport_window.findChild<QMenu *>("menu_View"))
	{
		view_menu->addSeparator();
		view_menu->addAction(overlay->d_show_action);
		view_menu->addAction(overlay->d_fine_grid_action);
	}
	else
	{
		viewport_window.addAction(overlay->d_show_action);
		viewport_window.addAction(overlay->d_fine_grid_action);
	}

	return overlay;
}


GPlatesQtWidgets::TopologyHealthOverlay::TopologyHealthOverlay(
		ViewportWindow &viewport_window) :
	QObject(&viewport_window),
	d_viewport_window(viewport_window),
	d_application_state(viewport_window.get_application_state()),
	d_rendered_geometry_collection(viewport_window.get_view_state().get_rendered_geometry_collection()),
	d_provider(std::make_shared<GPlatesAppLogic::TopologyHealthProvider>()),
	d_show_action(new QAction(tr("Show &Gaps and Overlaps"), &viewport_window)),
	d_fine_grid_action(new QAction(tr("Fine Gap and Overlap Grid (0.5%1)").arg(QChar(0x00B0)), &viewport_window))
{
	d_provider->set_grid_spacing(COARSE_GRID_SPACING_DEGREES);

	d_show_action->setObjectName(SHOW_ACTION_OBJECT_NAME);
	d_show_action->setCheckable(true);
	d_show_action->setChecked(false);
	d_show_action->setStatusTip(tr(
			"Draw where the plate polygons leave gaps (red) or overlap (orange) at the current time"));
	QObject::connect(d_show_action, &QAction::toggled, this, &TopologyHealthOverlay::set_overlay_visible);

	d_fine_grid_action->setObjectName(FINE_GRID_ACTION_OBJECT_NAME);
	d_fine_grid_action->setCheckable(true);
	d_fine_grid_action->setChecked(false);
	d_fine_grid_action->setStatusTip(tr(
			"Look for gaps and overlaps on a 0.5%1 grid instead of 1%1 (slower; finds narrower slivers)")
					.arg(QChar(0x00B0)));
	QObject::connect(d_fine_grid_action, &QAction::toggled, this, &TopologyHealthOverlay::set_fine_grid);

	QObject::connect(
			&d_application_state,
			&GPlatesAppLogic::ApplicationState::reconstructed,
			this,
			[this]() { handle_reconstructed(); });

	// The grid spacing can also be changed through the provider (eg, by the agent channel).
	QObject::connect(
			&GPlatesAppLogic::ModelIssueRegistry::instance(),
			&GPlatesAppLogic::ModelIssueRegistry::issues_invalidated,
			this,
			[this]()
			{
				d_fine_grid_action->blockSignals(true);
				d_fine_grid_action->setChecked(d_provider->get_grid_spacing() < COARSE_GRID_SPACING_DEGREES);
				d_fine_grid_action->blockSignals(false);
				handle_reconstructed();
			});
}


void
GPlatesQtWidgets::TopologyHealthOverlay::handle_reconstructed()
{
	if (d_show_action->isChecked())
	{
		update_overlay();
	}
}


void
GPlatesQtWidgets::TopologyHealthOverlay::set_overlay_visible(
		bool visible)
{
	if (visible)
	{
		update_overlay();
		return;
	}

	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;
	d_rendered_geometry_collection.get_main_rendered_layer(OVERLAY_LAYER)->clear_rendered_geometries();
	d_rendered_geometry_collection.set_main_layer_active(OVERLAY_LAYER, false);
	d_viewport_window.status_message(QString(), 1);
}


void
GPlatesQtWidgets::TopologyHealthOverlay::set_fine_grid(
		bool fine)
{
	// Emits ModelIssueRegistry::issues_invalidated, which redraws.
	d_provider->set_grid_spacing(fine ? FINE_GRID_SPACING_DEGREES : COARSE_GRID_SPACING_DEGREES);
}


void
GPlatesQtWidgets::TopologyHealthOverlay::update_overlay()
{
	typedef GPlatesAppLogic::TopologyHealthProvider::Analysis Analysis;
	typedef GPlatesAppLogic::TopologyHealthProvider::Region Region;

	const double time = d_application_state.get_current_reconstruction_time();
	const std::shared_ptr<const Analysis> analysis = d_provider->analyse(d_application_state, time);

	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;

	GPlatesViewOperations::RenderedGeometryLayer *layer =
			d_rendered_geometry_collection.get_main_rendered_layer(OVERLAY_LAYER);
	layer->clear_rendered_geometries();
	layer->set_active(true);
	d_rendered_geometry_collection.set_main_layer_active(OVERLAY_LAYER, true);

	const double spacing = analysis->grid_spacing_degrees;
	const unsigned int max_run_cells = static_cast<unsigned int>(MAX_RUN_DEGREES / spacing + 0.5);

	unsigned int num_gaps = 0;
	unsigned int num_overlaps = 0;
	unsigned int num_network_overlaps = 0;
	for (const Region &region : analysis->regions)
	{
		const GPlatesGui::Colour fill_colour = get_fill_colour(region.type);
		if (region.type == Region::GAP)
		{
			++num_gaps;
		}
		else if (region.type == Region::OVERLAP)
		{
			++num_overlaps;
		}
		else
		{
			++num_network_overlaps;
		}

		// The cells are sorted, so each row's cells are together, in column order.
		std::size_t run_begin = 0;
		while (run_begin < region.cells.size())
		{
			const unsigned int row = region.cells[run_begin] / analysis->num_columns;
			const unsigned int first_column = region.cells[run_begin] % analysis->num_columns;

			std::size_t run_end = run_begin + 1;
			while (run_end < region.cells.size() &&
				region.cells[run_end] == region.cells[run_end - 1] + 1 &&
				region.cells[run_end] / analysis->num_columns == row &&
				run_end - run_begin < max_run_cells)
			{
				++run_end;
			}
			const unsigned int last_column = region.cells[run_end - 1] % analysis->num_columns;

			boost::optional<GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type> polygon =
					create_cell_run_polygon(spacing, row, first_column, last_column);
			if (polygon)
			{
				layer->add_rendered_geometry(
						GPlatesViewOperations::RenderedGeometryFactory::create_rendered_polygon_on_sphere(
								polygon.get(),
								fill_colour,
								GPlatesViewOperations::RenderedLayerParameters::DEFAULT_LINE_WIDTH_HINT,
								true/*filled*/));
			}

			run_begin = run_end;
		}

		// A dot at the centre so that small regions are easy to spot.
		GPlatesGui::Colour point_colour = fill_colour;
		point_colour.alpha() = 1.0f;
		layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(
						GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(region.lat, region.lon)),
						point_colour,
						REGION_CENTRE_POINT_SIZE));
	}

	// Totals in the status bar (until the next message).
	QString message = tr("Plate polygons at %1 Ma: gaps %2 Mkm%3, overlaps %4 Mkm%3 (%5 gap and %6 overlap regions, %7%8 grid)")
			.arg(time, 0, 'g', 6)
			.arg(analysis->gap_area_km2 / 1.0e6, 0, 'f', 2)
			.arg(QChar(0x00B2))
			.arg(analysis->overlap_area_km2 / 1.0e6, 0, 'f', 2)
			.arg(num_gaps)
			.arg(num_overlaps)
			.arg(spacing, 0, 'g', 3)
			.arg(QChar(0x00B0));
	if (num_network_overlaps > 0)
	{
		message += tr("; %1 network overlap%2").arg(num_network_overlaps).arg(num_network_overlaps == 1 ? "" : "s");
	}
	if (analysis->num_failed_topologies > 0)
	{
		message += tr("; %1 topolog%2 did not resolve")
				.arg(analysis->num_failed_topologies)
				.arg(analysis->num_failed_topologies == 1 ? "y" : "ies");
	}
	if (analysis->num_plate_polygons == 0)
	{
		message = tr("No resolved plate polygons at %1 Ma (no active topology layer?)").arg(time, 0, 'g', 6);
	}
	d_viewport_window.status_message(message, 0);
}
