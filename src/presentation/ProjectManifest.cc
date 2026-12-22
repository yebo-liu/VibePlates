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

#include <cmath>
#include <cstddef>
#include <cctype>
#include <map>
#include <vector>
#include <boost/optional.hpp>
#include <boost/shared_ptr.hpp>
#include <boost/weak_ptr.hpp>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>
#include <QVariant>

#include "ProjectManifest.h"

#include "Application.h"
#include "PlateVelocityField.h"
#include "RasterVisualLayerParams.h"
#include "ReconstructVisualLayerParams.h"
#include "SessionManagement.h"
#include "TopologyGeometryVisualLayerParams.h"
#include "TopologyNetworkVisualLayerParams.h"
#include "TpwVisualLayerParams.h"
#include "VelocityFieldCalculatorVisualLayerParams.h"
#include "ViewState.h"
#include "VisualLayer.h"
#include "VisualLayerParams.h"
#include "VisualLayerParamsVisitor.h"
#include "VisualLayers.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/FeatureCollectionFileIO.h"
#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/ReconstructGraph.h"

#include "gui/Dialogs.h"
#include "gui/DrawStyleAdapters.h"
#include "gui/DrawStyleManager.h"
#include "gui/PythonConfiguration.h"

#include "property-values/GeoTimeInstant.h"

#include "qt-widgets/DrawStyleDialog.h"
#include "qt-widgets/ViewportWindow.h"


namespace GPlatesPresentation
{
	namespace
	{
		const QString MANIFEST_FORMAT_ID = "vibeplates-project";
		const int MANIFEST_FORMAT_VERSION = 1;


		//
		// Layer type <-> manifest string.
		//

		const std::map<GPlatesAppLogic::LayerTaskType::Type, QString> &
		get_layer_type_string_map()
		{
			static std::map<GPlatesAppLogic::LayerTaskType::Type, QString> map;
			if (map.empty())
			{
				map[GPlatesAppLogic::LayerTaskType::RECONSTRUCTION] = "RECONSTRUCTION";
				map[GPlatesAppLogic::LayerTaskType::RECONSTRUCT] = "RECONSTRUCT";
				map[GPlatesAppLogic::LayerTaskType::RASTER] = "RASTER";
				map[GPlatesAppLogic::LayerTaskType::SCALAR_FIELD_3D] = "SCALAR_FIELD_3D";
				map[GPlatesAppLogic::LayerTaskType::TOPOLOGY_GEOMETRY_RESOLVER] = "TOPOLOGY_GEOMETRY_RESOLVER";
				map[GPlatesAppLogic::LayerTaskType::TOPOLOGY_NETWORK_RESOLVER] = "TOPOLOGY_NETWORK_RESOLVER";
				map[GPlatesAppLogic::LayerTaskType::VELOCITY_FIELD_CALCULATOR] = "VELOCITY_FIELD_CALCULATOR";
				map[GPlatesAppLogic::LayerTaskType::CO_REGISTRATION] = "CO_REGISTRATION";
				map[GPlatesAppLogic::LayerTaskType::RECONSTRUCT_SCALAR_COVERAGE] = "RECONSTRUCT_SCALAR_COVERAGE";
				map[GPlatesAppLogic::LayerTaskType::TRUE_POLAR_WANDER] = "TRUE_POLAR_WANDER";
			}
			return map;
		}

		QString
		layer_type_to_string(
				GPlatesAppLogic::LayerTaskType::Type type)
		{
			const std::map<GPlatesAppLogic::LayerTaskType::Type, QString> &map = get_layer_type_string_map();
			std::map<GPlatesAppLogic::LayerTaskType::Type, QString>::const_iterator iter = map.find(type);
			return iter != map.end() ? iter->second : QString("UNKNOWN");
		}

		boost::optional<GPlatesAppLogic::LayerTaskType::Type>
		layer_type_from_string(
				const QString &type_string)
		{
			for (const auto &entry : get_layer_type_string_map())
			{
				if (type_string.compare(entry.second, Qt::CaseInsensitive) == 0)
				{
					return entry.first;
				}
			}
			return boost::none;
		}

		QString
		get_valid_layer_type_strings()
		{
			QStringList types;
			for (const auto &entry : get_layer_type_string_map())
			{
				types.push_back(entry.second);
			}
			return types.join(", ");
		}


		//
		// Small enum <-> string helpers for type-specific rendering options.
		//

		QString
		vgp_visibility_to_string(
				ReconstructVisualLayerParams::VGPVisibilitySetting setting)
		{
			switch (setting)
			{
			case ReconstructVisualLayerParams::TIME_WINDOW:
				return "TIME_WINDOW";
			case ReconstructVisualLayerParams::DELTA_T_AROUND_AGE:
				return "DELTA_T_AROUND_AGE";
			case ReconstructVisualLayerParams::ALWAYS_VISIBLE:
			default:
				return "ALWAYS_VISIBLE";
			}
		}

		boost::optional<ReconstructVisualLayerParams::VGPVisibilitySetting>
		vgp_visibility_from_string(
				const QString &value)
		{
			if (value.compare("ALWAYS_VISIBLE", Qt::CaseInsensitive) == 0)
			{
				return ReconstructVisualLayerParams::ALWAYS_VISIBLE;
			}
			if (value.compare("TIME_WINDOW", Qt::CaseInsensitive) == 0)
			{
				return ReconstructVisualLayerParams::TIME_WINDOW;
			}
			if (value.compare("DELTA_T_AROUND_AGE", Qt::CaseInsensitive) == 0)
			{
				return ReconstructVisualLayerParams::DELTA_T_AROUND_AGE;
			}
			return boost::none;
		}

		QString
		triangulation_colour_mode_to_string(
				TopologyNetworkVisualLayerParams::TriangulationColourMode mode)
		{
			switch (mode)
			{
			case TopologyNetworkVisualLayerParams::TRIANGULATION_COLOUR_DILATATION_STRAIN_RATE:
				return "DILATATION_STRAIN_RATE";
			case TopologyNetworkVisualLayerParams::TRIANGULATION_COLOUR_SECOND_INVARIANT_STRAIN_RATE:
				return "SECOND_INVARIANT_STRAIN_RATE";
			case TopologyNetworkVisualLayerParams::TRIANGULATION_COLOUR_STRAIN_RATE_STYLE:
				return "STRAIN_RATE_STYLE";
			case TopologyNetworkVisualLayerParams::TRIANGULATION_COLOUR_DRAW_STYLE:
			default:
				return "DRAW_STYLE";
			}
		}

		boost::optional<TopologyNetworkVisualLayerParams::TriangulationColourMode>
		triangulation_colour_mode_from_string(
				const QString &value)
		{
			if (value.compare("DRAW_STYLE", Qt::CaseInsensitive) == 0)
			{
				return TopologyNetworkVisualLayerParams::TRIANGULATION_COLOUR_DRAW_STYLE;
			}
			if (value.compare("DILATATION_STRAIN_RATE", Qt::CaseInsensitive) == 0)
			{
				return TopologyNetworkVisualLayerParams::TRIANGULATION_COLOUR_DILATATION_STRAIN_RATE;
			}
			if (value.compare("SECOND_INVARIANT_STRAIN_RATE", Qt::CaseInsensitive) == 0)
			{
				return TopologyNetworkVisualLayerParams::TRIANGULATION_COLOUR_SECOND_INVARIANT_STRAIN_RATE;
			}
			if (value.compare("STRAIN_RATE_STYLE", Qt::CaseInsensitive) == 0)
			{
				return TopologyNetworkVisualLayerParams::TRIANGULATION_COLOUR_STRAIN_RATE_STYLE;
			}
			return boost::none;
		}

		QString
		triangulation_draw_mode_to_string(
				TopologyNetworkVisualLayerParams::TriangulationDrawMode mode)
		{
			switch (mode)
			{
			case TopologyNetworkVisualLayerParams::TRIANGULATION_DRAW_MESH:
				return "MESH";
			case TopologyNetworkVisualLayerParams::TRIANGULATION_DRAW_FILL:
				return "FILL";
			case TopologyNetworkVisualLayerParams::TRIANGULATION_DRAW_NONE:
			default:
				return "NONE";
			}
		}

