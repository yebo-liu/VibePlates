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

#include <cmath>
#include <set>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>

#include "ReviewListIssueProvider.h"


const char *const GPlatesAppLogic::ReviewListIssueProvider::CATEGORY = "Review";


namespace
{
	//! Longest title taken from the first line of a note.
	const int MAX_TITLE_LENGTH = 160;


	/**
	 * Splits CSV text into rows of fields (RFC 4180: quoted fields may hold commas, doubled
	 * quotes and line breaks). Blank lines are skipped.
	 */
	std::vector<QStringList>
	parse_csv(
			const QString &text)
	{
		std::vector<QStringList> rows;
		QStringList row;
		QString field;
		bool in_quotes = false;
		bool field_started = false;

		auto end_field = [&]()
		{
			row.push_back(field);
			field.clear();
			field_started = false;
		};
		auto end_row = [&]()
		{
			end_field();
			// Skip blank lines (a single empty field).
			if (!(row.size() == 1 && row.front().trimmed().isEmpty()))
			{
				rows.push_back(row);
			}
			row.clear();
		};

		for (int i = 0; i < text.size(); ++i)
		{
			const QChar c = text[i];
			if (in_quotes)
			{
				if (c == QLatin1Char('"'))
				{
					if (i + 1 < text.size() && text[i + 1] == QLatin1Char('"'))
					{
						field += QLatin1Char('"');
						++i;
					}
					else
					{
						in_quotes = false;
					}
				}
				else
				{
					field += c;
				}
				continue;
			}

			if (c == QLatin1Char('"') && !field_started)
			{
				in_quotes = true;
				field_started = true;
			}
			else if (c == QLatin1Char(','))
			{
				end_field();
			}
			else if (c == QLatin1Char('\r'))
			{
				// Handled with the '\n' (or a lone '\r' ends the row).
				if (!(i + 1 < text.size() && text[i + 1] == QLatin1Char('\n')))
				{
					end_row();
				}
			}
			else if (c == QLatin1Char('\n'))
			{
				end_row();
			}
			else
			{
				field += c;
				field_started = true;
			}
		}
		if (field_started || !field.isEmpty() || !row.isEmpty())
		{
			end_row();
		}

		return rows;
	}


	/**
	 * A number from a JSON value that is a number or a numeric string; none if absent, null or
	 * an empty string. Sets @a bad if present but not a number.
	 */
	boost::optional<double>
	read_number(
			const QJsonValue &value,
			bool &bad)
	{
		bad = false;
		if (value.isUndefined() || value.isNull())
		{
			return boost::none;
		}
		if (value.isDouble())
		{
			return value.toDouble();
		}
		if (value.isString())
		{
			const QString text = value.toString().trimmed();
			if (text.isEmpty())
			{
				return boost::none;
			}
			bool ok = false;
			const double number = text.toDouble(&ok);
			if (ok && std::isfinite(number))
			{
				return number;
			}
		}
		bad = true;
		return boost::none;
	}


	QString
	read_string(
			const QJsonValue &value)
	{
		if (value.isString())
		{
			return value.toString().trimmed();
		}
		if (value.isDouble())
		{
			// eg, a numeric id.
			return QString::number(value.toDouble(), 'g', 15);
		}
		return QString();
	}


