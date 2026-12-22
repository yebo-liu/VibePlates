/* $Id$ */

/**
 * \file
 * Saving a file so that only what was edited changes in its text.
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
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#ifndef GPLATES_APP_LOGIC_UNCHANGEDFILETEXT_H
#define GPLATES_APP_LOGIC_UNCHANGEDFILETEXT_H

#include <QByteArray>

#include "file-io/File.h"


namespace GPlatesFileIO
{
	namespace FeatureCollectionFileFormat
	{
		class Registry;
	}
}

namespace GPlatesAppLogic
{
	/**
	 * GPlates writes all of a file anew in its own layout. Files written by something else, or by another
	 * version, then change in nearly every line, and what was edited cannot be seen in a git diff.
	 *
	 * Here the parts of the file on disk that say the same as what would be written keep their text:
	 *
	 *  - GPML: features, and in edited features the properties that were not edited. "The same" is decided by
	 *    reading the kept text and writing it: it must give exactly what the loaded feature gives. So the
	 *    saved file always reads as the loaded features.
	 *  - .rot: lines. The same are the plates, the time, the comment, and the pole as far as its digits are
	 *    written.
	 */
	namespace UnchangedFileText
	{
		/**
		 * Writes @a file_ref over the file that is on disk, keeping the text of what is unchanged. If nothing
		 * changed then the file is not touched.
		 *
		 * Returns false, having written nothing, if this is not possible (no file there yet, another format,
		 * text that cannot be taken apart). Then the file should be written as usual.
		 *
		 * @throws ErrorOpeningFileForWritingException
		 */
		bool
		write_feature_collection(
				GPlatesFileIO::File::Reference &file_ref,
				GPlatesFileIO::FeatureCollectionFileFormat::Registry &file_format_registry);


		/**
		 * Lines of @a new_text (a .rot file) that say the same as a line of @a old_text get the text of that line.
		 */
		QByteArray
		keep_rotation_lines(
				const QByteArray &old_text,
				const QByteArray &new_text);


		/**
		 * Puts @a prefix before each feature ID, and each reference to one, in GPML text.
		 *
		 * A topology looks for its sections by feature ID among all features in memory, so a second copy of a
		 * file can only be read with other IDs.
		 *
		 * The value starts right after the element name in the files that GPlates, pyGPlates and VibePlates
		 * write; white space before it is allowed for.
		 */
		QByteArray
		add_prefix_to_feature_ids(
				const QByteArray &gpml,
				const QByteArray &prefix);
	}
}

#endif // GPLATES_APP_LOGIC_UNCHANGEDFILETEXT_H
