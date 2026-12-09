#include "Model/data_converter.h"
#include "Model/model_buffer_pool.h"

#include "Graphics/Core/graphics_utility.h"
#include "Graphics/Core/render_data.h"
#include "Texture/texture.h"

#include "Animation/animation_data_version.h"

#if defined(USE_IMGUI)

#include <algorithm>
#include <fstream>
#include <unordered_map>

#include "Texture/texture_importer.h"
#include "System/project_path.h"
#include "Model/data_converter_retarget.h"
#include "Model/mmd_reference_cache.h"

namespace
{
	//	頂点フォーマット
	struct format_data
	{
		semantic s;
		DXGI_FORMAT f;
	};
	enum format_id
	{
		position,
		normal,
		tangent,
		color_0,
		color_1,
		color_2,
		color_3,
		color_4,
		color_5,
		color_6,
		color_7,
		texcoord_0,
		texcoord_1,
		texcoord_2,
		texcoord_3,
		texcoord_4,
		texcoord_5,
		texcoord_6,
		texcoord_7,
		joint_0,
		joint_1,
		weight_0,
		weight_1,
	};
	const format_data format_datas[] =
	{
		{{"POSITION", 0}, DXGI_FORMAT_R32G32B32_FLOAT},
		{{"NORMAL", 0}, DXGI_FORMAT_R32G32B32_FLOAT},
		{{"TANGENT", 0}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"COLOR", 0}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"COLOR", 1}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"COLOR", 2}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"COLOR", 3}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"COLOR", 4}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"COLOR", 5}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"COLOR", 6}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"COLOR", 7}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"TEXCOORD", 0}, DXGI_FORMAT_R32G32_FLOAT},
		{{"TEXCOORD", 1}, DXGI_FORMAT_R32G32_FLOAT},
		{{"TEXCOORD", 2}, DXGI_FORMAT_R32G32_FLOAT},
		{{"TEXCOORD", 3}, DXGI_FORMAT_R32G32_FLOAT},
		{{"TEXCOORD", 4}, DXGI_FORMAT_R32G32_FLOAT},
		{{"TEXCOORD", 5}, DXGI_FORMAT_R32G32_FLOAT},
		{{"TEXCOORD", 6}, DXGI_FORMAT_R32G32_FLOAT},
		{{"TEXCOORD", 7}, DXGI_FORMAT_R32G32_FLOAT},
		{{"JOINTS", 0}, DXGI_FORMAT_R32G32B32A32_UINT},
		{{"JOINTS", 1}, DXGI_FORMAT_R32G32B32A32_UINT},
		{{"WEIGHTS", 0}, DXGI_FORMAT_R32G32B32A32_FLOAT},
		{{"WEIGHTS", 1}, DXGI_FORMAT_R32G32B32A32_FLOAT},
	};

	//	MMDは1.0 == 8cm(目測)、EMOは 1.0 == 10cm なのでスケールしておく
	constexpr float ScaleFactorForMMDtoEMO = 10.0f / 8.0f;

	//	回転補正
	constexpr math::float3 RotationFactorForMMDtoEMO = {0.0f, math::constants<float>::pi, 0.0f};

	//	正規化フレームVMD
	constexpr float NormalizedFrameForVMD = 30.0f;

	//	アニメーションサンプリングレート
	constexpr float AnimationSamplingRate = system_units::convert_fps_to_sec(1.0f);

	//	PMXのボーンからノードを構築(ルートノード + ボーン)
	void build_pmx_nodes(std::vector<model_resource::node>& nodes, const pmx_model& model)
	{
		//	ルートノード追加
		{
			auto& node = nodes.emplace_back();
			node.name = std::string("root node");
			node.parent_index = model_resource::invalid_id;
			//	MMDは1.0 == 80cm(目測)なので、スケールしておく
			node.scale.x = ScaleFactorForMMDtoEMO;
			node.scale.y = ScaleFactorForMMDtoEMO;
			node.scale.z = ScaleFactorForMMDtoEMO;
			node.rotation = math::quaternionf::rotation_xyz(RotationFactorForMMDtoEMO.x, RotationFactorForMMDtoEMO.y, RotationFactorForMMDtoEMO.z).to_float4();
		}
		for (auto& pmx_node : model.get_nodes())
		{
			auto& node = nodes.emplace_back();
			node.name = pmx_node.name;
			node.parent_index = (pmx_node.parent_node_index >= model.get_nodes().size()) ? 0 : pmx_node.parent_node_index + 1;

			node.scale = pmx_node.calculate_data.init_scale;
			node.rotation = pmx_node.calculate_data.init_rotation;
			node.translation = pmx_node.calculate_data.init_translation;
		}
	}

	//	キャッシュがあればキャッシュから、無ければ読み込む
	std::shared_ptr<pmx_model> acquire_pmx_model(const std::filesystem::path& path, mmd_reference_cache* cache)
	{
		if (cache)
			return cache->acquire(path);
		return data_converter::mmd::load_pmx_model(path);
	}

	//	MMDの「すべての親」ボーン名
	constexpr std::string_view MotherBoneName = "すべての親";

	//	VMDファイルを読み込む
	bool load_vmd(vmd_loader& loader, const std::filesystem::path& path)
	{
		std::ifstream read_file(path, std::ios::in | std::ios::binary);
		if (!read_file)
			return false;

		std::string file_buffer((std::istreambuf_iterator<char>(read_file)), std::istreambuf_iterator<char>());
		return loader.load(file_buffer.data(), static_cast<unsigned int>(file_buffer.size()));
	}

	//	VMDから指定ボーンのキーを時間順で取り出す
	std::vector<pmx_model::node_animation> extract_vmd_bone_keys(const vmd_loader& loader, std::string_view bone_name)
	{
		std::vector<pmx_model::node_animation> keys;
		for (auto& bone_frame : loader.get_bone())
		{
			if (bone_frame.name != bone_name)
				continue;

			auto& key = keys.emplace_back();
			key.time = bone_frame.frame / NormalizedFrameForVMD;
			key.rotation = math::quaternionf(bone_frame.rotation).normalized().to_float4();
			key.translation = bone_frame.position;
		}
		std::sort(keys.begin(), keys.end(), [](const pmx_model::node_animation& l, const pmx_model::node_animation& r) { return l.time < r.time; });
		return keys;
	}

	//	キーを線形補間した行列(PMX側の補間に合わせ、範囲外は端のキー)
	math::matrixf sample_vmd_bone_keys(const std::vector<pmx_model::node_animation>& keys, float time)
	{
		math::quaternionf rotation(keys.front().rotation);
		math::vector3f translation(keys.front().translation);
		for (size_t index = 0; index + 1 < keys.size(); ++index)
		{
			auto& key0 = keys[index];
			auto& key1 = keys[index + 1];
			if (time < key0.time)
				break;
			if (time >= key1.time)
			{
				rotation = math::quaternionf(key1.rotation);
				translation = math::vector3f(key1.translation);
				continue;
			}
			const float rate = (time - key0.time) / (key1.time - key0.time);
			rotation = math::slerp(math::quaternionf(key0.rotation), math::quaternionf(key1.rotation), rate).normalized();
			translation = math::lerp(math::vector3f(key0.translation), math::vector3f(key1.translation), rate);
			break;
		}
		return math::matrixf::rotation_quaternion(rotation) * math::matrixf::translation(translation);
	}

	//	VMDをPMX上で計算(IK・付与解決)し、ルートノード + ボーンのアニメーションに焼き込む
	bool bake_vmd(animation::data& animation, pmx_model& model, std::string_view vmd_path, std::string_view root_name)
	{
		const std::filesystem::path path(vmd_path);
		const std::string motion_name = path.stem().string();

		//	「すべての親」のキーを取り出す為、VMDはここで読み込む
		vmd_loader loader;
		if (!::load_vmd(loader, path) || !model.add_vmd_animation(motion_name.c_str(), loader))
			return false;

		const auto* pmx_animation = model.search_animation(motion_name);
		if (!pmx_animation)
			return false;

		animation.name = pmx_animation->name;
		animation.end_time = pmx_animation->end_time;
		animation.nodes.clear();
		animation.nodes.reserve(model.get_nodes().size() + 1);

		//	PMXに「すべての親」が無ければ、VMDのキーをルートノードに焼き込む
		std::vector<pmx_model::node_animation> mother_keys;
		if (!model.search_node(MotherBoneName))
			mother_keys = ::extract_vmd_bone_keys(loader, MotherBoneName);

		//	ルートノード登録
		const math::matrixf root_matrix = math::matrixf::scaling(ScaleFactorForMMDtoEMO, ScaleFactorForMMDtoEMO, ScaleFactorForMMDtoEMO)
			* math::matrixf::rotation_quaternion(math::quaternionf::rotation_xyz(RotationFactorForMMDtoEMO.x, RotationFactorForMMDtoEMO.y, RotationFactorForMMDtoEMO.z));
		animation.nodes.emplace_back().node_name = std::string(root_name);
		auto add_root_key = [&](float time)
		{
			math::matrixf matrix = root_matrix;
			if (!mother_keys.empty())
				matrix = ::sample_vmd_bone_keys(mother_keys, time) * root_matrix;

			math::vector3f scale, translation;
			math::quaternionf rotation;
			matrix.decompose(scale, rotation, translation);

			auto& key = animation.nodes[0].nodes.emplace_back();
			key.time = time;
			key.scale = scale.to_float3();
			key.rotation = rotation.normalized().to_float4();
			key.translation = translation.to_float3();
		};

		//	ボーン分のノードを登録
		for (auto& pmx_node : model.get_nodes())
			animation.nodes.emplace_back().node_name = pmx_node.name;

		std::vector<pmx_model::node_animation_data> node_datas;
		auto sample = [&](float sampling_time)
		{
			//	「すべての親」がある時はルートもフレーム毎に焼き込む
			if (!mother_keys.empty())
				add_root_key(sampling_time);

			model.compute_animation(motion_name, sampling_time, node_datas);
			for (size_t node_index = 0; node_index < node_datas.size(); ++node_index)
			{
				auto& na = animation.nodes[node_index + 1].nodes.emplace_back();
				na.time = sampling_time;
				na.scale = node_datas[node_index].scale;
				na.rotation = node_datas[node_index].rotation;
				na.translation = node_datas[node_index].translation;
			}
		};
		float sampling_time = 0.0f;
		for (; sampling_time <= animation.end_time; sampling_time += AnimationSamplingRate)
			sample(sampling_time);
		if (sampling_time > animation.end_time)
			sample(animation.end_time);

		//	「すべての親」が無い時は今まで通り先頭と末尾のみ
		if (mother_keys.empty())
		{
			add_root_key(0.0f);
			add_root_key(animation.end_time);
		}

		//	キャッシュされたモデルにアニメーションを残さない
		model.remove_animation(motion_name);
		return true;
	}

	//	参照モデル経由の二段リターゲット
	bool retarget_from_reference(animation_resource& resource, const data_converter::mmd::convert_animation_data& convert_data)
	{
		auto model = ::acquire_pmx_model(convert_data.retarget_profile.reference_model_path, convert_data.reference_cache);
		if (!model)
		{
			DEBUG_LOG_CATEGORY(core::logger::categorys::animation, "Reference PMX Load Failed");
			return false;
		}

		//	参照モデルのスケルトンを生成
		auto source_resource = std::make_shared<model_resource>();
		::build_pmx_nodes(source_resource->get_nodes_for_editor(), *model);

		//	VMDを参照モデル上で焼き込み
		animation::data animation;
		if (!::bake_vmd(animation, *model, convert_data.file_path, source_resource->get_nodes()[0].name))
			return false;
		source_resource->get_animations_for_editor().emplace_back(std::move(animation));
		source_resource->rebuild_clips();

		//	参照スケルトン > 出力先へリターゲット
		model_instance source_model_instance(source_resource);
		model_instance dest_model_instance(convert_data.retarget_resource);
		auto retarget_node_indices = data_converter::retarget::compute_node_list(source_model_instance, dest_model_instance, convert_data.retarget_profile);
		return data_converter::retarget::global_retarget(resource, source_model_instance, dest_model_instance, 0, retarget_node_indices, convert_data.retarget_profile);
	}

	//	PMX変換
	bool convert(model_resource& resource, pmx_model& loader, const data_converter::mmd::convert_model_data& convert_data)
	{
		HRESULT	hr;
		std::filesystem::path path(convert_data.file_path);

		auto& nodes = resource.get_nodes_for_editor();
		auto& meshes = resource.get_meshes_for_editor();
		auto& materials = resource.get_materials_for_editor();
		auto& animations = resource.get_animations_for_editor();

		//	ノード構築
		::build_pmx_nodes(nodes, loader);

		//	メッシュ構築
		//	ノードはとりあえず末尾に追加していく
		for (auto& pmx_subset : loader.get_subsets())
		{
			if (pmx_subset.count == 0)
				continue;

			//	基本設定
			meshes.emplace_back();
			auto& mesh = meshes.back();
			mesh.material_index = pmx_subset.material_index;
			mesh.node_index = nodes.size();

			//	メッシュノード追加
			{
				nodes.emplace_back();
				auto& node = nodes.back();
				node.name = std::string("mesh node ") + std::to_string(meshes.size());
				node.parent_index = 0;	//	root nodeは0番固定なので
			}

			//	頂点バッファ・インデックスバッファを振り分ける
			std::vector<pmx_model::vertex> pmx_vertices;
			std::vector<UINT> pmx_indices;
			std::vector<UINT> pmx_origin_indices;
			{
				std::unordered_map<size_t, size_t> bones_index_map;
				//	未設定ボーンを0番に置く
				{
					auto mesh_bone_index = mesh.bones.size();
					bones_index_map.insert(std::make_pair(pmx_invalid_target_id, mesh_bone_index));

					//	ボーン情報設定
					mesh.bones.emplace_back();
					auto& bone = mesh.bones.back();
					bone.node_index = mesh.node_index;
					bone.offset_matrix = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
				}

				//	頂点毎の情報を割り振り
				std::unordered_map<size_t, size_t> verices_index_map;
				//for (size_t index = 0; index < pmx_subset.count; ++index)
				for (INT64 index = pmx_subset.count - 1; index >= 0; --index)
				{
					size_t vertex_index = loader.get_indices()[pmx_subset.start + index];
					auto it_vertex = verices_index_map.find(vertex_index);
					if (it_vertex != verices_index_map.end())
					{
						vertex_index = it_vertex->second;
					}
					else
					{
						verices_index_map.insert(std::make_pair(vertex_index, pmx_vertices.size()));
						pmx_vertices.emplace_back(loader.get_vertices()[vertex_index]);
						pmx_origin_indices.emplace_back(static_cast<UINT>(vertex_index));
						vertex_index = pmx_vertices.size() - 1;

						//	ボーンはここで処理する
						auto& pmx_vertex = pmx_vertices.back();
						//	ボーン差し替え処理
						UINT* pmx_vertex_bones = &pmx_vertex.bone_indices.x;
						for (UINT index = 0; index < 4; ++index)
						{
							auto& pmx_bone_index = pmx_vertex_bones[index];
							auto it_bone = bones_index_map.find(pmx_bone_index);
							if (it_bone != bones_index_map.end())
							{
								pmx_bone_index = static_cast<UINT>(it_bone->second);
							}
							else
							{
								auto mesh_bone_index = mesh.bones.size();
								bones_index_map.insert(std::make_pair(pmx_bone_index, mesh_bone_index));

								//	ボーン情報設定
								mesh.bones.emplace_back();
								auto& bone = mesh.bones.back();
								bone.node_index = pmx_bone_index + 1;	//	ルートノード考慮
								bone.offset_matrix = loader.get_nodes()[pmx_bone_index].offset_matrix;
								pmx_bone_index = static_cast<UINT>(mesh_bone_index);
							}
						}
					}

					pmx_indices.emplace_back(static_cast<UINT>(vertex_index));
				}
			}

			//	頂点バッファビュー生成
			{
				std::vector<buffer_view> views(ARRAYSIZE(format_datas));
				for (size_t index = 0; index < views.size(); ++index)
				{
					auto& view = views[index];
					view.format = format_datas[index].f;
					view.stride_in_bytes = graphics_utility::get_byte_offset_from_format(view.format);
					view.size_in_bytes = view.stride_in_bytes * pmx_vertices.size();
					view.row_data.resize(view.size_in_bytes);
				}
				mesh.bounds_min = {+FLT_MAX, +FLT_MAX, +FLT_MAX};
				mesh.bounds_max = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
				for (size_t index = 0; index < pmx_vertices.size(); ++index)
				{
					auto& vertex = pmx_vertices[index];
					reinterpret_cast<math::float3*>(views[format_id::position].row_data.data())[index] = vertex.position;
					mesh.bounds_min.x = std::min(vertex.position.x, mesh.bounds_min.x);
					mesh.bounds_min.y = std::min(vertex.position.y, mesh.bounds_min.y);
					mesh.bounds_min.z = std::min(vertex.position.z, mesh.bounds_min.z);
					mesh.bounds_max.x = std::max(vertex.position.x, mesh.bounds_max.x);
					mesh.bounds_max.y = std::max(vertex.position.y, mesh.bounds_max.y);
					mesh.bounds_max.z = std::max(vertex.position.z, mesh.bounds_max.z);
					reinterpret_cast<math::float3*>(views[format_id::normal].row_data.data())[index] = vertex.normal;
					reinterpret_cast<math::float2*>(views[format_id::texcoord_0].row_data.data())[index] = vertex.texcoord;
					reinterpret_cast<math::float2*>(views[format_id::texcoord_1].row_data.data())[index] = { vertex.additional_uv[0].x, vertex.additional_uv[0].y };
					reinterpret_cast<math::float2*>(views[format_id::texcoord_2].row_data.data())[index] = { vertex.additional_uv[0].z, vertex.additional_uv[0].w };
					reinterpret_cast<math::float2*>(views[format_id::texcoord_3].row_data.data())[index] = { vertex.additional_uv[1].x, vertex.additional_uv[1].y };
					reinterpret_cast<math::float2*>(views[format_id::texcoord_4].row_data.data())[index] = { vertex.additional_uv[1].z, vertex.additional_uv[1].w };
					reinterpret_cast<math::float2*>(views[format_id::texcoord_5].row_data.data())[index] = { vertex.additional_uv[2].x, vertex.additional_uv[2].y };
					reinterpret_cast<math::float2*>(views[format_id::texcoord_6].row_data.data())[index] = { vertex.additional_uv[2].z, vertex.additional_uv[2].w };
					reinterpret_cast<math::float2*>(views[format_id::texcoord_7].row_data.data())[index] = { vertex.additional_uv[3].x, vertex.additional_uv[3].y };
				//	reinterpret_cast<math::float2*>(views[format_id::texcoord_8].row_data.data())[index] = { vertex.additional_uv[3].z, vertex.additional_uv[3].w };

					reinterpret_cast<math::uint4*>(views[format_id::joint_0].row_data.data())[index] = vertex.bone_indices;
					reinterpret_cast<math::uint4*>(views[format_id::joint_1].row_data.data())[index] = math::uint4(0, 0, 0, 0);
					reinterpret_cast<math::float4*>(views[format_id::weight_0].row_data.data())[index] = vertex.bone_weights;
					reinterpret_cast<math::float4*>(views[format_id::weight_1].row_data.data())[index] = math::float4(0, 0, 0, 0);

					reinterpret_cast<math::float4*>(views[format_id::color_0].row_data.data())[index] = math::float4(1, 1, 1, 1);
					reinterpret_cast<math::float4*>(views[format_id::color_1].row_data.data())[index] = math::float4(0, 0, 0, 0);
				//	reinterpret_cast<math::float4*>(views[format_id::color_2].row_data.data())[index] = math::float4(0, 0, 0, 0);
				//	reinterpret_cast<math::float4*>(views[format_id::color_3].row_data.data())[index] = math::float4(0, 0, 0, 0);
				//	reinterpret_cast<math::float4*>(views[format_id::color_4].row_data.data())[index] = math::float4(0, 0, 0, 0);
				//	reinterpret_cast<math::float4*>(views[format_id::color_5].row_data.data())[index] = math::float4(0, 0, 0, 0);
				//	reinterpret_cast<math::float4*>(views[format_id::color_6].row_data.data())[index] = math::float4(0, 0, 0, 0);
				//	reinterpret_cast<math::float4*>(views[format_id::color_7].row_data.data())[index] = math::float4(0, 0, 0, 0);

					//	接線は未対応
					reinterpret_cast<math::float3*>(views[format_id::tangent].row_data.data())[index] = math::float3(0, 0, 0);
				}
				for (size_t index = 0; index < views.size(); ++index)
				{
					mesh.vertex_buffer_views.insert(std::make_pair(format_datas[index].s, views[index]));
				}
				model_buffer_pool_manager::instance()->build_vertex_buffers(mesh.vertex_buffer_views);

				//	モーフィング
				for (auto& morph : loader.get_morphs())
				{
					if (morph.morph_type != pmx_morph_type::vertex)
						continue;

					//	頂点を選んで詰めていく
					bool insert = false;
					std::vector<math::float3> positions(pmx_origin_indices.size());
					for (UINT index = 0; index < pmx_origin_indices.size(); ++index)
					{
						auto& origin_index = pmx_origin_indices[index];
						auto it = morph.vertex_offset.find(origin_index);
						if (it == morph.vertex_offset.end())
							continue;

						insert = true;
						positions[index] = it->second;
					}
					if (!insert)
						continue;

					std::vector<buffer_view> morph_views(1);

					//	position
					{
						auto& view = morph_views[0];
						view.format = DXGI_FORMAT_R32G32B32_FLOAT;
						view.stride_in_bytes = graphics_utility::get_byte_offset_from_format(view.format);
						view.size_in_bytes = view.stride_in_bytes * positions.size();
						view.row_data.resize(view.size_in_bytes);
						memcpy_s(view.row_data.data(), view.row_data.size(),
								 positions.data(), positions.size() * sizeof(math::float3));
					}

					//	法線は？

					//	UV座標は？

					mesh.morph_indices.insert_or_assign(morph.name, mesh.morph_meshes.size());
					auto& morph_mesh = mesh.morph_meshes.emplace_back();
					//for (size_t index = 0; index < morph_views.size(); ++index)
					{
						size_t index = 0;
						auto& view = morph_views[index];

						D3D11_BUFFER_DESC buffer_desc{};
						buffer_desc.ByteWidth = static_cast<UINT>(view.size_in_bytes);
						buffer_desc.Usage = D3D11_USAGE_DEFAULT;
						buffer_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
						buffer_desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
						buffer_desc.StructureByteStride = static_cast<UINT>(view.stride_in_bytes);

						D3D11_SUBRESOURCE_DATA subresource_data{};
						subresource_data.pSysMem = view.row_data.data();
						hr = render_data::instance()->get_device()->CreateBuffer(&buffer_desc, &subresource_data, view.buffer.ReleaseAndGetAddressOf());
						_ASSERT_EXPR(SUCCEEDED(hr), hr_trace(hr));
						hr = render_data::instance()->get_device()->CreateShaderResourceView(view.buffer.Get(), nullptr, view.srv.GetAddressOf());
						_ASSERT_EXPR(SUCCEEDED(hr), hr_trace(hr));
						morph_mesh.vertex_buffer_views.insert(std::make_pair(semantic("POSITION", 0), morph_views[index]));
					}
				}

			}

			//	インデックスバッファビュー生成
			{
				auto& view = mesh.index_buffer_view;
				view.format = DXGI_FORMAT_R32_UINT;
				view.stride_in_bytes = graphics_utility::get_byte_offset_from_format(view.format);
				view.size_in_bytes = view.stride_in_bytes * pmx_indices.size();
				view.row_data.resize(view.size_in_bytes);
				memcpy_s(view.row_data.data(), view.row_data.size() * view.stride_in_bytes,
						 pmx_indices.data(), pmx_indices.size() * view.stride_in_bytes);

			}
		}

		//	テクスチャリソース生成
		const texture_import_settings color_settings = texture_import_settings::make_preset(texture_import_settings::presets::color);
		std::unordered_map<std::string, texture_resource_ptr> imported_textures;
		auto import_texture = [&](std::size_t index) -> texture_resource_ptr
		{
			if (index >= loader.get_texture_names().size() || loader.get_texture_names()[index].empty() || !texture_importer::is_valid())
				return nullptr;

			const std::string source_path = project_path::to_relative(loader.get_texture_names()[index]);
			auto it = imported_textures.find(source_path);
			if (it != imported_textures.end())
				return it->second;

			auto imported = texture_importer::instance()->import(source_path, color_settings);
			imported_textures.emplace(source_path, imported);
			return imported;
		};

		//	マテリアル生成
		for(auto& pmx_material : loader.get_materials())
		{
			auto& material = *materials.emplace_back(std::make_shared<::material_resource>());
			material.set_name(pmx_material.name);
			material.set_domain(material_resource::domains::surface);
			material.set_blend_mode(material_resource::blend_modes::mask);
			material.set_alpha_clip_threshold(0.5f);
			material.set_shading_model(material_resource::shading_models::pmx_lit);
			material.set_shader_path(ENGINE_SHADER_PATH("Materials/pmx.hlsl"));
			material.set_flag(material_resource::flags::two_sided, core::is_bitflag(pmx_material.draw_flag, pmx_material_draw_bitflag::cull_both));
			material.set_flag(material_resource::flags::shadow_caster, core::is_bitflag(pmx_material.draw_flag, pmx_material_draw_bitflag::use_shadow));
			material.set_flag(material_resource::flags::shadow_receiver, core::is_bitflag(pmx_material.draw_flag, pmx_material_draw_bitflag::use_shadow));

			if (core::is_bitflag(pmx_material.draw_flag, pmx_material_draw_bitflag::use_edge_line))
			{
				material.set_float("outline_size", pmx_material.def.edge_size * ScaleFactorForMMDtoEMO);
			}
			else
			{
				material.set_float("outline_size", 0.0f);
			}

			material.set_float4("base_color_factor", pmx_material.def.diffuse_color);
			material.set_float4("specular_color", pmx_material.def.specular_color);
			material.set_float4("edge_color", pmx_material.def.edge_color);
			material.set_float("roughness", 0.8f);
			material.set_float("metalness", 0.1f);
			material.set_float("metalness", 0.1f);
			if (auto texture = import_texture(pmx_material.def.diffuse_texture_index))
				material.set_texture("BaseMap", texture);
			if (auto texture = import_texture(pmx_material.def.sphere_texture_index))
				material.set_texture("SphereMap", texture);
			if (auto texture = import_texture(pmx_material.def.ramp_texture_index))
				material.set_texture("RampMap", texture);
		}

		//	アニメーション生成
		{
			//	初期姿勢用アニメーション
			{
				animation::data animation;
				animation.name = "default";
				animation.end_time = 1.0f;

				//	ルートノード登録
				animation.nodes.reserve(nodes.size());
				{
					animation.nodes.emplace_back();
					auto& na = animation.nodes.back();
					na.node_name = nodes[0].name;
					na.nodes.emplace_back();
					na.nodes.back().time = 0.0f;
					na.nodes.back().scale.x = ScaleFactorForMMDtoEMO;
					na.nodes.back().scale.y = ScaleFactorForMMDtoEMO;
					na.nodes.back().scale.z = ScaleFactorForMMDtoEMO;
					na.nodes.back().rotation = math::quaternionf::rotation_xyz(RotationFactorForMMDtoEMO.x, RotationFactorForMMDtoEMO.y, RotationFactorForMMDtoEMO.z).to_float4();
				}
				//	ボーン分のノードを登録
				for (auto& node : loader.get_nodes())
				{
					animation.nodes.emplace_back();
					auto& na = animation.nodes.back();
					na.node_name = node.name;
					na.nodes.emplace_back();
					na.nodes.back().time = 0.0f;
					na.nodes.back().scale = node.calculate_data.init_scale;
					na.nodes.back().rotation = node.calculate_data.init_rotation;
					na.nodes.back().translation = node.calculate_data.init_translation;
				}
				//	メッシュノード分登録
				for(auto& mesh : meshes)
				{
					animation.nodes.emplace_back();
					auto& na = animation.nodes.back();
					na.node_name = nodes[mesh.node_index].name;
					na.nodes.emplace_back();
				}
				animations.emplace_back(animation);
			}
			//	登録されているアニメーションを設定
			for(auto& pmx_animation : loader.get_animations())
			{
				animation::data animation;
				animation.name = pmx_animation.second.name;
				animation.end_time = pmx_animation.second.end_time;

				//	サイズ調整
				animation.nodes.reserve(nodes.size());

				//	ルートノード登録
				{
					animation.nodes.emplace_back();
					auto& aa = animation.nodes.back();
					aa.node_name = nodes[0].name;
					aa.nodes.emplace_back();
					auto& sa = aa.nodes.back();
					sa.scale.x = ScaleFactorForMMDtoEMO;
					sa.scale.y = ScaleFactorForMMDtoEMO;
					sa.scale.z = ScaleFactorForMMDtoEMO;
					sa.rotation = math::quaternionf::rotation_xyz(RotationFactorForMMDtoEMO.x, RotationFactorForMMDtoEMO.y, RotationFactorForMMDtoEMO.z).to_float4();
					aa.nodes.emplace_back();
					auto& ea = aa.nodes.back();
					ea.time = animation.end_time;
					ea.scale.x = ScaleFactorForMMDtoEMO;
					ea.scale.y = ScaleFactorForMMDtoEMO;
					ea.scale.z = ScaleFactorForMMDtoEMO;
					ea.rotation = math::quaternionf::rotation_xyz(RotationFactorForMMDtoEMO.x, RotationFactorForMMDtoEMO.y, RotationFactorForMMDtoEMO.z).to_float4();
				}

				//	ボーン分のノードを登録
				for (size_t node_index = 0; node_index < pmx_animation.second.nodes.size(); ++node_index)
				{
					animation.nodes.emplace_back().node_name = loader.get_nodes()[node_index].name;
				}
				float sampling_rate = system_units::convert_fps_to_sec(1.0f);
				float sampling_time = 0;
				for(sampling_time = 0; sampling_time <= animation.end_time; sampling_time += sampling_rate)
				{
					std::vector<pmx_model::node_animation_data> node_datas;
					loader.compute_animation(animation.name, sampling_time, node_datas);

					UINT node_index = 1;
					for (auto& node : node_datas)
					{
						auto& animation_nodes = animation.nodes[node_index++];
						animation_nodes.nodes.emplace_back();
						auto& na = animation_nodes.nodes.back();
						na.time = sampling_time;
						na.scale = node.scale;
						na.rotation = node.rotation;
						na.translation = node.translation;
					}
				}
				if (sampling_time > animation.end_time)
				{
					std::vector<pmx_model::node_animation_data> node_datas;
					loader.compute_animation(animation.name, animation.end_time, node_datas);

					UINT node_index = 1;
					for (auto& node : node_datas)
					{
						auto& animation_nodes = animation.nodes[node_index++];
						animation_nodes.nodes.emplace_back();
						auto& na = animation_nodes.nodes.back();
						na.time = animation.end_time;
						na.scale = node.scale;
						na.rotation = node.rotation;
						na.translation = node.translation;
					}
				}

				//	メッシュノード分登録
				for (auto& mesh : meshes)
				{
					animation.nodes.emplace_back();
					auto& aa = animation.nodes.back();
					aa.node_name = nodes[mesh.node_index].name;
					aa.nodes.emplace_back();
					auto& sa = aa.nodes.back();
					aa.nodes.emplace_back();
					auto& ea = aa.nodes.back();
					ea.time = animation.end_time;
				}
				animations.emplace_back(animation);
			}
		}

		//	EMOに変換したのでファイルパスを改めて設定
		path.replace_extension(model_resource::extension);
		resource.set_file_path(path.string());

		//	コンバートし直しの時は既存の .emo から UUID とマテリアルを引き継ぐ
		data_converter::inherit_existing_model(resource);

		data_converter::assign_material_paths(resource.get_materials_for_editor(), resource.get_file_path());
		return true;
	}

}