		boost::optional<TopologyNetworkVisualLayerParams::TriangulationDrawMode>
		triangulation_draw_mode_from_string(
				const QString &value)
		{
			if (value.compare("NONE", Qt::CaseInsensitive) == 0)
			{
				return TopologyNetworkVisualLayerParams::TRIANGULATION_DRAW_NONE;
			}
			if (value.compare("MESH", Qt::CaseInsensitive) == 0)
			{
				return TopologyNetworkVisualLayerParams::TRIANGULATION_DRAW_MESH;
			}
			if (value.compare("FILL", Qt::CaseInsensitive) == 0)
			{
				return TopologyNetworkVisualLayerParams::TRIANGULATION_DRAW_FILL;
			}
			return boost::none;
		}


		//
		// Manifest keys recognised on a layer entry, used to warn about typos.
		//

		QSet<QString>
		get_common_layer_keys()
		{
			return QSet<QString>{"file", "type", "name", "visible", "enabled", "style"};
		}

		QSet<QString>
		get_layer_param_keys(
				GPlatesAppLogic::LayerTaskType::Type type)
		{
			switch (type)
			{
			case GPlatesAppLogic::LayerTaskType::RECONSTRUCTION:
				return QSet<QString>{"rotation_files", "default_reconstruction_tree"};

			case GPlatesAppLogic::LayerTaskType::RASTER:
				return QSet<QString>{"opacity", "intensity", "surface_relief_scale"};

			case GPlatesAppLogic::LayerTaskType::RECONSTRUCT:
				return QSet<QString>{
						"fill_polygons", "fill_polylines", "fill_opacity", "fill_intensity",
						"vgp_visibility_setting", "vgp_earliest_time", "vgp_latest_time",
						"vgp_delta_t", "vgp_draw_circular_error"};

			case GPlatesAppLogic::LayerTaskType::TOPOLOGY_GEOMETRY_RESOLVER:
				return QSet<QString>{"fill_polygons", "fill_opacity", "fill_intensity"};

			case GPlatesAppLogic::LayerTaskType::TOPOLOGY_NETWORK_RESOLVER:
				return QSet<QString>{
						"fill_rigid_blocks", "fill_opacity", "fill_intensity",
						"show_segment_velocity", "triangulation_colour_mode", "triangulation_draw_mode"};

			case GPlatesAppLogic::LayerTaskType::VELOCITY_FIELD_CALCULATOR:
				return QSet<QString>{"arrow_body_scale", "arrowhead_scale", "arrow_spacing"};

			case GPlatesAppLogic::LayerTaskType::TRUE_POLAR_WANDER:
				return QSet<QString>{"pole_point_size", "axis_line_width"};

			default:
				return QSet<QString>();
			}
		}


		//
		// Path handling.
		//

		QString
		resolve_manifest_path(
				const QString &path_in_manifest,
				const QDir &manifest_dir)
		{
			QString path = path_in_manifest;
			if (path.startsWith("~/"))
			{
				path = QDir::homePath() + path.mid(1);
			}

			QFileInfo file_info(path);
			if (file_info.isRelative())
			{
				file_info.setFile(manifest_dir, path);
			}

			return QDir::cleanPath(file_info.absoluteFilePath());
		}

		/**
		 * Returns the path to write into a manifest: relative to the manifest directory if the
		 * file lives underneath it, otherwise the absolute path.
		 */
		QString
		make_manifest_path(
				const QString &absolute_path,
				const QDir &manifest_dir)
		{
			const QString relative = manifest_dir.relativeFilePath(absolute_path);
			if (!relative.isEmpty() &&
				!relative.startsWith("..") &&
				QFileInfo(relative).isRelative())
			{
				return relative;
			}
			return absolute_path;
		}

		/**
		 * Absolute paths of all files connected to the layer's main input channel, in connection
		 * order. Usually one file; a reconstruction tree layer can combine several rotation files.
		 */
		QStringList
		get_layer_main_input_file_paths(
				const GPlatesAppLogic::Layer &layer)
		{
			QStringList file_paths;
			if (!layer.is_valid())
			{
				return file_paths;
			}

			const std::vector<GPlatesAppLogic::Layer::InputConnection> main_inputs =
					layer.get_channel_inputs(
							layer.get_main_input_feature_collection_channel());
			for (const GPlatesAppLogic::Layer::InputConnection &input_connection : main_inputs)
			{
				boost::optional<GPlatesAppLogic::Layer::InputFile> input_file =
						input_connection.get_input_file();
				if (input_file)
				{
					const QString file_path = input_file->get_file().get_file().get_file_info()
							.get_qfileinfo().absoluteFilePath();
					if (!file_path.isEmpty())
					{
						file_paths.push_back(QDir::cleanPath(file_path));
					}
				}
			}

			return file_paths;
		}

		/**
		 * Absolute path of the (first) file connected to the layer's main input channel,
		 * or an empty string if the layer has no file input (eg, a TPW layer).
		 */
		QString
		get_layer_main_input_file_path(
				const GPlatesAppLogic::Layer &layer)
		{
			const QStringList file_paths = get_layer_main_input_file_paths(layer);
			return file_paths.isEmpty() ? QString() : file_paths.front();
		}


		bool
		contains_path(
				const QStringList &paths,
				const QString &path)
		{
			for (const QString &p : paths)
			{
				if (p.compare(path, Qt::CaseInsensitive) == 0)
				{
					return true;
				}
			}
			return false;
		}


		/**
		 * Applies the "rotation_files" and "default_reconstruction_tree" keys of RECONSTRUCTION
		 * layer entries.
		 *
		 * GPlates auto-creates one reconstruction tree layer per rotation file, and each new one
		 * becomes the default tree - so when a model has several rotation files only the last one
		 * loaded would drive the reconstruction. "rotation_files" connects every listed rotation
		 * file to the entry's layer (and removes the single-file tree layers auto-created for
		 * them); "default_reconstruction_tree": true selects the tree that other layers use.
		 * If no entry sets the default explicitly, the first combined tree becomes the default.
		 */
		void
		apply_reconstruction_tree_entries(
				const QJsonObject &root,
				const QMap<QString, QString> &manifest_path_to_absolute,
				const QDir &manifest_dir,
				GPlatesAppLogic::ApplicationState &application_state,
				QStringList &warnings)
		{
			if (!root.value("layers").isArray())
			{
				return;
			}

			GPlatesAppLogic::ReconstructGraph &reconstruct_graph = application_state.get_reconstruct_graph();
			const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
					application_state.get_feature_collection_file_state().get_loaded_files();

			const auto resolve = [&](const QString &path_as_written) -> QString
			{
				return manifest_path_to_absolute.contains(path_as_written)
						? manifest_path_to_absolute.value(path_as_written)
						: resolve_manifest_path(path_as_written, manifest_dir);
			};

			GPlatesAppLogic::Layer explicit_default_tree;
			GPlatesAppLogic::Layer first_combined_tree;
			std::vector<GPlatesAppLogic::Layer> layers_to_remove;

			const QJsonArray layers_json = root.value("layers").toArray();
			for (int n = 0; n < layers_json.size(); ++n)
			{
				const QJsonObject layer_json = layers_json.at(n).toObject();
				if (layer_json.value("type").toString().compare("RECONSTRUCTION", Qt::CaseInsensitive) != 0 ||
					(!layer_json.contains("rotation_files") && !layer_json.contains("default_reconstruction_tree")))
				{
					continue;
				}
				const QString entry_description = QString("layers[%1]").arg(n);

				if (!layer_json.value("file").isString())
				{
					warnings.push_back(entry_description +
							": 'rotation_files'/'default_reconstruction_tree' need a 'file' naming the "
							"tree's first rotation file - ignored.");
					continue;
				}
				const QString tree_file_path = resolve(layer_json.value("file").toString());

				// Find the reconstruction tree layer fed by the entry's file.
				GPlatesAppLogic::Layer tree_layer;
				for (GPlatesAppLogic::Layer layer : reconstruct_graph)
				{
					if (layer.is_valid() &&
						layer.get_type() == GPlatesAppLogic::LayerTaskType::RECONSTRUCTION &&
						contains_path(get_layer_main_input_file_paths(layer), tree_file_path))
					{
						tree_layer = layer;
						break;
					}
				}
				if (!tree_layer.is_valid())
				{
					warnings.push_back(entry_description +
							": no reconstruction tree layer is fed by '" + layer_json.value("file").toString() +
							"' (is it listed in 'files' and does it contain rotations?) - entry ignored.");
					continue;
				}

				if (layer_json.contains("rotation_files"))
				{
					if (!layer_json.value("rotation_files").isArray())
					{
						warnings.push_back(entry_description +
								": 'rotation_files' must be an array of paths (as written in 'files') - ignored.");
					}
					else
					{
						const QJsonArray rotation_files_json = layer_json.value("rotation_files").toArray();
						for (const QJsonValue &rotation_file_value : rotation_files_json)
						{
							const QString rotation_file_path = resolve(rotation_file_value.toString());
							if (contains_path(get_layer_main_input_file_paths(tree_layer), rotation_file_path))
							{
								continue;  // Already feeds this tree (eg, the entry's own 'file').
							}

							boost::optional<GPlatesAppLogic::FeatureCollectionFileState::file_reference> rotation_file_ref;
							for (const auto &file_ref : loaded_files)
							{
								if (QDir::cleanPath(file_ref.get_file().get_file_info().get_qfileinfo().absoluteFilePath())
										.compare(rotation_file_path, Qt::CaseInsensitive) == 0)
								{
									rotation_file_ref = file_ref;
									break;
								}
							}
							if (!rotation_file_ref)
							{
								warnings.push_back(entry_description +
										": rotation file '" + rotation_file_value.toString() +
										"' is not loaded (list it in 'files') - not added to the tree.");
								continue;
							}

							// The single-file tree layer GPlates auto-created for this rotation file is
							// now redundant - remove it so it can't become the default tree.
							for (GPlatesAppLogic::Layer layer : reconstruct_graph)
							{
								if (layer.is_valid() &&
									!(layer == tree_layer) &&
									layer.get_type() == GPlatesAppLogic::LayerTaskType::RECONSTRUCTION)
								{
									const QStringList layer_files = get_layer_main_input_file_paths(layer);
									if (layer_files.size() == 1 &&
										layer_files.front().compare(rotation_file_path, Qt::CaseInsensitive) == 0)
									{
										layers_to_remove.push_back(layer);
									}
								}
							}

							tree_layer.connect_input_to_file(
									reconstruct_graph.get_input_file(rotation_file_ref.get()),
									tree_layer.get_main_input_feature_collection_channel());
						}

						if (!first_combined_tree.is_valid())
						{
							first_combined_tree = tree_layer;
						}
					}
				}

				if (layer_json.contains("default_reconstruction_tree"))
				{
					if (!layer_json.value("default_reconstruction_tree").isBool())
					{
						warnings.push_back(entry_description +
								": 'default_reconstruction_tree' should be true or false - ignored.");
					}
					else if (layer_json.value("default_reconstruction_tree").toBool())
					{
						explicit_default_tree = tree_layer;
					}
				}
			}

			// Choose the default tree before removing layers (so the removals can't leave
			// GPlates without a default).
			if (explicit_default_tree.is_valid())
			{
				reconstruct_graph.set_default_reconstruction_tree_layer(explicit_default_tree);
			}
			else if (first_combined_tree.is_valid())
			{
				reconstruct_graph.set_default_reconstruction_tree_layer(first_combined_tree);
			}

			if (!layers_to_remove.empty())
			{
				GPlatesAppLogic::ReconstructGraph::AddOrRemoveLayersGroup remove_layers_group(reconstruct_graph);
				remove_layers_group.begin_add_or_remove_layers();
				for (const GPlatesAppLogic::Layer &layer : layers_to_remove)
				{
					if (layer.is_valid())
					{
						reconstruct_graph.remove_layer(layer);
					}
				}
				remove_layers_group.end_add_or_remove_layers();
			}
		}


