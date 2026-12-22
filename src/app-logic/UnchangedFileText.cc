/* $Id$ */

/**
 * \file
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

#include <cctype>
#include <cmath>
#include <vector>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QTemporaryDir>

#include "UnchangedFileText.h"

#include "file-io/ErrorOpeningFileForWritingException.h"
#include "file-io/FeatureCollectionFileFormatRegistry.h"
#include "file-io/FileInfo.h"
#include "file-io/ReadErrorAccumulation.h"

#include "global/GPlatesException.h"


namespace
{
	typedef GPlatesFileIO::FeatureCollectionFileFormat::Registry Registry;

	const QByteArray FEATURE_BEGIN = "<gml:featureMember";
	const QByteArray FEATURE_END = "</gml:featureMember>";

	//! What the feature IDs begin with in the copies that are read for comparison.
	const QByteArray ID_PREFIX = "unchanged-text-check.";


	bool
	read_file(
			const QString &path,
			QByteArray &contents)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
		{
			return false;
		}
		contents = file.readAll();
		return file.error() == QFileDevice::NoError;
	}


	/**
	 * GPML text in features.
	 */
	struct GpmlText
	{
		//! Up to and including the start of the root element.
		QByteArray header;
		//! Each with the white space and comments before it.
		std::vector<QByteArray> features;
		QByteArray trailer;
	};


	bool
	split_gpml(
			const QByteArray &text,
			GpmlText &gpml)
	{
		int begin = static_cast<int>(text.indexOf(FEATURE_BEGIN));
		if (begin <= 0)
		{
			return false;
		}
		int position = static_cast<int>(text.lastIndexOf('>', begin)) + 1;
		if (position <= 0)
		{
			return false;
		}
		gpml.header = text.left(position);
		while (begin >= 0)
		{
			int end = static_cast<int>(text.indexOf(FEATURE_END, begin));
			if (end < 0)
			{
				return false;
			}
			end += static_cast<int>(FEATURE_END.size());
			gpml.features.push_back(text.mid(position, end - position));
			position = end;
			begin = static_cast<int>(text.indexOf(FEATURE_BEGIN, position));
		}
		gpml.trailer = text.mid(position);
		return true;
	}


	QByteArray
	join_gpml(
			const QByteArray &header,
			const std::vector<QByteArray> &features,
			const QByteArray &trailer)
	{
		int size = static_cast<int>(header.size() + trailer.size());
		for (const QByteArray &feature : features)
		{
			size += static_cast<int>(feature.size());
		}
		QByteArray text;
		text.reserve(size);
		text.append(header);
		for (const QByteArray &feature : features)
		{
			text.append(feature);
		}
		text.append(trailer);
		return text;
	}


	//! The text of the first element @a name (with its tags), or an empty text.
	QByteArray
	get_element(
			const QByteArray &feature,
			const QByteArray &name)
	{
		const int begin = static_cast<int>(feature.indexOf("<" + name + ">"));
		const QByteArray end_tag = "</" + name + ">";
		const int end = begin < 0 ? -1 : static_cast<int>(feature.indexOf(end_tag, begin));
		return end < 0 ? QByteArray() : feature.mid(begin, end + end_tag.size() - begin);
	}


	/**
	 * The text of a feature as GPlates writes it, without its revision: a feature that is read from a file
	 * without revisions gets another one each time.
	 */
	QByteArray
	get_key(
			const QByteArray &feature)
	{
		QByteArray key = feature.trimmed();
		const QByteArray revision = get_element(key, "gpml:revision");
		if (!revision.isEmpty())
		{
			key.replace(key.indexOf(revision), revision.size(), QByteArray());
		}
		return key;
	}


	/**
	 * Writes @a feature_collection as GPlates does.
	 */
	bool
	write_as_usual(
			const GPlatesModel::FeatureCollectionHandle::weak_ref &feature_collection,
			const boost::optional<GPlatesFileIO::FeatureCollectionFileFormat::Configuration::shared_ptr_to_const_type> &
					configuration,
			const QString &path,
			Registry &registry,
			QByteArray &text)
	{
		const GPlatesFileIO::File::Reference::non_null_ptr_type file =
				GPlatesFileIO::File::create_file_reference(
						GPlatesFileIO::FileInfo(path), feature_collection, configuration);
		registry.write_feature_collection(*file);
		const bool ok = read_file(path, text);
		QFile::remove(path);
		return ok;
	}


	/**
	 * Reads @a features (with other feature IDs) and writes what was read, as GPlates does.
	 *
	 * Returns false if not all could be read.
	 */
	bool
	read_and_write_as_usual(
			const GpmlText &written,
			const std::vector<QByteArray> &features,
			const QTemporaryDir &temporary_dir,
			Registry &registry,
			std::vector<QByteArray> &written_features)
	{
		const QString path = QDir(temporary_dir.path()).filePath("kept.gpml");
		{
			// The header as it will be in the saved file: it has the version that decides how the rest is read.
			const QByteArray text = GPlatesAppLogic::UnchangedFileText::add_prefix_to_feature_ids(
					join_gpml(written.header, features, written.trailer), ID_PREFIX);
			QFile file(path);
			if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size())
			{
				return false;
			}
		}

		const GPlatesFileIO::File::non_null_ptr_type file =
				GPlatesFileIO::File::create_file(GPlatesFileIO::FileInfo(path));
		GPlatesFileIO::ReadErrorAccumulation read_errors;
		registry.read_feature_collection(file->get_reference(), read_errors);

		QByteArray text;
		if (!write_as_usual(
				file->get_reference().get_feature_collection(),
				boost::none,
				QDir(temporary_dir.path()).filePath("kept_written.gpml"),
				registry,
				text))
		{
			return false;
		}
		text.replace(ID_PREFIX, QByteArray());

		GpmlText gpml;
		if (!split_gpml(text, gpml) || gpml.features.size() != features.size())
		{
			return false;
		}
		written_features.swap(gpml.features);
		return true;
	}


	/**
	 * A feature in its properties (with the identity and the revision).
	 */
	struct FeatureText
	{
		struct Property
		{
			QByteArray name;
			//! There can be several with the same name.
			int index_in_name;
			//! With the white space and comments before it.
			QByteArray text;
		};

		QByteArray header;
		std::vector<Property> properties;
		QByteArray trailer;

		const Property *
		find(
				const Property &property) const
		{
			for (const Property &p : properties)
			{
				if (p.name == property.name && p.index_in_name == property.index_in_name)
				{
					return &p;
				}
			}
			return NULL;
		}
	};


	bool
	split_feature(
			const QByteArray &text,
			FeatureText &feature)
	{
		QHash<QByteArray, int> name_counts;
		int depth = 0;
		int position = 0;  // the end of the last property, or of the header
		int property_begin = -1;
		QByteArray property_name;
		int tag = static_cast<int>(text.indexOf('<'));
		while (tag >= 0)
		{
			if (text.mid(tag, 4) == "<!--")
			{
				const int end = static_cast<int>(text.indexOf("-->", tag));
				if (end < 0)
				{
					return false;
				}
				tag = static_cast<int>(text.indexOf('<', end));
				continue;
			}
			if (text.mid(tag, 2) == "<!" || text.mid(tag, 2) == "<?")
			{
				return false;  // not written by any GPlates
			}
			const int tag_end = static_cast<int>(text.indexOf('>', tag));
			if (tag_end < 0)
			{
				return false;
			}
			if (text.at(tag + 1) == '/')
			{
				--depth;
				if (depth == 2)
				{
					FeatureText::Property property;
					property.name = property_name;
					property.index_in_name = name_counts[property_name]++;
					property.text = text.mid(property_begin, tag_end + 1 - property_begin);
					feature.properties.push_back(property);
					position = tag_end + 1;
				}
				else if (depth < 0)
				{
					return false;
				}
			}
			else
			{
				const bool is_empty_element = text.at(tag_end - 1) == '/';
				if (depth == 1)
				{
					if (position != 0)
					{
						return false;  // two features in one member
					}
					position = tag_end + 1;
					feature.header = text.left(position);
				}
				if (depth == 2)
				{
					int name_end = tag + 1;
					while (name_end < tag_end && !isspace(static_cast<unsigned char>(text.at(name_end))) &&
						text.at(name_end) != '/')
					{
						++name_end;
					}
					property_name = text.mid(tag + 1, name_end - tag - 1);
					property_begin = position;
					if (is_empty_element)
					{
						FeatureText::Property property;
						property.name = property_name;
						property.index_in_name = name_counts[property_name]++;
						property.text = text.mid(property_begin, tag_end + 1 - property_begin);
						feature.properties.push_back(property);
						position = tag_end + 1;
					}
				}
				if (!is_empty_element)
				{
					++depth;
				}
			}
			tag = static_cast<int>(text.indexOf('<', tag_end));
		}
		feature.trailer = text.mid(position);
		return depth == 0 && !feature.properties.empty();
	}


	/**
	 * The text of an edited feature: @a old_text except for the properties that are written in another way now.
	 *
	 * @a old_written is what GPlates writes for @a old_text. Returns an empty text if they do not fit together.
	 */
	QByteArray
	merge_feature(
			const QByteArray &old_text,
			const QByteArray &old_written,
			const QByteArray &new_written)
	{
		FeatureText old_feature, old_written_feature, new_feature;
		if (!split_feature(old_text, old_feature) ||
			!split_feature(old_written, old_written_feature) ||
			!split_feature(new_written, new_feature))
		{
			return QByteArray();
		}

		QByteArray merged = old_feature.header;
		for (const FeatureText::Property &old_property : old_feature.properties)
		{
			const FeatureText::Property *new_property = new_feature.find(old_property);
			if (!new_property)
			{
				continue;  // removed
			}
			const FeatureText::Property *old_written_property = old_written_feature.find(old_property);
			merged.append(old_written_property && old_written_property->text == new_property->text
					? old_property.text : new_property->text);
		}
		for (const FeatureText::Property &new_property : new_feature.properties)
		{
			if (!old_feature.find(new_property))
			{
				merged.append(new_property.text);
			}
		}
		merged.append(old_feature.trailer);
		return merged;
	}


	bool
	keep_gpml_text(
			const QByteArray &old_text,
			const QByteArray &new_text,
			const QTemporaryDir &temporary_dir,
			Registry &registry,
			QByteArray &merged_text)
	{
		GpmlText old_gpml, new_gpml;
		std::vector<QByteArray> old_written;
		if (!split_gpml(old_text, old_gpml) ||
			!split_gpml(new_text, new_gpml) ||
			!read_and_write_as_usual(new_gpml, old_gpml.features, temporary_dir, registry, old_written))
		{
			return false;
		}

		QHash<QByteArray, int> old_by_key;
		QHash<QByteArray, int> old_by_id;
		for (std::size_t f = old_written.size(); f-- != 0; )
		{
			old_by_key.insert(get_key(old_written[f]), static_cast<int>(f));
			const QByteArray id = get_element(old_written[f], "gpml:identity");
			if (!id.isEmpty())
			{
				old_by_id.insert(id, static_cast<int>(f));
			}
		}

		std::vector<QByteArray> features;
		features.reserve(new_gpml.features.size());
		std::vector<std::size_t> edited;  // index of the feature
		std::vector<QByteArray> merged_features;
		bool same_order = (new_gpml.features.size() == old_gpml.features.size());
		for (std::size_t f = 0; f < new_gpml.features.size(); ++f)
		{
			const QByteArray &new_feature = new_gpml.features[f];
			const int same = old_by_key.value(get_key(new_feature), -1);
			if (same >= 0)
			{
				same_order &= (same == static_cast<int>(f));
				features.push_back(old_gpml.features[same]);
				continue;
			}
			same_order = false;
			features.push_back(new_feature);

			const int before = old_by_id.value(get_element(new_feature, "gpml:identity"), -1);
			if (before >= 0)
			{
				const QByteArray merged_feature =
						merge_feature(old_gpml.features[before], old_written[before], new_feature);
				if (!merged_feature.isEmpty())
				{
					edited.push_back(f);
					merged_features.push_back(merged_feature);
				}
			}
		}
		if (same_order)
		{
			merged_text = old_text;
			return true;
		}

		// Edited features keep the text of their other properties, if that reads as it should.
		std::vector<QByteArray> merged_written;
		if (!edited.empty() &&
			read_and_write_as_usual(new_gpml, merged_features, temporary_dir, registry, merged_written))
		{
			for (std::size_t e = 0; e < edited.size(); ++e)
			{
				if (get_key(merged_written[e]) == get_key(new_gpml.features[edited[e]]))
				{
					features[edited[e]] = merged_features[e];
				}
			}
		}

		merged_text = join_gpml(new_gpml.header, features, old_gpml.trailer);
		return true;
	}


	struct RotationLine
	{
		int moving_plate;
		int fixed_plate;
		double time;
		double latitude;
		double longitude;
		double angle;
		QString comment;
	};


	bool
	parse_rotation_line(
			const QByteArray &line,
			RotationLine &rotation)
	{
		static const QRegularExpression EXPRESSION(
				"^\\s*(\\d+)\\s+(\\S+)\\s+(\\S+)\\s+(\\S+)\\s+(\\S+)\\s+(\\d+)(?:\\s+|(?=!)|$)(.*)$");
		const QRegularExpressionMatch match = EXPRESSION.match(QString::fromUtf8(line).trimmed());
		if (!match.hasMatch())
		{
			return false;
		}
		bool ok[6];
		rotation.moving_plate = match.captured(1).toInt(&ok[0]);
		rotation.time = match.captured(2).toDouble(&ok[1]);
		rotation.latitude = match.captured(3).toDouble(&ok[2]);
		rotation.longitude = match.captured(4).toDouble(&ok[3]);
		rotation.angle = match.captured(5).toDouble(&ok[4]);
		rotation.fixed_plate = match.captured(6).toInt(&ok[5]);
		rotation.comment = match.captured(7).trimmed();
		return ok[0] && ok[1] && ok[2] && ok[3] && ok[4] && ok[5];
	}


	bool
	is_same_pole(
			const RotationLine &line1,
			const RotationLine &line2)
	{
		// Four decimals are written.
		const double tolerance = 0.51e-4;

		if (std::fabs(line1.time - line2.time) > tolerance)
		{
			return false;
		}
		if (std::fabs(line1.angle) < tolerance && std::fabs(line2.angle) < tolerance)
		{
			return true;  // no rotation, whatever the pole
		}
		const auto is_same_longitude = [tolerance](double longitude1, double longitude2)
				{
					return std::fabs(std::remainder(longitude1 - longitude2, 360.0)) < tolerance;
				};
		const bool at_pole = std::fabs(std::fabs(line1.latitude) - 90) < tolerance;
		if (std::fabs(line1.latitude - line2.latitude) < tolerance &&
			(at_pole || is_same_longitude(line1.longitude, line2.longitude)) &&
			std::fabs(line1.angle - line2.angle) < tolerance)
		{
			return true;
		}
		// The antipode with the opposite angle.
		return std::fabs(line1.latitude + line2.latitude) < tolerance &&
				(at_pole || is_same_longitude(line1.longitude, line2.longitude + 180)) &&
				std::fabs(line1.angle + line2.angle) < tolerance;
	}


	//! Lines with their line ends.
	std::vector<QByteArray>
	split_lines(
			const QByteArray &text)
	{
		std::vector<QByteArray> lines;
		int begin = 0;
		while (begin < text.size())
		{
			int end = static_cast<int>(text.indexOf('\n', begin));
			end = end < 0 ? static_cast<int>(text.size()) : end + 1;
			lines.push_back(text.mid(begin, end - begin));
			begin = end;
		}
		return lines;
	}
}


