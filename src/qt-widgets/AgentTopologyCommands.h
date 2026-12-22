/**
 * \file
 * Agent commands for looking at and building topologies through the GUI's own topology tools.
 *
 * "snapshot" describes the plates in view at the current time as a short outline, each plate,
 * network and boundary section with a handle (@P3, @N2, @S12) that the other commands accept
 * in place of a feature ID - like an agent browser's page snapshot with element refs. Handles
 * stay the same for the life of the window (one per feature).
 *
 * "topology" drives the Build / Edit Topology tools without the mouse, so the topology engine
 * (section intersections, automatic reverse flags, the live preview) does the work and the user
 * watches it: build, edit, add, remove, state, apply, create, cancel. Each edit moves the agent
 * cursor to the section and says what it is doing; editing is refused while the user has
 * control (see AgentPresence).
 *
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

#ifndef GPLATES_QTWIDGETS_AGENTTOPOLOGYCOMMANDS_H
#define GPLATES_QTWIDGETS_AGENTTOPOLOGYCOMMANDS_H


namespace GPlatesQtWidgets
{
	class ViewportWindow;

	namespace AgentTopologyCommands
	{
		/**
		 * Registers "snapshot" and "topology" with the agent command server.
		 */
		void
		install(
				ViewportWindow &viewport_window);
	}
}

#endif // GPLATES_QTWIDGETS_AGENTTOPOLOGYCOMMANDS_H