		//
		// Draw style (colouring) save/apply.
		//

		QMap<QString, QString>
		get_style_configuration_map(
				const GPlatesGui::Configuration &configuration)
		{
			QMap<QString, QString> map;
			const std::vector<QString> cfg_item_names = configuration.all_cfg_item_names();
			for (const QString &cfg_item_name : cfg_item_names)
			{
				const GPlatesGui::ConfigurationItem *cfg_item = configuration.get(cfg_item_name);
				if (cfg_item)
				{
					map.insert(cfg_item_name, cfg_item->value().toString());
				}
			}
			return map;
		}

		/**
		 * Returns a JSON description of the layer's draw style, or an empty object if the
		 * layer uses the default style (in which case nothing needs saving).
		 */
		QJsonObject
		save_draw_style_json(
				const VisualLayerParams &visual_layer_params)
		{
			QJsonObject style_json;

			const GPlatesGui::StyleAdapter *draw_style = visual_layer_params.style_adapter();
			GPlatesGui::DrawStyleManager *draw_style_manager = GPlatesGui::DrawStyleManager::instance();
			if (draw_style == NULL ||
				draw_style == draw_style_manager->default_style())
			{
				return style_json;
			}

			style_json["category"] = draw_style->catagory().name();
			style_json["name"] = draw_style->name();

			const QMap<QString, QString> cfg_map = get_style_configuration_map(draw_style->configuration());
			if (!cfg_map.isEmpty())
			{
				QJsonObject cfg_json;
				for (QMap<QString, QString>::const_iterator iter = cfg_map.begin(); iter != cfg_map.end(); ++iter)
				{
					cfg_json[iter.key()] = iter.value();
				}
				style_json["config"] = cfg_json;
			}

			return style_json;
		}

		/**
		 * Return the draw style name with any integer suffix (eg, "_1") removed.
		 */
		QString
		get_draw_style_base_name(
				const QString &draw_style_name)
		{
			static const QRegularExpression DRAW_STYLE_NAME_VARIANT_REGEXP("^(.*)_\\d+$");
			const QRegularExpressionMatch match = DRAW_STYLE_NAME_VARIANT_REGEXP.match(draw_style_name);
			if (match.hasMatch())
			{
				return match.captured(1);
			}
			return draw_style_name;
		}

		QString
		get_unique_draw_style_name(
				const QString &requested_name,
				const GPlatesGui::DrawStyleManager::StyleContainer &styles)
		{
			const QString base_name = get_draw_style_base_name(requested_name);

			for (unsigned int index = 0; true; ++index)
			{
				const QString candidate = (index == 0)
						? base_name
						: QString(base_name + "_%1").arg(index);

				bool exists = false;
				for (const GPlatesGui::StyleAdapter *style : styles)
				{
					if (style->name() == candidate)
					{
						exists = true;
						break;
					}
				}
				if (!exists)
				{
					return candidate;
				}
			}
		}