	/**
	 * Fills an item from one JSON object (CSV rows are converted to objects of strings first).
	 * @a label names the item in warnings.
	 */
	GPlatesAppLogic::ReviewListIssueProvider::Item
	read_item(
			const QJsonObject &object,
			const QString &label,
			QStringList &warnings)
	{
		GPlatesAppLogic::ReviewListIssueProvider::Item item;
		item.id = read_string(object.value("id"));
		item.note = read_string(object.value("note"));
		item.title = read_string(object.value("title"));

		bool bad = false;
		item.time = read_number(object.value("time"), bad);
		if (bad)
		{
			warnings << QObject::tr("%1: \"time\" is not a number - ignored.").arg(label);
		}
		if (item.time && item.time.get() < 0)
		{
			warnings << QObject::tr("%1: \"time\" is negative (%2) - ignored.").arg(label).arg(item.time.get());
			item.time = boost::none;
		}

		item.lat = read_number(object.value("lat"), bad);
		if (bad || (item.lat && (item.lat.get() < -90 || item.lat.get() > 90)))
		{
			warnings << QObject::tr("%1: \"lat\" must be a number from -90 to 90 - position ignored.").arg(label);
			item.lat = boost::none;
		}
		item.lon = read_number(object.value("lon"), bad);
		if (bad || (item.lon && (item.lon.get() < -360 || item.lon.get() > 360)))
		{
			warnings << QObject::tr("%1: \"lon\" must be a number from -360 to 360 - position ignored.").arg(label);
			item.lon = boost::none;
		}
		if (bool(item.lat) != bool(item.lon))
		{
			warnings << QObject::tr("%1: needs both \"lat\" and \"lon\" - position ignored.").arg(label);
			item.lat = boost::none;
			item.lon = boost::none;
		}

		const QString feature_id = read_string(object.value("feature_id"));
		if (!feature_id.isEmpty())
		{
			item.feature_id = feature_id;
		}

		const boost::optional<double> plate_id = read_number(object.value("plate_id"), bad);
		if (bad || (plate_id && (plate_id.get() < 0 || plate_id.get() > 4294967295.0 ||
			plate_id.get() != std::floor(plate_id.get()))))
		{
			warnings << QObject::tr("%1: \"plate_id\" must be a non-negative whole number - ignored.").arg(label);
		}
		else if (plate_id)
		{
			item.plate_id = static_cast<GPlatesModel::integer_plate_id_type>(plate_id.get());
		}

		const QString severity = read_string(object.value("severity")).toLower();
		if (severity.isEmpty() || severity == "info" || severity == "information")
		{
			item.severity = GPlatesAppLogic::ModelIssue::INFO;
		}
		else if (severity == "error")
		{
			item.severity = GPlatesAppLogic::ModelIssue::ERROR;
		}
		else if (severity == "warning" || severity == "warn")
		{
			item.severity = GPlatesAppLogic::ModelIssue::WARNING;
		}
		else
		{
			warnings << QObject::tr("%1: unknown \"severity\" \"%2\" (use error, warning or info) - info used.")
					.arg(label, severity);
		}

		return item;
	}


	QString
	title_from_note(
			const QString &note)
	{
		QString first_line = note.section(QLatin1Char('\n'), 0, 0).trimmed();
		if (first_line.size() > MAX_TITLE_LENGTH)
		{
			first_line = first_line.left(MAX_TITLE_LENGTH - 1).trimmed() + QChar(0x2026);
		}
		return first_line;
	}
}


std::vector<GPlatesAppLogic::ModelIssue>
GPlatesAppLogic::ReviewListIssueProvider::collect_issues(
		ApplicationState &,
		double)
{
	std::vector<ModelIssue> issues;
	issues.reserve(d_items.size());
	for (const Item &item : d_items)
	{
		ModelIssue issue;
		issue.id = item.id;
		issue.severity = item.severity;
		issue.category = QString::fromLatin1(CATEGORY);
		if (!item.title.isEmpty())
		{
			issue.title = item.title;
			issue.detail = item.note;
		}
		else
		{
			// The note's first line is the title; the rest (or all of it, if the first line was
			// shortened) is the detail.
			issue.title = title_from_note(item.note);
			const QString first_line = item.note.section(QLatin1Char('\n'), 0, 0).trimmed();
			issue.detail = (first_line == issue.title)
					? item.note.section(QLatin1Char('\n'), 1).trimmed()
					: item.note;
		}
		issue.time = item.time;
		issue.lat = item.lat;
		issue.lon = item.lon;
		issue.feature_id = item.feature_id;
		issue.plate_id = item.plate_id;
		issues.push_back(issue);
	}
	return issues;
}