QByteArray
GPlatesAppLogic::UnchangedFileText::add_prefix_to_feature_ids(
		const QByteArray &gpml,
		const QByteArray &prefix)
{
	const QByteArray elements[2] = { "<gpml:identity>", "<gpml:targetFeature>" };

	QByteArray result;
	result.reserve(gpml.size() + gpml.size() / 20);
	int copied = 0;
	int next[2] = { static_cast<int>(gpml.indexOf(elements[0])), static_cast<int>(gpml.indexOf(elements[1])) };
	while (next[0] >= 0 || next[1] >= 0)
	{
		const int which = next[1] < 0 || (next[0] >= 0 && next[0] < next[1]) ? 0 : 1;
		int value = next[which] + static_cast<int>(elements[which].size());
		while (value < gpml.size() && isspace(static_cast<unsigned char>(gpml.at(value))))
		{
			++value;
		}
		result.append(gpml.constData() + copied, value - copied);
		result.append(prefix);
		copied = value;
		next[which] = static_cast<int>(gpml.indexOf(elements[which], value));
	}
	result.append(gpml.constData() + copied, static_cast<int>(gpml.size()) - copied);
	return result;
}


QByteArray
GPlatesAppLogic::UnchangedFileText::keep_rotation_lines(
		const QByteArray &old_text,
		const QByteArray &new_text)
{
	const std::vector<QByteArray> old_lines = split_lines(old_text);
	std::vector<RotationLine> old_rotations(old_lines.size());
	// By plates and comment, or by the text of other lines.
	QHash<QString, QList<int> > old_by_key;
	const auto get_rotation_key = [](const RotationLine &rotation)
			{
				return QString("%1 %2 %3").arg(rotation.moving_plate).arg(rotation.fixed_plate).arg(rotation.comment);
			};
	const auto get_text_key = [](const QByteArray &line)
			{
				return "text " + QString::fromUtf8(line).trimmed();
			};
	for (std::size_t l = 0; l < old_lines.size(); ++l)
	{
		old_by_key[parse_rotation_line(old_lines[l], old_rotations[l])
				? get_rotation_key(old_rotations[l])
				: get_text_key(old_lines[l])].append(static_cast<int>(l));
	}

	const QByteArray line_end = old_text.contains("\r\n") ? "\r\n" : "\n";
	QByteArray result;
	result.reserve(new_text.size() + new_text.size() / 4);
	for (const QByteArray &new_line : split_lines(new_text))
	{
		RotationLine new_rotation;
		const bool is_rotation = parse_rotation_line(new_line, new_rotation);
		QByteArray line = new_line;
		const QHash<QString, QList<int> >::iterator old_iter =
				old_by_key.find(is_rotation ? get_rotation_key(new_rotation) : get_text_key(new_line));
		if (old_iter != old_by_key.end())
		{
			QList<int> &candidates = old_iter.value();
			for (int c = 0; c < candidates.size(); ++c)
			{
				if (!is_rotation || is_same_pole(old_rotations[candidates[c]], new_rotation))
				{
					line = old_lines[candidates[c]];
					candidates.removeAt(c);
					break;
				}
			}
		}
		while (line.endsWith('\n') || line.endsWith('\r'))
		{
			line.chop(1);
		}
		result.append(line);
		result.append(line_end);
	}
	// The end of the last line as it was.
	if (!old_text.endsWith('\n') && result.endsWith(line_end))
	{
		result.chop(static_cast<int>(line_end.size()));
	}
	return result;
}