		/**
		 * Finds (or creates from the category's template) a draw style matching the manifest
		 * description and sets it on the layer.
		 *
		 * The style value can be a string "Category" or "Category/StyleName", or an object
		 * {"category": ..., "name": ..., "config": {...}}.
		 */
		void
		apply_draw_style_json(
				const QJsonValue &style_value,
				const boost::shared_ptr<VisualLayer> &visual_layer,
				const QString &entry_description,
				QStringList &warnings)
		{
			QString category_name;
			QString style_name;
			QMap<QString, QString> requested_cfg;
			bool have_requested_cfg = false;

			if (style_value.isString())
			{
				const QString style_string = style_value.toString();
				const int slash_index = style_string.indexOf('/');
				if (slash_index >= 0)
				{
					category_name = style_string.left(slash_index).trimmed();
					style_name = style_string.mid(slash_index + 1).trimmed();
				}
				else
				{
					category_name = style_string.trimmed();
				}
			}
			else if (style_value.isObject())
			{
				const QJsonObject style_json = style_value.toObject();
				category_name = style_json.value("category").toString();
				style_name = style_json.value("name").toString();
				if (style_json.contains("config") && style_json.value("config").isObject())
				{
					const QJsonObject cfg_json = style_json.value("config").toObject();
					for (const QString &key : cfg_json.keys())
					{
						requested_cfg.insert(key, cfg_json.value(key).toVariant().toString());
					}
					have_requested_cfg = true;
				}
			}
			else
			{
				warnings.push_back(entry_description +
						": 'style' must be a string (\"Category\" or \"Category/StyleName\") or an object "
						"{\"category\", \"name\", \"config\"} - ignored.");
				return;
			}

			if (category_name.isEmpty())
			{
				warnings.push_back(entry_description + ": 'style' is missing a category name - ignored.");
				return;
			}

			GPlatesGui::DrawStyleManager *draw_style_manager = GPlatesGui::DrawStyleManager::instance();

			const GPlatesGui::StyleCategory *style_category = draw_style_manager->get_catagory(category_name);
			if (style_category == NULL)
			{
				warnings.push_back(entry_description +
						": unknown draw style category '" + category_name +
						"' (see Layers > Draw Style dialog for valid category names) - style ignored.");
				return;
			}

			GPlatesGui::DrawStyleManager::StyleContainer styles =
					draw_style_manager->get_styles(*style_category);

			// If no style name was given then look for a style named after the category,
			// otherwise fall back to the first style in the category.
			if (style_name.isEmpty())
			{
				style_name = category_name;
				bool found = false;
				for (const GPlatesGui::StyleAdapter *style : styles)
				{
					if (style->name() == style_name)
					{
						found = true;
						break;
					}
				}
				if (!found && !styles.empty())
				{
					style_name = styles.front()->name();
				}
			}

			const QString style_base_name = get_draw_style_base_name(style_name);

			const GPlatesGui::StyleAdapter *chosen_style = NULL;

			// First preference: a style whose (base) name matches and, if a configuration was
			// requested, whose configuration values also match.
			for (GPlatesGui::StyleAdapter *style : styles)
			{
				if (get_draw_style_base_name(style->name()) != style_base_name)
				{
					continue;
				}

				if (have_requested_cfg)
				{
					if (get_style_configuration_map(style->configuration()) == requested_cfg)
					{
						chosen_style = style;
						break;
					}
				}
				else
				{
					chosen_style = style;
					if (style->name() == style_name)
					{
						break;
					}
				}
			}

			// If a specific configuration was requested but no existing style matches it,
			// create a new style from the category's template (like project restore does).
			if (chosen_style == NULL && have_requested_cfg)
			{
				const GPlatesGui::StyleAdapter *template_style =
						draw_style_manager->get_template_style(*style_category);
				if (template_style != NULL)
				{
					const QMap<QString, QString> template_cfg =
							get_style_configuration_map(template_style->configuration());

					// The template is only usable if it has the same configuration item names.
					if (QSet<QString>(template_cfg.keyBegin(), template_cfg.keyEnd()) ==
						QSet<QString>(requested_cfg.keyBegin(), requested_cfg.keyEnd()))
					{
						GPlatesGui::StyleAdapter *new_style = template_style->deep_clone();
						if (new_style != NULL)
						{
							new_style->set_name(get_unique_draw_style_name(style_name, styles));

							GPlatesGui::Configuration &new_style_cfg = new_style->configuration();
							bool set_all_cfg_items = true;
							for (QMap<QString, QString>::const_iterator iter = requested_cfg.begin();
								iter != requested_cfg.end();
								++iter)
							{
								GPlatesGui::ConfigurationItem *cfg_item = new_style_cfg.get(iter.key());
								if (cfg_item == NULL)
								{
									set_all_cfg_items = false;
									break;
								}
								cfg_item->set_value(QVariant(iter.value()));
							}

							if (set_all_cfg_items)
							{
								// Transfers ownership to the draw style manager.
								draw_style_manager->register_style(new_style);
								chosen_style = new_style;
							}
							else
							{
								delete new_style;
							}
						}
					}
				}

				if (chosen_style == NULL)
				{
					warnings.push_back(entry_description +
							": could not create draw style '" + category_name + "/" + style_name +
							"' with the requested config (item names don't match the category's "
							"configuration items) - style ignored.");
					return;
				}
			}

			if (chosen_style == NULL)
			{
				warnings.push_back(entry_description +
						": no draw style named '" + style_name + "' in category '" + category_name +
						"' (see Layers > Draw Style dialog for valid names) - style ignored.");
				return;
			}

			//
			// Set the draw style on the layer.
			//
			// NOTE: Like the project/session restore code, we set the style via DrawStyleDialog
			// (instead of directly on the visual layer params) because DrawStyleDialog otherwise
			// clobbers the style with its own GUI state when it is next opened.
			//
			GPlatesQtWidgets::DrawStyleDialog &draw_style_dialog =
					Application::instance().get_main_window().dialogs().draw_style_dialog();
			draw_style_dialog.reset(boost::weak_ptr<VisualLayer>(visual_layer), chosen_style);
		}


		//
		// Type-specific rendering options: session -> JSON.
		//

		class SaveManifestParamsVisitor :
				public ConstVisualLayerParamsVisitor
		{
		public:

			QJsonObject json;

			virtual
			void
			visit_raster_visual_layer_params(
					raster_visual_layer_params_type &params)
			{
				json["opacity"] = params.get_opacity();
				json["intensity"] = params.get_intensity();
				json["surface_relief_scale"] = params.get_surface_relief_scale();
			}

			virtual
			void
			visit_reconstruct_visual_layer_params(
					reconstruct_visual_layer_params_type &params)
			{
				json["fill_polygons"] = params.get_fill_polygons();
				json["fill_polylines"] = params.get_fill_polylines();
				json["fill_opacity"] = params.get_fill_opacity();
				json["fill_intensity"] = params.get_fill_intensity();

				json["vgp_visibility_setting"] = vgp_visibility_to_string(params.get_vgp_visibility_setting());
				if (params.get_vgp_earliest_time().is_real())
				{
					json["vgp_earliest_time"] = params.get_vgp_earliest_time().value();
				}
				if (params.get_vgp_latest_time().is_real())
				{
					json["vgp_latest_time"] = params.get_vgp_latest_time().value();
				}
				json["vgp_delta_t"] = params.get_vgp_delta_t();
				json["vgp_draw_circular_error"] = params.get_vgp_draw_circular_error();
			}

			virtual
			void
			visit_topology_geometry_visual_layer_params(
					topology_geometry_visual_layer_params_type &params)
			{
				json["fill_polygons"] = params.get_fill_polygons();
				json["fill_opacity"] = params.get_fill_opacity();
				json["fill_intensity"] = params.get_fill_intensity();
			}

			virtual
			void
			visit_topology_network_visual_layer_params(
					topology_network_visual_layer_params_type &params)
			{
				json["fill_rigid_blocks"] = params.get_fill_rigid_blocks();
				json["fill_opacity"] = params.get_fill_opacity();
				json["fill_intensity"] = params.get_fill_intensity();
				json["show_segment_velocity"] = params.show_segment_velocity();
				json["triangulation_colour_mode"] =
						triangulation_colour_mode_to_string(params.get_triangulation_colour_mode());
				json["triangulation_draw_mode"] =
						triangulation_draw_mode_to_string(params.get_triangulation_draw_mode());
			}

			virtual
			void
			visit_tpw_visual_layer_params(
					tpw_visual_layer_params_type &params)
			{
				json["pole_point_size"] = static_cast<double>(params.get_pole_point_size());
				json["axis_line_width"] = static_cast<double>(params.get_axis_line_width());
			}

			virtual
			void
			visit_velocity_field_calculator_visual_layer_params(
					velocity_field_calculator_visual_layer_params_type &params)
			{
				json["arrow_body_scale"] = static_cast<double>(params.get_arrow_body_scale());
				json["arrowhead_scale"] = static_cast<double>(params.get_arrowhead_scale());
				json["arrow_spacing"] = static_cast<double>(params.get_arrow_spacing());
			}
		};


		//
		// Type-specific rendering options: JSON -> session.
		//

