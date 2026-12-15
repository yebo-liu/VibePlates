/* $Id$ */

/**
 * \file 
 * $Revision$
 * $Date$ 
 * 
 * Copyright (C) 2011 The University of Sydney, Australia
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
 
#ifndef GPLATES_QTWIDGETS_VISUALLAYERSDIALOG_H
#define GPLATES_QTWIDGETS_VISUALLAYERSDIALOG_H

#include <QDialog>

#include "GPlatesDialog.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesPresentation
{
	class ViewState;
	class VisualLayers;
}

namespace GPlatesQtWidgets
{
	// Forward declaration.
	class ViewportWindow;

	class VisualLayersDialog :
			public GPlatesDialog
	{
	public:

		explicit
		VisualLayersDialog(
				GPlatesPresentation::VisualLayers &visual_layers,
				GPlatesAppLogic::ApplicationState &application_state,
				GPlatesPresentation::ViewState &view_state,
				ViewportWindow *viewport_window,
				QWidget *parent_ = NULL);

	public Q_SLOTS:

		/**
		 * No-op: the Layers panel is embedded in the main window's "Layers" dock, so Escape
		 * (which a QDialog turns into reject()) must not hide it and leave an empty dock.
		 */
		void
		reject() override
		{  }
	};
}

#endif	// GPLATES_QTWIDGETS_VISUALLAYERSDIALOG_H
