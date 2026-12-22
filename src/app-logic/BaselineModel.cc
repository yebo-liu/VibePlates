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

#include <set>
#include <boost/optional.hpp>
#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

#include "BaselineModel.h"

#include "ApplicationState.h"
#include "FeaturesAtTime.h"
#include "ReconstructContext.h"
#include "ReconstructMethodInterface.h"
#include "ReconstructMethodRegistry.h"
#include "ReconstructParams.h"
#include "ReconstructedFeatureGeometry.h"
#include "ReconstructionTreeCreator.h"
#include "TopologyGeometryType.h"
#include "TopologyInternalUtils.h"
#include "TopologyUtils.h"

#include "file-io/FeatureCollectionFileFormatRegistry.h"
#include "file-io/File.h"
#include "file-io/FileInfo.h"
#include "file-io/ReadErrorAccumulation.h"

#include "global/GPlatesException.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"


namespace
{
	/**
	 * Puts @a prefix before each feature ID, and each reference to one, in GPML text.
	 *
	 * The value starts right after the element name in the files that GPlates, pyGPlates and VibePlates
	 * write; white space before it is allowed for.
	 */
	QByteArray
	add_prefix_to_feature_ids(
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


	/**
	 * Copies GPML file @a path to @a copy_path (not compressed) with prefixed feature IDs.
	 */
	bool
	copy_with_prefixed_feature_ids(
			const QString &path,
			const QString &copy_path,
			const QString &prefix)
	{
		QByteArray gpml;
		if (path.endsWith(".gpmlz", Qt::CaseInsensitive) || path.endsWith(".gz", Qt::CaseInsensitive))
		{
			QProcess gunzip;
			gunzip.start("/usr/bin/gunzip", QStringList() << "-c" << path);
			if (!gunzip.waitForFinished(120000) || gunzip.exitCode() != 0)
			{
				return false;
			}
			gpml = gunzip.readAllStandardOutput();
		}
		else
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly))
			{
				return false;
			}
			gpml = file.readAll();
		}
		if (gpml.isEmpty())
		{
			return false;
		}

		QFile copy(copy_path);
		const QByteArray prefixed = add_prefix_to_feature_ids(gpml, prefix.toUtf8());
		return copy.open(QIODevice::WriteOnly) && copy.write(prefixed) == prefixed.size();
	}
}


struct GPlatesAppLogic::BaselineModel::Impl
{
	Impl() :
		reconstruct_context(reconstruct_method_registry),
		extend_poles(false)
	{  }

	QString id_prefix;

	//! The files own the feature collections.
	std::vector<GPlatesFileIO::File::non_null_ptr_type> files;
	std::vector<GPlatesModel::FeatureCollectionHandle::weak_ref> rotation_collections;

	std::vector<GPlatesModel::FeatureHandle::weak_ref> line_features;
	std::vector<GPlatesModel::FeatureHandle::weak_ref> boundary_features;
	std::vector<GPlatesModel::FeatureHandle::weak_ref> network_features;
	FeaturesAtTime line_features_at_time;
	FeaturesAtTime boundary_features_at_time;
	FeaturesAtTime network_features_at_time;

	ReconstructMethodRegistry reconstruct_method_registry;
	//! Everything that a topology might use as a section.
	ReconstructContext reconstruct_context;

	bool extend_poles;

	// These depend on the anchor plate.
	boost::optional<GPlatesModel::integer_plate_id_type> anchor_plate_id;
	boost::optional<ReconstructionTreeCreator> tree_creator;
	boost::optional<ReconstructContext::context_state_reference_type> reconstruct_context_state;

	void
	set_anchor_plate(
			GPlatesModel::integer_plate_id_type anchor)
	{
		if (anchor_plate_id && anchor_plate_id.get() == anchor)
		{
			return;
		}
		anchor_plate_id = anchor;
		reconstruct_context_state = boost::none;
		tree_creator = create_cached_reconstruction_tree_creator(rotation_collections, extend_poles, anchor, 10);
		reconstruct_context_state = reconstruct_context.create_context_state(
				ReconstructMethodInterface::Context(ReconstructParams(), tree_creator.get()));
	}
};