		class ApplyManifestParamsVisitor :
				public VisualLayerParamsVisitor
		{
		public:

			ApplyManifestParamsVisitor(
					const QJsonObject &layer_json,
					const QString &entry_description,
					QStringList &warnings) :
				d_json(layer_json),
				d_entry_description(entry_description),
				d_warnings(warnings)
			{  }

			virtual
			void
			visit_raster_visual_layer_params(
					raster_visual_layer_params_type &params)
			{
				double number;
				if (get_number("opacity", number))
				{
					params.set_opacity(number);
				}
				if (get_number("intensity", number))
				{
					params.set_intensity(number);
				}
				if (get_number("surface_relief_scale", number))
				{
					params.set_surface_relief_scale(number);
				}
			}

			virtual
			void
			visit_reconstruct_visual_layer_params(
					reconstruct_visual_layer_params_type &params)
			{
				bool flag;
				double number;
				QString string;

				if (get_bool("fill_polygons", flag))
				{
					params.set_fill_polygons(flag);
				}
				if (get_bool("fill_polylines", flag))
				{
					params.set_fill_polylines(flag);
				}
				if (get_number("fill_opacity", number))
				{
					params.set_fill_opacity(number);
				}
				if (get_number("fill_intensity", number))
				{
					params.set_fill_intensity(number);
				}

				if (get_string("vgp_visibility_setting", string))
				{
					boost::optional<ReconstructVisualLayerParams::VGPVisibilitySetting> setting =
							vgp_visibility_from_string(string);
					if (setting)
					{
						params.set_vgp_visibility_setting(setting.get());
					}
					else
					{
						d_warnings.push_back(d_entry_description +
								": unknown vgp_visibility_setting '" + string +
								"' (valid: ALWAYS_VISIBLE, TIME_WINDOW, DELTA_T_AROUND_AGE) - ignored.");
					}
				}
				if (get_number("vgp_earliest_time", number))
				{
					params.set_vgp_earliest_time(GPlatesPropertyValues::GeoTimeInstant(number));
				}
				if (get_number("vgp_latest_time", number))
				{
					params.set_vgp_latest_time(GPlatesPropertyValues::GeoTimeInstant(number));
				}
				if (get_number("vgp_delta_t", number))
				{
					params.set_vgp_delta_t(number);
				}
				if (get_bool("vgp_draw_circular_error", flag))
				{
					params.set_vgp_draw_circular_error(flag);
				}
			}

			virtual
			void
			visit_topology_geometry_visual_layer_params(
					topology_geometry_visual_layer_params_type &params)
			{
				bool flag;
				double number;

				if (get_bool("fill_polygons", flag))
				{
					params.set_fill_polygons(flag);
				}
				if (get_number("fill_opacity", number))
				{
					params.set_fill_opacity(number);
				}
				if (get_number("fill_intensity", number))
				{
					params.set_fill_intensity(number);
				}
			}

			virtual
			void
			visit_topology_network_visual_layer_params(
					topology_network_visual_layer_params_type &params)
			{
				bool flag;
				double number;
				QString string;

				if (get_bool("fill_rigid_blocks", flag))
				{
					params.set_fill_rigid_blocks(flag);
				}
				if (get_number("fill_opacity", number))
				{
					params.set_fill_opacity(number);
				}
				if (get_number("fill_intensity", number))
				{
					params.set_fill_intensity(number);
				}
				if (get_bool("show_segment_velocity", flag))
				{
					params.set_show_segment_velocity(flag);
				}

				if (get_string("triangulation_colour_mode", string))
				{
					boost::optional<TopologyNetworkVisualLayerParams::TriangulationColourMode> mode =
							triangulation_colour_mode_from_string(string);
					if (mode)
					{
						params.set_triangulation_colour_mode(mode.get());
					}
					else
					{
						d_warnings.push_back(d_entry_description +
								": unknown triangulation_colour_mode '" + string +
								"' (valid: DRAW_STYLE, DILATATION_STRAIN_RATE, SECOND_INVARIANT_STRAIN_RATE, "
								"STRAIN_RATE_STYLE) - ignored.");
					}
				}
				if (get_string("triangulation_draw_mode", string))
				{
					boost::optional<TopologyNetworkVisualLayerParams::TriangulationDrawMode> mode =
							triangulation_draw_mode_from_string(string);
					if (mode)
					{
						params.set_triangulation_draw_mode(mode.get());
					}
					else
					{
						d_warnings.push_back(d_entry_description +
								": unknown triangulation_draw_mode '" + string +
								"' (valid: NONE, MESH, FILL) - ignored.");
					}
				}
			}

			virtual
			void
			visit_tpw_visual_layer_params(
					tpw_visual_layer_params_type &params)
			{
				double number;
				if (get_number("pole_point_size", number))
				{
					params.set_pole_point_size(static_cast<float>(number));
				}
				if (get_number("axis_line_width", number))
				{
					params.set_axis_line_width(static_cast<float>(number));
				}
			}

			virtual
			void
			visit_velocity_field_calculator_visual_layer_params(
					velocity_field_calculator_visual_layer_params_type &params)
			{
				double number;
				if (get_number("arrow_body_scale", number))
				{
					params.set_arrow_body_scale(static_cast<float>(number));
				}
				if (get_number("arrowhead_scale", number))
				{
					params.set_arrowhead_scale(static_cast<float>(number));
				}
				if (get_number("arrow_spacing", number))
				{
					params.set_arrow_spacing(static_cast<float>(number));
				}
			}

		private:

			bool
			get_bool(
					const char *key,
					bool &value)
			{
				if (!d_json.contains(key))
				{
					return false;
				}
				const QJsonValue json_value = d_json.value(key);
				if (!json_value.isBool())
				{
					d_warnings.push_back(d_entry_description +
							": '" + key + "' should be true or false - ignored.");
					return false;
				}
				value = json_value.toBool();
				return true;
			}

			bool
			get_number(
					const char *key,
					double &value)
			{
				if (!d_json.contains(key))
				{
					return false;
				}
				const QJsonValue json_value = d_json.value(key);
				if (!json_value.isDouble())
				{
					d_warnings.push_back(d_entry_description +
							": '" + key + "' should be a number - ignored.");
					return false;
				}
				value = json_value.toDouble();
				return true;
			}

			bool
			get_string(
					const char *key,
					QString &value)
			{
				if (!d_json.contains(key))
				{
					return false;
				}
				const QJsonValue json_value = d_json.value(key);
				if (!json_value.isString())
				{
					d_warnings.push_back(d_entry_description +
							": '" + key + "' should be a string - ignored.");
					return false;
				}
				value = json_value.toString();
				return true;
			}

			const QJsonObject &d_json;
			QString d_entry_description;
			QStringList &d_warnings;
		};


		//
		// Session layer bookkeeping used when matching manifest entries to layers.
		//

		struct SessionLayerInfo
		{
			boost::shared_ptr<VisualLayer> visual_layer;
			GPlatesAppLogic::LayerTaskType::Type type;
			QString main_file_absolute_path;  // Empty if the layer has no file input.
			QString main_file_basename;
		};

		/**
		 * Snapshot of the session's visual layers in layers-dialog order (topmost first).
		 */
		std::vector<SessionLayerInfo>
		get_session_layers_topmost_first(
				VisualLayers &visual_layers)
		{
			std::vector<SessionLayerInfo> session_layers;

			const std::size_t num_layers = visual_layers.size();
			for (std::size_t position = 0; position < num_layers; ++position)
			{
				// The layers dialog shows the visual layer ordering in reverse.
				const std::size_t internal_index = num_layers - 1 - position;

				boost::shared_ptr<VisualLayer> visual_layer =
						visual_layers.visual_layer_at(internal_index).lock();
				if (!visual_layer)
				{
					continue;
				}

				GPlatesAppLogic::Layer layer = visual_layer->get_reconstruct_graph_layer();
				if (!layer.is_valid())
				{
					continue;
				}

				SessionLayerInfo info;
				info.visual_layer = visual_layer;
				info.type = layer.get_type();
				info.main_file_absolute_path = get_layer_main_input_file_path(layer);
				info.main_file_basename = QFileInfo(info.main_file_absolute_path).fileName();
				session_layers.push_back(info);
			}

			return session_layers;
		}

		boost::optional<std::size_t>
		find_visual_layer_index(
				VisualLayers &visual_layers,
				const boost::shared_ptr<VisualLayer> &target)
		{
			const std::size_t num_layers = visual_layers.size();
			for (std::size_t index = 0; index < num_layers; ++index)
			{
				if (visual_layers.visual_layer_at(index).lock() == target)
				{
					return index;
				}
			}
			return boost::none;
		}


		/**
		 * Applies a single manifest layer entry to a matched visual layer.
		 */
		void
		decorate_layer(
				const QJsonObject &layer_json,
				const SessionLayerInfo &layer_info,
				bool name_used_for_matching,
				bool suppress_unknown_key_warnings,
				const QString &entry_description,
				QStringList &warnings)
		{
			const boost::shared_ptr<VisualLayer> &visual_layer = layer_info.visual_layer;
			GPlatesAppLogic::Layer layer = visual_layer->get_reconstruct_graph_layer();

			// Custom layer name (unless the name was the means of matching the layer).
			if (!name_used_for_matching &&
				layer_json.contains("name") &&
				layer_json.value("name").isString())
			{
				const QString custom_name = layer_json.value("name").toString();
				visual_layer->set_custom_name(
						custom_name.isEmpty()
								? boost::optional<QString>()
								: boost::optional<QString>(custom_name));
			}

			if (layer_json.contains("enabled"))
			{
				if (layer_json.value("enabled").isBool())
				{
					layer.activate(layer_json.value("enabled").toBool());
				}
				else
				{
					warnings.push_back(entry_description + ": 'enabled' should be true or false - ignored.");
				}
			}

			if (layer_json.contains("visible"))
			{
				if (layer_json.value("visible").isBool())
				{
					visual_layer->set_visible(layer_json.value("visible").toBool());
				}
				else
				{
					warnings.push_back(entry_description + ": 'visible' should be true or false - ignored.");
				}
			}

			if (layer_json.contains("style"))
			{
				apply_draw_style_json(layer_json.value("style"), visual_layer, entry_description, warnings);
			}

			// Type-specific rendering options.
			ApplyManifestParamsVisitor params_visitor(layer_json, entry_description, warnings);
			visual_layer->get_visual_layer_params()->accept_visitor(params_visitor);

			// Warn about unrecognised keys (probable typos) - unless this entry matched multiple
			// layers of different types, in which case keys legitimately differ per layer.
			if (!suppress_unknown_key_warnings)
			{
				const QSet<QString> allowed_keys =
						get_common_layer_keys() + get_layer_param_keys(layer_info.type);
				for (const QString &key : layer_json.keys())
				{
					if (!allowed_keys.contains(key))
					{
						QStringList sorted_keys(allowed_keys.values());
						sorted_keys.sort();
						warnings.push_back(entry_description +
								": unrecognised key '" + key + "' for a " +
								layer_type_to_string(layer_info.type) + " layer (recognised keys: " +
								sorted_keys.join(", ") + ").");
					}
				}
			}
		}
	}
}