std::shared_ptr<pmx_model> data_converter::mmd::load_pmx_model(const std::filesystem::path& path)
{
	//	ファイル読み込み
	std::ifstream	read_file;
	read_file.open(path, std::ios::in | std::ios::binary);
	if (!read_file)
		return nullptr;

	std::string	file_buffer;
	file_buffer = std::string(std::istreambuf_iterator<char>(read_file), std::istreambuf_iterator<char>());

	pmx_loader loader;
	std::string directory = path.parent_path().string();
	if (!loader.load(file_buffer.data(), file_buffer.size(), directory))
		return nullptr;

	return std::make_shared<pmx_model>(render_data::instance()->get_device().Get(), loader);
}

bool data_converter::mmd::convert(model_resource& resource, const convert_model_data& convert_data)
{
	std::filesystem::path path(convert_data.file_path);
	path.replace_extension("pmx");
	auto model = data_converter::mmd::load_pmx_model(path);
	if (!model)
		return false;

	return ::convert(resource, *model, convert_data);
}

bool data_converter::mmd::convert(animation_resource& resource, const convert_animation_data& convert_data)
{
	if (!convert_data.retarget_resource)
	{
		DEBUG_LOG_CATEGORY(core::logger::categorys::animation, "PMX Load NotFound Model");
		return false;
	}

	//	参照モデルが指定されていれば二段リターゲット
	if (!convert_data.retarget_profile.reference_model_path.empty())
		return ::retarget_from_reference(resource, convert_data);

	//	MMDモデルの場合、IK情報をアニメーション情報に変換するので、元データのPMXを使う
	std::filesystem::path pmx_path(convert_data.retarget_resource->get_file_path());
	pmx_path.replace_extension("pmx");
	auto model = ::acquire_pmx_model(pmx_path, convert_data.reference_cache);
	if (!model)
		return false;

	auto& nodes = convert_data.retarget_resource->get_nodes_for_editor();
	auto& meshes = convert_data.retarget_resource->get_meshes_for_editor();

	animation::data animation;
	if (!::bake_vmd(animation, *model, convert_data.file_path, nodes[0].name))
		return false;

	//	メッシュノード分登録
	for (auto& mesh : meshes)
	{
		auto& aa = animation.nodes.emplace_back();
		aa.node_name = nodes[mesh.node_index].name;
		aa.nodes.emplace_back();
		aa.nodes.emplace_back().time = animation.end_time;
	}

	//	アニメーション登録
	resource.add_animation_data(animation);
	return true;
}

#endif	//	defined(USE_IMGUI)
