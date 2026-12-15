/**
 * \file
 * The application's identity: VibePlates, a fork of GPlates.
 *
 * The name, tagline and links shown to the user (window title, About box), the names that
 * select where preferences and per-user data are stored (QSettings, QStandardPaths), and the
 * one-time copy of an existing GPlates user's preferences into VibePlates' own.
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

#ifndef GPLATES_GUI_APPIDENTITY_H
#define GPLATES_GUI_APPIDENTITY_H


namespace GPlatesGui
{
	namespace AppIdentity
	{
		//! The application's name, as shown in the window title and About box.
		constexpr const char APPLICATION_NAME[] = "VibePlates";

		//! One-line description shown under the name in the About box.
		constexpr const char TAGLINE[] = "An AI-built, agent-ready fork of GPlates";

		constexpr const char AUTHOR[] = "Yebo Liu";
		constexpr const char COPYRIGHT[] = "Copyright (C) 2026 Curtin University";

		constexpr const char FORK_REPOSITORY_URL[] = "https://github.com/yebo-liu/VibePlates";
		constexpr const char GPLATES_WEBSITE_URL[] = "https://www.gplates.org/";
		constexpr const char GPLATES_REPOSITORY_URL[] = "https://github.com/GPlates/GPlates";

		//
		// Names that select where preferences (QSettings) and per-user data (QStandardPaths)
		// are stored. On macOS:
		//   preferences: ~/Library/Preferences/io.github.yebo-liu.VibePlates.plist
		//   data:        ~/Library/Application Support/VibePlates/VibePlates/
		// The macOS bundle identifier (src/CMakeLists.txt) is the same string as the preferences
		// domain, so Cocoa's own preferences and Qt's share one domain. Do not let the two differ
		// only in letter case: cfprefsd then keeps two domains that write the same (case-insensitive)
		// file and overwrite each other's keys.
		//
		// DO NOT CHANGE THESE without migrating the previous location (as for GPlates' below).
		//
		constexpr const char SETTINGS_ORGANIZATION_NAME[] = "VibePlates";
		constexpr const char SETTINGS_ORGANIZATION_DOMAIN[] = "yebo-liu.github.io";
		constexpr const char SETTINGS_APPLICATION_NAME[] = "VibePlates";

		//
		// The names GPlates uses (and VibePlates used before it was renamed). On macOS:
		//   preferences: ~/Library/Preferences/org.gplates.GPlates.plist
		//   data:        ~/Library/Application Support/GPlates/GPlates/
		//
		constexpr const char GPLATES_SETTINGS_ORGANIZATION_NAME[] = "GPlates";
		constexpr const char GPLATES_SETTINGS_ORGANIZATION_DOMAIN[] = "gplates.org";
		constexpr const char GPLATES_SETTINGS_APPLICATION_NAME[] = "GPlates";


		/**
		 * Sets the QCoreApplication organisation name, organisation domain and application name
		 * (which select the QSettings and QStandardPaths locations) to VibePlates' own.
		 */
		void
		set_application_names();


		/**
		 * One-time copy of GPlates' preferences into VibePlates' own.
		 *
		 * If VibePlates has no preferences yet and GPlates has some, copies every GPlates key
		 * (eg, recent sessions, user-defined draw styles, the Quick Open folder, dock sizes).
		 * GPlates' preferences are only read, never changed or deleted, so an installed GPlates
		 * keeps working with them. Does nothing once VibePlates has any preference.
		 *
		 * Call after @a set_application_names.
		 *
		 * Returns the number of keys copied (zero if no copy was needed).
		 */
		int
		migrate_settings_from_gplates();
	}
}

#endif // GPLATES_GUI_APPIDENTITY_H