bool
GPlatesAppLogic::ReviewListIssueProvider::load(
		const QString &path,
		QString &error,
		QStringList &warnings)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		error = QObject::tr("Cannot read \"%1\": %2.").arg(path, file.errorString());
		return false;
	}
	const QByteArray bytes = file.readAll();
	file.close();

	QString title;
	std::vector<QJsonObject> objects;
	std::vector<QString> labels;

	QJsonParseError parse_error;
	const QJsonDocument document = QJsonDocument::fromJson(bytes, &parse_error);
	const bool is_csv = path.endsWith(".csv", Qt::CaseInsensitive) ||
			(document.isNull() && !bytes.trimmed().startsWith('{') && !bytes.trimmed().startsWith('['));
	if (!is_csv)
	{
		if (document.isNull())
		{
			error = QObject::tr("\"%1\" is not valid JSON: %2 (at offset %3).")
					.arg(QFileInfo(path).fileName(), parse_error.errorString())
					.arg(parse_error.offset);
			return false;
		}

		QJsonArray items;
		if (document.isArray())
		{
			items = document.array();
		}
		else
		{
			const QJsonObject root = document.object();
			title = read_string(root.value("title"));
			if (!root.value("items").isArray())
			{
				error = QObject::tr("\"%1\" has no \"items\" array.").arg(QFileInfo(path).fileName());
				return false;
			}
			items = root.value("items").toArray();
		}
		for (int i = 0; i < items.size(); ++i)
		{
			const QString label = QObject::tr("Item %1").arg(i + 1);
			if (!items[i].isObject())
			{
				warnings << QObject::tr("%1 is not an object - skipped.").arg(label);
				continue;
			}
			objects.push_back(items[i].toObject());
			labels.push_back(label);
		}
	}
	else
	{
		QString text = QString::fromUtf8(bytes);
		if (text.startsWith(QChar(0xFEFF)))
		{
			text.remove(0, 1);
		}
		const std::vector<QStringList> rows = parse_csv(text);
		if (rows.empty())
		{
			error = QObject::tr("\"%1\" is empty.").arg(QFileInfo(path).fileName());
			return false;
		}
		QStringList header;
		for (const QString &column : rows.front())
		{
			header << column.trimmed().toLower();
		}
		if (!header.contains("note") && !header.contains("title"))
		{
			error = QObject::tr("\"%1\" needs a header row with a \"note\" column "
					"(and optionally id, time, lat, lon, feature_id, plate_id, severity).")
					.arg(QFileInfo(path).fileName());
			return false;
		}
		for (std::size_t r = 1; r < rows.size(); ++r)
		{
			QJsonObject object;
			for (int c = 0; c < header.size() && c < rows[r].size(); ++c)
			{
				if (!header[c].isEmpty())
				{
					object[header[c]] = rows[r][c].trimmed();
				}
			}
			objects.push_back(object);
			labels.push_back(QObject::tr("Row %1").arg(r + 1));
		}
		title = QFileInfo(path).completeBaseName();
	}

	std::vector<Item> new_items;
	std::set<QString> ids;
	for (std::size_t i = 0; i < objects.size(); ++i)
	{
		Item item = read_item(objects[i], labels[i], warnings);
		if (item.note.isEmpty() && item.title.isEmpty())
		{
			warnings << QObject::tr("%1 has no \"note\" - skipped.").arg(labels[i]);
			continue;
		}
		if (item.id.isEmpty())
		{
			item.id = QString::number(i + 1);
			warnings << QObject::tr("%1 has no \"id\" - using \"%2\" (verdicts are keyed by id).")
					.arg(labels[i], item.id);
		}
		if (!ids.insert(item.id).second)
		{
			const QString original_id = item.id;
			for (int n = 2; !ids.insert(item.id = QString("%1#%2").arg(original_id).arg(n)).second; ++n)
			{  }
			warnings << QObject::tr("%1: id \"%2\" is used twice - renamed \"%3\".")
					.arg(labels[i], original_id, item.id);
		}
		new_items.push_back(item);
	}

	if (new_items.empty())
	{
		error = QObject::tr("\"%1\" has no review items.").arg(QFileInfo(path).fileName());
		return false;
	}

	// Existing verdicts (kept even for ids not in the list).
	QJsonObject verdicts;
	QFile verdicts_file(verdicts_path_for(path));
	if (verdicts_file.exists())
	{
		if (verdicts_file.open(QIODevice::ReadOnly))
		{
			const QJsonDocument verdicts_document = QJsonDocument::fromJson(verdicts_file.readAll());
			if (verdicts_document.isObject())
			{
				verdicts = verdicts_document.object();
			}
			else
			{
				warnings << QObject::tr("\"%1\" is not a JSON object - existing verdicts ignored "
						"(it will be replaced at the next verdict).")
						.arg(QFileInfo(verdicts_file).fileName());
			}
		}
	}

	d_path = QFileInfo(path).absoluteFilePath();
	d_title = title.isEmpty() ? QFileInfo(path).completeBaseName() : title;
	d_items.swap(new_items);
	d_verdicts = verdicts;
	return true;
}


