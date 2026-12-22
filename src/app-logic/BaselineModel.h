/**
 * \file
 * Another version of the plate model (an earlier commit, another project, or the model as it was
 * some edits ago) held in memory beside the loaded one, without layers, to compare with.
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

#ifndef GPLATES_APP_LOGIC_BASELINEMODEL_H
#define GPLATES_APP_LOGIC_BASELINEMODEL_H

#include <memory>
#include <vector>
#include <QString>
#include <QStringList>

#include "ReconstructionTree.h"
#include "TopologyHealth.h"

#include "model/types.h"


namespace GPlatesAppLogic
{
	class ApplicationState;

	/**
	 * The files are read into feature collections of their own that belong to no layer and are not in
	 * the loaded-files list, so nothing else in the application sees them.
	 *
	 * Topologies find their sections by feature ID among all features in memory, and the two versions
	 * have the same IDs. So every ID (and every reference to one) is read with a prefix of its own;
	 * @a get_original_id removes it.
	 */
	class BaselineModel
	{
	public:

		struct InputFile
		{
			enum Role
			{
				//! A rotation file of the reconstruction tree.
				ROTATIONS,
				//! Features that topologies use as sections.
				SECTIONS,
				//! Topologies to resolve (and features that they use as sections).
				TOPOLOGIES
			};

			QString path;
			Role role;
		};

		/**
		 * Reads the files. Returns null with @a error if there is nothing to compare with; anything
		 * less is a warning.
		 *
		 * @a name says what the baseline is, eg "commit 1a2b3c4 (12 Dec)".
		 */
		static
		std::shared_ptr<BaselineModel>
		create(
				const QString &name,
				const std::vector<InputFile> &files,
				bool extend_total_reconstruction_poles_to_distant_past,
				ApplicationState &application_state,
				QStringList &warnings,
				QString &error);

		~BaselineModel();

		const QString &
		get_name() const
		{
			return d_name;
		}

		//! The baseline's topologies at @a reconstruction_time.
		std::vector<TopologyHealthProvider::ResolvedTopologies>
		resolve(
				double reconstruction_time,
				GPlatesModel::integer_plate_id_type anchor_plate_id);

		ReconstructionTree::non_null_ptr_to_const_type
		get_reconstruction_tree(
				double reconstruction_time,
				GPlatesModel::integer_plate_id_type anchor_plate_id);

		//! @a text (a feature ID, or text with IDs in it) without the baseline's prefix.
		QString
		get_original_id(
				const QString &text) const;

	private:

		struct Impl;

		BaselineModel(
				const QString &name,
				std::unique_ptr<Impl> impl);

		QString d_name;
		std::unique_ptr<Impl> d_impl;
	};
}

#endif // GPLATES_APP_LOGIC_BASELINEMODEL_H