GPlatesAppLogic::BaselineModel::BaselineModel(
		const QString &name,
		std::unique_ptr<Impl> impl) :
	d_name(name),
	d_impl(std::move(impl))
{
}


GPlatesAppLogic::BaselineModel::~BaselineModel()
{
}


std::shared_ptr<GPlatesAppLogic::BaselineModel>
GPlatesAppLogic::BaselineModel::create(
		const QString &name,
		const std::vector<InputFile> &files,
		bool extend_total_reconstruction_poles_to_distant_past,
		ApplicationState &application_state,
		QStringList &warnings,
		QString &error)
{
	QTemporaryDir temporary_dir;
	if (!temporary_dir.isValid())
	{
		error = QObject::tr("Could not create a temporary folder.");
		return std::shared_ptr<BaselineModel>();
	}

	// Another baseline's features may still be in memory, so each gets a prefix of its own.
	static unsigned int s_num_baselines = 0;

	std::unique_ptr<Impl> impl(new Impl());
	impl->id_prefix = QString("baseline-%1.").arg(++s_num_baselines);
	impl->extend_poles = extend_total_reconstruction_poles_to_distant_past;

	std::vector<GPlatesModel::FeatureHandle::weak_ref> section_features;
	int file_index = 0;
	for (const InputFile &input_file : files)
	{
		const QString file_name = QFileInfo(input_file.path).fileName();
		QString path = input_file.path;
		if (input_file.role != InputFile::ROTATIONS)
		{
			const QString lower_case = file_name.toLower();
			if (!lower_case.endsWith(".gpml") && !lower_case.endsWith(".gpmlz") && !lower_case.endsWith(".gpml.gz"))
			{
				warnings << QObject::tr("%1 is not a GPML file, so it is left out.").arg(file_name);
				continue;
			}
			path = QDir(temporary_dir.path()).filePath(QString("%1.gpml").arg(file_index++));
			if (!copy_with_prefixed_feature_ids(input_file.path, path, impl->id_prefix))
			{
				warnings << QObject::tr("Could not read %1.").arg(input_file.path);
				continue;
			}
		}

		const GPlatesFileIO::File::non_null_ptr_type file =
				GPlatesFileIO::File::create_file(GPlatesFileIO::FileInfo(path));
		try
		{
			GPlatesFileIO::ReadErrorAccumulation read_errors;
			application_state.get_feature_collection_file_format_registry().read_feature_collection(
					file->get_reference(), read_errors);
		}
		catch (const GPlatesGlobal::Exception &exception)
		{
			qWarning() << "Baseline:" << exception;
			warnings << QObject::tr("Could not read %1.").arg(input_file.path);
			continue;
		}
		catch (const std::exception &exception)
		{
			warnings << QObject::tr("Could not read %1: %2").arg(input_file.path, exception.what());
			continue;
		}
		impl->files.push_back(file);

		const GPlatesModel::FeatureCollectionHandle::weak_ref collection =
				file->get_reference().get_feature_collection();
		if (input_file.role == InputFile::ROTATIONS)
		{
			impl->rotation_collections.push_back(collection);
			continue;
		}

		for (const auto &feature : *collection)
		{
			const GPlatesModel::FeatureHandle::weak_ref feature_ref = feature->reference();
			const boost::optional<TopologyGeometry::Type> type = TopologyUtils::get_topological_geometry_type(feature_ref);
			if (!type)
			{
				section_features.push_back(feature_ref);
			}
			else if (input_file.role == InputFile::TOPOLOGIES)
			{
				(type.get() == TopologyGeometry::LINE ? impl->line_features
						: type.get() == TopologyGeometry::BOUNDARY ? impl->boundary_features
						: impl->network_features).push_back(feature_ref);
			}
		}
	}

	if (impl->rotation_collections.empty())
	{
		error = QObject::tr("No rotation file could be read.");
		return std::shared_ptr<BaselineModel>();
	}
	if (impl->boundary_features.empty() && impl->network_features.empty())
	{
		error = QObject::tr("There are no plate polygons or networks in it.");
		return std::shared_ptr<BaselineModel>();
	}

	impl->reconstruct_context.set_features(section_features);

	return std::shared_ptr<BaselineModel>(new BaselineModel(name, std::move(impl)));
}