const QString &
GPlatesPresentation::ProjectManifest::filename_extension()
{
	static const QString EXTENSION("vproj");
	return EXTENSION;
}


bool
GPlatesPresentation::ProjectManifest::is_manifest_filename(
		const QString &filename)
{
	return filename.endsWith("." + filename_extension(), Qt::CaseInsensitive);
}


bool
GPlatesPresentation::ProjectManifest::file_is_manifest(
		const QString &filename)
{
	// Manifests are small - avoid reading/parsing large '.json' data files (eg, GeoJSON).
	const qint64 MAX_MANIFEST_FILE_SIZE = 8 * 1024 * 1024;

	QFileInfo file_info(filename);
	if (!file_info.exists() ||
		file_info.size() > MAX_MANIFEST_FILE_SIZE)
	{
		return false;
	}

	QFile file(filename);
	if (!file.open(QIODevice::ReadOnly))
	{
		return false;
	}

	const QJsonDocument document = QJsonDocument::fromJson(file.readAll());

	return document.isObject() &&
			document.object().value("format").toString() == MANIFEST_FORMAT_ID;
}


GPlatesPresentation::ProjectManifest::Result
GPlatesPresentation::ProjectManifest::load(
		const QString &manifest_filename,
		bool save_current_session)
{
	Result result;

	//
	// Parse and validate the manifest before touching the current session.
	//

	QFile manifest_file(manifest_filename);
	if (!manifest_file.open(QIODevice::ReadOnly))
	{
		result.error = QString("Unable to open '%1' for reading.").arg(manifest_filename);
		return result;
	}
	const QByteArray manifest_bytes = manifest_file.readAll();
	manifest_file.close();

	QJsonParseError parse_error;
	const QJsonDocument document = QJsonDocument::fromJson(manifest_bytes, &parse_error);
	if (document.isNull())
	{
		result.error = QString("JSON parse error in '%1' at offset %2: %3.")
				.arg(manifest_filename)
				.arg(parse_error.offset)
				.arg(parse_error.errorString());
		return result;
	}
	if (!document.isObject())
	{
		result.error = QString("'%1' does not contain a JSON object at the top level.").arg(manifest_filename);
		return result;
	}

	const QJsonObject root = document.object();

	// The format identifier is required. This protects against loading arbitrary JSON files
	// (eg, GeoJSON feature data) as projects - which would otherwise clear the current session.
	const QString format = root.value("format").toString();
	if (format != MANIFEST_FORMAT_ID)
	{
		result.error = QString(
				"'%1' is not a VibePlates project: its top-level object must contain "
				"\"format\": \"%2\".")
				.arg(manifest_filename, MANIFEST_FORMAT_ID);
		return result;
	}

	if (root.contains("version") &&
		root.value("version").toInt(MANIFEST_FORMAT_VERSION) > MANIFEST_FORMAT_VERSION)
	{
		result.warnings.push_back(
				QString("Manifest version %1 is newer than the supported version %2 - "
						"unknown settings will be ignored.")
				.arg(root.value("version").toInt())
				.arg(MANIFEST_FORMAT_VERSION));
	}

	// Warn about unknown top-level keys.
	const QSet<QString> allowed_root_keys{
			"format", "version", "description", "anchor_plate_id", "plate_velocities", "files", "layers", "views"};
	for (const QString &key : root.keys())
	{
		if (!allowed_root_keys.contains(key))
		{
			result.warnings.push_back(
					QString("Unrecognised top-level key '%1' (recognised: anchor_plate_id, description, "
							"files, format, layers, plate_velocities, version, views).").arg(key));
		}
	}

	// The anchored plate is project state (it selects the reference frame the model is shown in).
	// A manifest without "anchor_plate_id" opens with the default anchor (zero) - the same as a
	// '.gproj' without one - rather than inheriting the anchor of whatever was loaded before.
	GPlatesModel::integer_plate_id_type manifest_anchored_plate_id = 0;
	if (root.contains("anchor_plate_id"))
	{
		const QJsonValue anchor_value = root.value("anchor_plate_id");
		const double anchor_number = anchor_value.toDouble(-1.0);
		if (anchor_value.isDouble() &&
			anchor_number >= 0 &&
			anchor_number <= 2147483647.0 &&
			anchor_number == std::floor(anchor_number))
		{
			manifest_anchored_plate_id =
					static_cast<GPlatesModel::integer_plate_id_type>(anchor_number);
		}
		else
		{
			result.warnings.push_back(
					"'anchor_plate_id' should be a plate ID (a non-negative whole number) - using 0.");
		}
	}

	//
	// Collect and resolve the file list.
	//

	const QDir manifest_dir = QFileInfo(manifest_filename).absoluteDir();

	// Map from the file string as written in the manifest to its resolved absolute path.
	QMap<QString, QString> manifest_path_to_absolute;
	QStringList files_to_load;
	QSet<QString> seen_absolute_paths;

	if (root.contains("files"))
	{
		if (!root.value("files").isArray())
		{
			result.error = "'files' must be an array of file paths.";
			return result;
		}

		const QJsonArray files_json = root.value("files").toArray();
		for (int n = 0; n < files_json.size(); ++n)
		{
			const QJsonValue file_value = files_json.at(n);

			QString path_as_written;
			if (file_value.isString())
			{
				path_as_written = file_value.toString();
			}
			else if (file_value.isObject() && file_value.toObject().value("path").isString())
			{
				path_as_written = file_value.toObject().value("path").toString();
			}
			else
			{
				result.warnings.push_back(
						QString("files[%1]: expected a path string (or an object with a \"path\" key) - skipped.")
						.arg(n));
				continue;
			}

			const QString absolute_path = resolve_manifest_path(path_as_written, manifest_dir);
			manifest_path_to_absolute.insert(path_as_written, absolute_path);

			if (seen_absolute_paths.contains(absolute_path))
			{
				result.warnings.push_back(
						QString("files[%1]: '%2' is listed more than once - ignoring the duplicate.")
						.arg(n).arg(path_as_written));
				continue;
			}
			seen_absolute_paths.insert(absolute_path);

			if (!QFileInfo(absolute_path).exists())
			{
				result.warnings.push_back(
						QString("files[%1]: '%2' does not exist (resolved to '%3') - not loaded.")
						.arg(n).arg(path_as_written, absolute_path));
				continue;
			}

			files_to_load.push_back(absolute_path);
		}
	}
	else
	{
		result.warnings.push_back("Manifest has no \"files\" array - clearing the session only.");
	}

	//
	// Apply to the application: clear session, load files (normal auto-layer-creation),
	// then decorate the resulting layers.
	//

	GPlatesAppLogic::ApplicationState &application_state =
			Application::instance().get_application_state();
	ViewState &view_state = Application::instance().get_view_state();

	// The reconstruction time is deliberately not project state - preserve it.
	// (The anchored plate *is* project state - see 'manifest_anchored_plate_id' above.)
	const double reconstruction_time = application_state.get_current_reconstruction_time();

	{
		// Block reconstructions until the session has been fully assembled.
		GPlatesAppLogic::ApplicationState::ScopedReconstructGuard scoped_reconstruct_guard(
				application_state, true/*reconstruct_on_scope_exit*/);

		view_state.get_session_management().clear_session(save_current_session);

		if (!files_to_load.isEmpty())
		{
			// Note: auto-layer-creation is deliberately left enabled - the manifest decorates
			// the default layer setup rather than describing the layer graph itself.
			application_state.get_feature_collection_file_io().load_files(files_to_load);
		}

		// Combine rotation files into reconstruction trees and pick the default tree. This
		// can remove auto-created layers, so it runs before the layers are matched below.
		apply_reconstruction_tree_entries(
				root, manifest_path_to_absolute, manifest_dir, application_state, result.warnings);

		// View > Show Plate Velocity Field (its layer is then decorated by name like the others).
		if (root.contains("plate_velocities"))
		{
			if (!root.value("plate_velocities").isBool())
			{
				result.warnings.push_back("'plate_velocities' should be true or false - ignored.");
			}
			else if (root.value("plate_velocities").toBool())
			{
				QString velocity_error;
				if (!PlateVelocityField::show(application_state, view_state, &velocity_error))
				{
					result.warnings.push_back("Plate velocities not shown: " + velocity_error);
				}
			}
		}

		//
		// Match manifest layer entries to the (auto-created) layers and decorate them.
		//

		VisualLayers &visual_layers = view_state.get_visual_layers();
		const std::vector<SessionLayerInfo> session_layers =
				get_session_layers_topmost_first(visual_layers);

		// Visual layers in the order the manifest wants them displayed (topmost first).
		std::vector<boost::shared_ptr<VisualLayer> > placements;

		if (root.contains("layers") && root.value("layers").isArray())
		{
			const QJsonArray layers_json = root.value("layers").toArray();
			for (int n = 0; n < layers_json.size(); ++n)
			{
				const QString entry_description = QString("layers[%1]").arg(n);

				if (!layers_json.at(n).isObject())
				{
					result.warnings.push_back(entry_description + ": expected an object - skipped.");
					continue;
				}
				const QJsonObject layer_json = layers_json.at(n).toObject();

				// Optional layer type filter.
				boost::optional<GPlatesAppLogic::LayerTaskType::Type> type_filter;
				if (layer_json.contains("type"))
				{
					const QString type_string = layer_json.value("type").toString();
					type_filter = layer_type_from_string(type_string);
					if (!type_filter)
					{
						result.warnings.push_back(entry_description +
								": unknown layer type '" + type_string + "' (valid: " +
								get_valid_layer_type_strings() + ") - entry skipped.");
						continue;
					}
				}

				// Find the layers this entry refers to.
				std::vector<const SessionLayerInfo *> matches;
				bool name_used_for_matching = false;

				if (layer_json.contains("file") && layer_json.value("file").isString())
				{
					const QString file_string = layer_json.value("file").toString();

					// Resolve against the files list first so the layer entry can repeat the
					// files[] string exactly; otherwise resolve the string as a path itself.
					const QString absolute_path = manifest_path_to_absolute.contains(file_string)
							? manifest_path_to_absolute.value(file_string)
							: resolve_manifest_path(file_string, manifest_dir);

					for (const SessionLayerInfo &info : session_layers)
					{
						if (info.main_file_absolute_path.isEmpty() ||
							(type_filter && info.type != type_filter.get()))
						{
							continue;
						}
						if (info.main_file_absolute_path.compare(absolute_path, Qt::CaseInsensitive) == 0)
						{
							matches.push_back(&info);
						}
					}

					// Convenience: a bare filename (no directory) matches by basename.
					if (matches.empty() &&
						!file_string.contains('/') &&
						!file_string.contains('\\'))
					{
						for (const SessionLayerInfo &info : session_layers)
						{
							if (info.main_file_absolute_path.isEmpty() ||
								(type_filter && info.type != type_filter.get()))
							{
								continue;
							}
							if (info.main_file_basename.compare(file_string, Qt::CaseInsensitive) == 0)
							{
								matches.push_back(&info);
							}
						}
					}
				}
				else if (layer_json.contains("name") && layer_json.value("name").isString())
				{
					// No file - match by layer name (eg, manually-added layers like TPW).
					const QString name = layer_json.value("name").toString();
					name_used_for_matching = true;

					for (const SessionLayerInfo &info : session_layers)
					{
						if (type_filter && info.type != type_filter.get())
						{
							continue;
						}
						if (info.visual_layer->get_name().compare(name, Qt::CaseInsensitive) == 0)
						{
							matches.push_back(&info);
						}
					}
				}
				else if (type_filter)
				{
					// Match all layers of the given type.
					for (const SessionLayerInfo &info : session_layers)
					{
						if (info.type == type_filter.get())
						{
							matches.push_back(&info);
						}
					}
				}
				else
				{
					result.warnings.push_back(entry_description +
							": needs at least a 'file', 'name' or 'type' key to identify a layer - skipped.");
					continue;
				}

				if (matches.empty())
				{
					result.warnings.push_back(entry_description +
							": did not match any layer in the session (check 'file'/'type'/'name').");
					continue;
				}

				// When one entry matches several layers of different types, per-type option keys
				// would produce spurious "unrecognised key" warnings - suppress them in that case.
				bool mixed_types = false;
				for (const SessionLayerInfo *match : matches)
				{
					if (match->type != matches.front()->type)
					{
						mixed_types = true;
						break;
					}
				}

				for (const SessionLayerInfo *match : matches)
				{
					decorate_layer(
							layer_json,
							*match,
							name_used_for_matching,
							mixed_types,
							entry_description,
							result.warnings);

					bool already_placed = false;
					for (const boost::shared_ptr<VisualLayer> &placed : placements)
					{
						if (placed == match->visual_layer)
						{
							already_placed = true;
							break;
						}
					}
					if (!already_placed)
					{
						placements.push_back(match->visual_layer);
					}
				}
			}
		}
		else if (root.contains("layers"))
		{
			result.warnings.push_back("'layers' must be an array - ignored.");
		}

		//
		// Reorder: layers listed in the manifest occupy the top of the layers dialog in
		// manifest order; unlisted layers keep their relative order below.
		//

		const std::size_t num_layers = visual_layers.size();
		for (std::size_t placement_index = 0;
			placement_index < placements.size() && placement_index < num_layers;
			++placement_index)
		{
			const std::size_t desired_index = num_layers - 1 - placement_index;
			boost::optional<std::size_t> current_index =
					find_visual_layer_index(visual_layers, placements[placement_index]);
			if (current_index && current_index.get() != desired_index)
			{
				visual_layers.move_layer(current_index.get(), desired_index);
			}
		}

		// Apply the project's anchored plate, and restore the view time that the session
		// clear reset.
		application_state.set_anchored_plate_id(manifest_anchored_plate_id);
		application_state.set_reconstruction_time(reconstruction_time);
	}

	view_state.get_session_management().set_saved_views(
			saved_views_from_json(root.value("views"), result.warnings));

	// The session is now known by this manifest (its name is shown in the main window's title).
	// This comes last since clearing the session above also cleared any previous association.
	view_state.get_session_management().set_project_manifest_filename(
			QFileInfo(manifest_filename).absoluteFilePath());

	result.success = true;
	return result;
}