void
GPlatesAppLogic::ReviewListIssueProvider::close()
{
	d_path.clear();
	d_title.clear();
	d_items.clear();
	d_verdicts = QJsonObject();
}


boost::optional<GPlatesAppLogic::ReviewListIssueProvider::Verdict>
GPlatesAppLogic::ReviewListIssueProvider::get_verdict(
		const QString &id) const
{
	const QJsonValue value = d_verdicts.value(id);
	if (!value.isObject())
	{
		return boost::none;
	}
	const QJsonObject object = value.toObject();
	Verdict verdict;
	verdict.verdict = object.value("verdict").toString();
	verdict.comment = object.value("comment").toString();
	verdict.at = object.value("at").toString();
	if (verdict.verdict != "accept" && verdict.verdict != "reject")
	{
		return boost::none;
	}
	return verdict;
}


unsigned int
GPlatesAppLogic::ReviewListIssueProvider::get_num_reviewed() const
{
	unsigned int num_reviewed = 0;
	for (const Item &item : d_items)
	{
		if (get_verdict(item.id))
		{
			++num_reviewed;
		}
	}
	return num_reviewed;
}


bool
GPlatesAppLogic::ReviewListIssueProvider::set_verdict(
		const QString &id,
		const QString &verdict,
		const QString &comment,
		QString &error)
{
	if (!is_loaded())
	{
		error = QObject::tr("No review list is loaded.");
		return false;
	}
	bool known_id = false;
	for (const Item &item : d_items)
	{
		if (item.id == id)
		{
			known_id = true;
			break;
		}
	}
	if (!known_id)
	{
		error = QObject::tr("The review list has no item \"%1\".").arg(id);
		return false;
	}
	if (!verdict.isEmpty() && verdict != "accept" && verdict != "reject")
	{
		error = QObject::tr("A verdict is \"accept\" or \"reject\" (got \"%1\").").arg(verdict);
		return false;
	}

	QJsonObject verdicts = d_verdicts;
	if (verdict.isEmpty())
	{
		verdicts.remove(id);
	}
	else
	{
		QJsonObject entry;
		entry["verdict"] = verdict;
		entry["comment"] = comment;
		entry["at"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
		verdicts[id] = entry;
	}

	// Write atomically (temporary file, then rename) so a reader never sees half a file.
	const QString verdicts_path = verdicts_path_for(d_path);
	QSaveFile file(verdicts_path);
	if (!file.open(QIODevice::WriteOnly))
	{
		error = QObject::tr("Cannot write \"%1\": %2.").arg(verdicts_path, file.errorString());
		return false;
	}
	file.write(QJsonDocument(verdicts).toJson(QJsonDocument::Indented));
	if (!file.commit())
	{
		error = QObject::tr("Cannot write \"%1\": %2.").arg(verdicts_path, file.errorString());
		return false;
	}

	d_verdicts = verdicts;
	return true;
}


QString
GPlatesAppLogic::ReviewListIssueProvider::verdicts_path_for(
		const QString &list_path)
{
	const QFileInfo info(list_path);
	QString base_name = info.fileName();
	const int dot = base_name.lastIndexOf(QLatin1Char('.'));
	if (dot > 0)
	{
		base_name = base_name.left(dot);
	}
	return info.absoluteDir().filePath(base_name + ".verdicts.json");
}