std::vector<GPlatesAppLogic::TopologyHealthProvider::ResolvedTopologies>
GPlatesAppLogic::BaselineModel::resolve(
		double reconstruction_time,
		GPlatesModel::integer_plate_id_type anchor_plate_id)
{
	d_impl->set_anchor_plate(anchor_plate_id);
	const ReconstructionTreeCreator &tree_creator = d_impl->tree_creator.get();

	const std::vector<GPlatesModel::FeatureHandle::weak_ref> lines =
			d_impl->line_features_at_time.get(d_impl->line_features, reconstruction_time);
	const std::vector<GPlatesModel::FeatureHandle::weak_ref> boundaries =
			d_impl->boundary_features_at_time.get(d_impl->boundary_features, reconstruction_time);
	const std::vector<GPlatesModel::FeatureHandle::weak_ref> networks =
			d_impl->network_features_at_time.get(d_impl->network_features, reconstruction_time);

	// Reconstruct the lines that the topologies of this time use...
	std::set<GPlatesModel::FeatureId> sections_referenced;
	TopologyInternalUtils::find_topological_sections_referenced(
			sections_referenced, lines, TopologyGeometry::LINE, reconstruction_time);
	TopologyInternalUtils::find_topological_sections_referenced(
			sections_referenced, boundaries, TopologyGeometry::BOUNDARY, reconstruction_time);
	TopologyInternalUtils::find_topological_sections_referenced(
			sections_referenced, networks, TopologyGeometry::NETWORK, reconstruction_time);
	std::vector<ReconstructedFeatureGeometry::non_null_ptr_type> reconstructed_sections;
	const ReconstructHandle::type sections_handle =
			d_impl->reconstruct_context.get_reconstructed_topological_sections(
					reconstructed_sections, sections_referenced,
					d_impl->reconstruct_context_state.get(), reconstruction_time);

	// ...then resolve lines, then the polygons and networks that use both.
	std::vector<ReconstructHandle::type> section_handles(1, sections_handle);

	TopologyHealthProvider::ResolvedTopologies geometries;
	const ReconstructHandle::type lines_handle = TopologyUtils::resolve_topological_lines(
			geometries.lines, lines, tree_creator, reconstruction_time, section_handles);
	section_handles.push_back(lines_handle);
	geometries.reconstruct_handles.push_back(TopologyUtils::resolve_topological_boundaries(
			geometries.boundaries, boundaries, tree_creator, reconstruction_time, section_handles));
	geometries.reconstruct_handles.push_back(lines_handle);
	geometries.topological_features = boundaries;
	geometries.topological_features.insert(geometries.topological_features.end(), lines.begin(), lines.end());

	std::vector<TopologyHealthProvider::ResolvedTopologies> resolved(1, geometries);
	if (!networks.empty())
	{
		TopologyHealthProvider::ResolvedTopologies resolved_networks;
		resolved_networks.is_network_layer = true;
		resolved_networks.reconstruct_handles.push_back(TopologyUtils::resolve_topological_networks(
				resolved_networks.networks, reconstruction_time, networks, section_handles));
		resolved_networks.topological_features = networks;
		resolved.push_back(resolved_networks);
	}
	return resolved;
}


GPlatesAppLogic::ReconstructionTree::non_null_ptr_to_const_type
GPlatesAppLogic::BaselineModel::get_reconstruction_tree(
		double reconstruction_time,
		GPlatesModel::integer_plate_id_type anchor_plate_id)
{
	d_impl->set_anchor_plate(anchor_plate_id);
	return d_impl->tree_creator->get_reconstruction_tree(reconstruction_time);
}


QString
GPlatesAppLogic::BaselineModel::get_original_id(
		const QString &text) const
{
	return QString(text).remove(d_impl->id_prefix);
}