GPlatesPresentation::ProjectManifest::Result
GPlatesPresentation::ProjectManifest::save(
		const QString &manifest_filename)
{
	Result result;

	GPlatesAppLogic::ApplicationState &application_state =
			Application::instance().get_application_state();
	ViewState &view_state = Application::instance().get_view_state();

	const QDir manifest_dir = QFileInfo(manifest_filename).absoluteDir();

	//
	// Loaded files.
	//

	QJsonArray files_json;
	// Map from absolute file path to the (possibly relative) path written in the manifest.
	QMap<QString, QString> absolute_to_manifest_path;

	const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> loaded_files =
			application_state.get_feature_collection_file_state().get_loaded_files();
	for (const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file_ref : loaded_files)
	{
		// The plate velocity points are made in memory (recorded as "plate_velocities" below).
		if (PlateVelocityField::is_velocity_points_file(file_ref))
		{
			continue;
		}

		const QString absolute_path = QDir::cleanPath(
				file_ref.get_file().get_file_info().get_qfileinfo().absoluteFilePath());
		if (absolute_path.isEmpty())
		{
			result.warnings.push_back(
					"A feature collection with no file (eg, an unsaved New Feature Collection) "
					"was skipped - save it to a file first if it belongs in the project.");
			continue;
		}

		const QString manifest_path = make_manifest_path(absolute_path, manifest_dir);
		absolute_to_manifest_path.insert(absolute_path, manifest_path);
		files_json.push_back(manifest_path);
	}

	//
	// Layers, topmost first.
	//

	QJsonArray layers_json;

	VisualLayers &visual_layers = view_state.get_visual_layers();
	const std::vector<SessionLayerInfo> session_layers =
			get_session_layers_topmost_first(visual_layers);

	for (const SessionLayerInfo &info : session_layers)
	{
		// The hidden layer of the plate velocity points comes back with "plate_velocities".
		if (PlateVelocityField::is_velocity_points_layer(info.visual_layer->get_reconstruct_graph_layer()))
		{
			continue;
		}

		QJsonObject layer_json;

		layer_json["type"] = layer_type_to_string(info.type);

		if (!info.main_file_absolute_path.isEmpty())
		{
			layer_json["file"] = absolute_to_manifest_path.contains(info.main_file_absolute_path)
					? absolute_to_manifest_path.value(info.main_file_absolute_path)
					: make_manifest_path(info.main_file_absolute_path, manifest_dir);

			// Only record an explicit name if the user has renamed the layer.
			const boost::optional<QString> &custom_name = info.visual_layer->get_custom_name();
			if (custom_name)
			{
				layer_json["name"] = custom_name.get();
			}
		}
		else
		{
			// No file input (eg, a TPW layer) - the name identifies the layer on load.
			layer_json["name"] = info.visual_layer->get_name();
		}

		GPlatesAppLogic::Layer layer = info.visual_layer->get_reconstruct_graph_layer();
		layer_json["visible"] = info.visual_layer->is_visible();
		layer_json["enabled"] = layer.is_active();

		if (info.type == GPlatesAppLogic::LayerTaskType::RECONSTRUCTION)
		{
			// A tree combining several rotation files must be recorded, otherwise reloading
			// would give one tree per file (and only the last loaded would be used).
			const QStringList rotation_file_paths = get_layer_main_input_file_paths(layer);
			if (rotation_file_paths.size() > 1)
			{
				QJsonArray rotation_files_json;
				for (const QString &rotation_file_path : rotation_file_paths)
				{
					rotation_files_json.push_back(
							absolute_to_manifest_path.contains(rotation_file_path)
									? absolute_to_manifest_path.value(rotation_file_path)
									: make_manifest_path(rotation_file_path, manifest_dir));
				}
				layer_json["rotation_files"] = rotation_files_json;
			}

			const GPlatesAppLogic::Layer default_tree =
					application_state.get_reconstruct_graph().get_default_reconstruction_tree_layer();
			if (default_tree.is_valid() && default_tree == layer)
			{
				layer_json["default_reconstruction_tree"] = true;
			}
		}

		const QJsonObject style_json =
				save_draw_style_json(*info.visual_layer->get_visual_layer_params());
		if (!style_json.isEmpty())
		{
			layer_json["style"] = style_json;
		}

		SaveManifestParamsVisitor params_visitor;
		info.visual_layer->get_visual_layer_params()->accept_visitor(params_visitor);
		for (const QString &key : params_visitor.json.keys())
		{
			layer_json[key] = params_visitor.json.value(key);
		}

		layers_json.push_back(layer_json);
	}

	//
	// Write the manifest.
	//

	QJsonObject root;
	root["format"] = MANIFEST_FORMAT_ID;
	root["version"] = MANIFEST_FORMAT_VERSION;
	root["anchor_plate_id"] = static_cast<qint64>(application_state.get_current_anchored_plate_id());
	root["plate_velocities"] = PlateVelocityField::is_shown(application_state);
	root["files"] = files_json;
	root["layers"] = layers_json;
	root["views"] = saved_views_to_json(view_state.get_session_management().get_saved_views());

	QFile manifest_file(manifest_filename);
	if (!manifest_file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		result.error = QString("Unable to open '%1' for writing.").arg(manifest_filename);
		return result;
	}
	manifest_file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	manifest_file.close();

	result.success = true;
	return result;
}


