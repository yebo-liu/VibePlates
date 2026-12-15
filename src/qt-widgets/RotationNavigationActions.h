/**
 * \file
 * Keyboard navigation of the reconstruction time while editing rotations and topologies:
 *   [ and ]  - the younger/older pole of the selected plate (in the loaded rotation files),
 *   { and }  - the younger/older topology "hand-off age" (in the visible topology layers),
 *              landing just on the older side of the age.
 *
 * Copyright (C) 2026 VIBEPLATES_COPYRIGHT_HOLDER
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

#ifndef GPLATES_QTWIDGETS_ROTATIONNAVIGATIONACTIONS_H
#define GPLATES_QTWIDGETS_ROTATIONNAVIGATIONACTIONS_H

#include <QObject>

class QMenu;

namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesQtWidgets
{
	class ViewportWindow;

	/**
	 * Owns the four time-navigation actions. They are added to @a menu (for discoverability)
	 * and to the main window; they are application-wide shortcuts, so they also work while a
	 * rotation window is active. Text fields and spin boxes still receive the typed keys (they
	 * claim plain keys via QEvent::ShortcutOverride).
	 */
	class RotationNavigationActions :
			public QObject
	{
		Q_OBJECT

	public:

		RotationNavigationActions(
				GPlatesPresentation::ViewState &view_state,
				ViewportWindow &viewport_window,
				QMenu &menu);

	private:

		void
		jump_to_pole(
				bool older);

		void
		jump_to_hand_off_age(
				bool older);

		void
		show_status(
				const QString &message);

		GPlatesPresentation::ViewState &d_view_state;
		ViewportWindow &d_viewport_window;
	};
}

#endif // GPLATES_QTWIDGETS_ROTATIONNAVIGATIONACTIONS_H
