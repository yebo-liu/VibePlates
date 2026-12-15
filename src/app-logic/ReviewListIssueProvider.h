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

#ifndef GPLATES_APP_LOGIC_REVIEWLISTISSUEPROVIDER_H
#define GPLATES_APP_LOGIC_REVIEWLISTISSUEPROVIDER_H

#include <vector>
#include <boost/optional.hpp>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "ModelIssues.h"


namespace GPlatesAppLogic
{
	/**
	 * A review queue: a list of places/times an agent (or a person) wants checked, read from a
	 * JSON or CSV file and shown in the Problems panel under the category "Review".
	 *
	 * JSON: {"title": "...", "items": [{"id", "note", "title"?, "time", "lat", "lon",
	 *        "feature_id", "plate_id", "severity": "error|warning|info"}, ...]}
	 *       (a bare array of items is accepted too).
	 * CSV:  a header row naming the same columns (any order, extra columns ignored).
	 * Every field but "note" (or "title") is optional.
	 *
	 * Verdicts are written next to the list, as "<list name without extension>.verdicts.json":
	 * {"<id>": {"verdict": "accept|reject", "comment": "...", "at": "<ISO time, UTC>"}}, replaced
	 * atomically on every change so agents can read it at any time. Existing verdicts are read
	 * back when the list is loaded (entries for ids not in the list are kept as they are).
	 *
	 * Items are listed whatever the current reconstruction time (each carries its own time).
	 */
	class ReviewListIssueProvider :
			public ModelIssueProvider
	{
	public:

		//! The category of every review item.
		static const char *const CATEGORY;

		struct Item
		{
			QString id;
			QString title;
			QString note;
			ModelIssue::Severity severity = ModelIssue::INFO;
			boost::optional<double> time;
			boost::optional<double> lat;
			boost::optional<double> lon;
			boost::optional<QString> feature_id;
			boost::optional<GPlatesModel::integer_plate_id_type> plate_id;
		};

		struct Verdict
		{
			QString verdict;  // "accept" or "reject"
			QString comment;
			QString at;       // ISO 8601, UTC
		};


		QString
		name() const override
		{
			return QStringLiteral("Review list");
		}

		//! All items (whatever @a reconstruction_time is).
		std::vector<ModelIssue>
		collect_issues(
				ApplicationState &application_state,
				double reconstruction_time) override;


		/**
		 * Reads the list at @a path (JSON, or CSV if the extension is ".csv" or the content is not
		 * JSON) and its verdicts file, replacing any list loaded before. Returns false (and leaves
		 * the current list loaded) if the file cannot be read or has no items. Non-fatal problems
		 * (bad values, duplicate ids, ...) are added to @a warnings.
		 */
		bool
		load(
				const QString &path,
				QString &error,
				QStringList &warnings);

		//! Reads the loaded list again (eg, after an agent rewrote it).
		bool
		reload(
				QString &error,
				QStringList &warnings)
		{
			return load(d_path, error, warnings);
		}

		void
		close();

		bool
		is_loaded() const
		{
			return !d_path.isEmpty();
		}

		const QString &
		get_path() const
		{
			return d_path;
		}

		const QString &
		get_title() const
		{
			return d_title;
		}

		QString
		get_verdicts_path() const
		{
			return is_loaded() ? verdicts_path_for(d_path) : QString();
		}

		const std::vector<Item> &
		get_items() const
		{
			return d_items;
		}

		boost::optional<Verdict>
		get_verdict(
				const QString &id) const;

		//! Number of items with a verdict.
		unsigned int
		get_num_reviewed() const;

		/**
		 * Records @a verdict ("accept" or "reject"; empty clears the item's verdict) with
		 * @a comment for item @a id and rewrites the verdicts file. Returns false with @a error
		 * if the id is unknown or the file cannot be written (the verdict is then not kept).
		 */
		bool
		set_verdict(
				const QString &id,
				const QString &verdict,
				const QString &comment,
				QString &error);

		//! "<dir>/<name without its last extension>.verdicts.json".
		static
		QString
		verdicts_path_for(
				const QString &list_path);

	private:

		QString d_path;
		QString d_title;
		std::vector<Item> d_items;

		//! The verdicts file's content (entries keyed by item id).
		QJsonObject d_verdicts;
	};
}

#endif // GPLATES_APP_LOGIC_REVIEWLISTISSUEPROVIDER_H