namespace GPlatesPresentation
{
namespace
{
	bool
	read_manifest(
			const QString &manifest_filename,
			QByteArray &text,
			QJsonObject &root,
			QString &error)
	{
		QFile file(manifest_filename);
		if (!file.open(QIODevice::ReadOnly))
		{
			error = QString("Unable to open '%1' for reading.").arg(manifest_filename);
			return false;
		}
		text = file.readAll();
		root = QJsonDocument::fromJson(text).object();
		if (root.value("format").toString() != MANIFEST_FORMAT_ID)
		{
			error = QString("'%1' is not a VibePlates project.").arg(manifest_filename);
			return false;
		}
		return true;
	}


	//! The end of the JSON string that starts at @a position (after its closing quote).
	int
	skip_string(
			const QByteArray &text,
			int position)
	{
		for (++position; position < text.size(); ++position)
		{
			if (text.at(position) == '\\')
			{
				++position;
			}
			else if (text.at(position) == '"')
			{
				return position + 1;
			}
		}
		return position;
	}


	/**
	 * Puts @a value in the place of the value of the top-level @a key of valid JSON @a text, or adds both at the end.
	 */
	QByteArray
	replace_top_level_value(
			const QByteArray &text,
			const QByteArray &key,
			const QByteArray &value)
	{
		int depth = 0;
		int value_begin = -1;
		int last_content_end = 0;  // the end of the last thing in the top-level object
		for (int position = 0; position < text.size(); )
		{
			const char c = text.at(position);
			if (depth == 1 && value_begin >= 0 && (c == ',' || c == '}'))
			{
				return text.left(value_begin) + value + text.mid(last_content_end);
			}
			if (c == '"')
			{
				const int end = skip_string(text, position);
				if (depth == 1 && value_begin < 0 && text.mid(position, end - position) == '"' + key + '"')
				{
					// A key, if a colon follows.
					int colon = end;
					while (colon < text.size() && isspace(static_cast<unsigned char>(text.at(colon))))
					{
						++colon;
					}
					if (colon < text.size() && text.at(colon) == ':')
					{
						value_begin = colon + 1;
						while (value_begin < text.size() &&
							isspace(static_cast<unsigned char>(text.at(value_begin))))
						{
							++value_begin;
						}
						position = value_begin;
						last_content_end = position;
						continue;
					}
				}
				position = end;
				last_content_end = end;
				continue;
			}
			if (c == '}' || c == ']')
			{
				--depth;
				if (depth == 0)
				{
					return text.left(last_content_end) + ",\n    \"" + key + "\": " + value + text.mid(last_content_end);
				}
			}
			else if (c == '{' || c == '[')
			{
				++depth;
			}
			++position;
			if (!isspace(static_cast<unsigned char>(c)))
			{
				last_content_end = position;
			}
		}
		return text;
	}
}
}


GPlatesPresentation::ProjectManifest::Result
GPlatesPresentation::ProjectManifest::read_saved_views(
		const QString &manifest_filename,
		std::vector<SavedView> &saved_views)
{
	Result result;
	QByteArray text;
	QJsonObject root;
	if (read_manifest(manifest_filename, text, root, result.error))
	{
		saved_views = saved_views_from_json(root.value("views"), result.warnings);
		result.success = true;
	}
	return result;
}


GPlatesPresentation::ProjectManifest::Result
GPlatesPresentation::ProjectManifest::write_saved_views(
		const QString &manifest_filename,
		const std::vector<SavedView> &saved_views)
{
	Result result;
	QByteArray text;
	QJsonObject root;
	if (!read_manifest(manifest_filename, text, root, result.error))
	{
		return result;
	}
	QStringList unreadable;
	saved_views_from_json(root.value("views"), unreadable);
	if (!unreadable.isEmpty())
	{
		result.error = QString("The views in '%1' were not changed because some of them cannot be read:\n%2")
				.arg(manifest_filename, unreadable.join("\n"));
		return result;
	}

	const QJsonArray views_json = saved_views_to_json(saved_views);
	QByteArray value = views_json.isEmpty()
			? QByteArray("[]")
			: QJsonDocument(views_json).toJson(QJsonDocument::Indented).trimmed();
	value.replace("\n", "\n    ");
	const QByteArray new_text = replace_top_level_value(text, "views", value);

	// The rest must be as before.
	root["views"] = views_json;
	if (QJsonDocument::fromJson(new_text).object() != root)
	{
		result.error = QString("Could not change the views in '%1'.").arg(manifest_filename);
		return result;
	}

	QFile file(manifest_filename);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(new_text) != new_text.size())
	{
		result.error = QString("Unable to open '%1' for writing.").arg(manifest_filename);
		return result;
	}
	result.success = true;
	return result;
}