bool
GPlatesAppLogic::UnchangedFileText::write_feature_collection(
		GPlatesFileIO::File::Reference &file_ref,
		GPlatesFileIO::FeatureCollectionFileFormat::Registry &file_format_registry)
{
	const QString path = file_ref.get_file_info().get_qfileinfo().filePath();
	const boost::optional<GPlatesFileIO::FeatureCollectionFileFormat::Format> format =
			file_format_registry.get_file_format(file_ref.get_file_info().get_qfileinfo());
	if (!format ||
		(format.get() != GPlatesFileIO::FeatureCollectionFileFormat::GPML &&
			format.get() != GPlatesFileIO::FeatureCollectionFileFormat::PLATES4_ROTATION))
	{
		return false;
	}

	QByteArray old_text;
	const QTemporaryDir temporary_dir;
	if (!QFileInfo(path).isFile() || !read_file(path, old_text) || old_text.isEmpty() || !temporary_dir.isValid())
	{
		return false;
	}

	QByteArray text;
	try
	{
		QByteArray new_text;
		if (!write_as_usual(
				file_ref.get_feature_collection(),
				file_ref.get_file_configuration(),
				QDir(temporary_dir.path()).filePath("written." + QFileInfo(path).suffix()),
				file_format_registry,
				new_text) ||
			new_text.isEmpty())
		{
			return false;
		}

		if (format.get() == GPlatesFileIO::FeatureCollectionFileFormat::PLATES4_ROTATION)
		{
			text = keep_rotation_lines(old_text, new_text);
		}
		else if (!keep_gpml_text(old_text, new_text, temporary_dir, file_format_registry, text))
		{
			return false;
		}
	}
	// Writing as usual tells the user about anything that is wrong.
	catch (const GPlatesGlobal::Exception &exception)
	{
		qDebug() << "Could not keep unchanged text:" << path << exception;
		return false;
	}
	catch (const std::exception &exception)
	{
		qDebug() << "Could not keep unchanged text:" << path << exception.what();
		return false;
	}

	if (text == old_text)
	{
		return true;
	}

	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(text) != text.size() || !file.flush())
	{
		throw GPlatesFileIO::ErrorOpeningFileForWritingException(GPLATES_EXCEPTION_SOURCE, path);
	}
	return true;
}
