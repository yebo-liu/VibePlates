/* $Id$ */

/**
 * \file
 * $Revision$
 * $Date$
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

#ifndef GPLATES_PRESENTATION_PROJECTMANIFEST_H
#define GPLATES_PRESENTATION_PROJECTMANIFEST_H

#include <vector>
#include <QString>
#include <QStringList>

#include "SavedView.h"


namespace GPlatesPresentation
{
	/**
	 * A plain-text (JSON) project description designed to be readable and editable by
	 * humans and software agents alike - unlike the scribe-based '.gproj'/'.gprojxml'
	 * formats which serialise the full application state as an opaque object graph.
	 *
	 * A manifest declares:
	 *  (1) which feature collection files to load (paths relative to the manifest file,
	 *      or absolute),
	 *  (2) the front-to-back ordering of the layers (array order = layers-dialog order,
	 *      topmost first), and
	 *  (3) per-layer rendering: visibility, draw style (colouring) and type-specific
	 *      options such as polygon fill, opacity/intensity and velocity arrow scales.
	 *
	 * Layers themselves are not created from the manifest - the usual auto-layer-creation
	 * runs when the files load, and the manifest then *decorates* the resulting layers
	 * (matched by file and/or layer type).  Anything not mentioned keeps its default.
	 *
	 * A manifest also records the anchored plate id ("anchor_plate_id" - the reference frame
	 * the model is shown in); one without it opens with the default anchor (zero), like a
	 * '.gproj'. The reconstruction time is deliberately not part of a manifest; loading one
	 * preserves the current view time.
	 */
	namespace ProjectManifest
	{
		/**
		 * Outcome of a load or save. When @a success is false, @a error describes the
		 * fatal problem and the session was not modified (for loads, a fatal error is
		 * only possible before any session change - eg, a JSON parse error).
		 * @a warnings lists non-fatal issues (missing files, unmatched layer entries,
		 * unknown keys, unknown styles, ...) phrased so that the manifest author can fix them.
		 */
		struct Result
		{
			Result() : success(false) {}

			bool success;
			QString error;
			QStringList warnings;
		};


		/**
		 * Filename extension (without leading '.') offered in the project save dialog: "vproj".
		 *
		 * A function (not a global) so it can safely be used in the static initialisers of
		 * other translation units (eg, FileIOFeedback's extension constant).
		 */
		const QString &
		filename_extension();


		/**
		 * Returns true if @a filename looks like a manifest by name ('.vproj').
		 */
		bool
		is_manifest_filename(
				const QString &filename);


		/**
		 * Returns true if the file's *content* is a project manifest: parseable JSON whose
		 * top-level object contains "format": "vibeplates-project".
		 *
		 * This distinguishes manifests from other '.json' files (eg, GeoJSON feature data,
		 * which must continue to load as a feature collection). Files larger than a few MB
		 * are assumed not to be manifests without being read. Returns false on any error.
		 */
		bool
		file_is_manifest(
				const QString &filename);


		/**
		 * Clears the current session (saving it first if @a save_current_session), loads the
		 * manifest's files (with normal auto-layer-creation) and applies layer order, visibility
		 * and rendering options.
		 *
		 * The manifest's anchored plate id is applied (zero if it has none). The current
		 * reconstruction time is preserved across the load.
		 *
		 * On success the session becomes known by the manifest
		 * (see SessionManagement::set_project_manifest_filename) - its name appears in the
		 * main window's title.
		 *
		 * Can throw the file-loading exceptions that FeatureCollectionFileIO can throw.
		 */
		Result
		load(
				const QString &manifest_filename,
				bool save_current_session);


		/**
		 * Writes the current session (loaded files, layer order, rendering options) to
		 * @a manifest_filename as indented JSON. File paths are written relative to the
		 * manifest's directory when the file lives under it, otherwise absolute.
		 *
		 * This only writes the file. A caller that wants the session to be known by the saved
		 * manifest from now on (as "Save Project As" does) should follow a successful save with
		 * SessionManagement::set_project_manifest_filename.
		 */
		Result
		save(
				const QString &manifest_filename);


		/**
		 * The named views ("views") of a manifest file. Fails if the file cannot be read or is not a manifest.
		 */
		Result
		read_saved_views(
				const QString &manifest_filename,
				std::vector<SavedView> &saved_views);


		/**
		 * Replaces the named views in a manifest file. The rest of the file keeps its text.
		 *
		 * Fails, without changing the file, if it has views that cannot be read (they would be lost).
		 */
		Result
		write_saved_views(
				const QString &manifest_filename,
				const std::vector<SavedView> &saved_views);
	}
}

#endif // GPLATES_PRESENTATION_PROJECTMANIFEST_H
