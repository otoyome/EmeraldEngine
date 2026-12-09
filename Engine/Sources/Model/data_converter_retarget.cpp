#include "Model/data_converter_retarget.h"

#if defined(USE_IMGUI)

namespace
{
	//	ソースのアニメーションに基準スケーリングとボーン補正を適用
	void adjust_source_nodes(const model_instance& source_model_instance,
							 const model_instance& dest_model_instance,
							 const data_converter::retarget::node_pair_list& retarget_node_indices,
							 const retarget_profile& profile,
							 std::vector<model_instance::node_animation>& nodes)
	{
		auto& bone_map = profile.bone_map;
		for (UINT index = 0; index < nodes.size(); ++index)
		{
			if (source_model_instance.get_nodes()[index].parent_index == model_resource::invalid_id)
			{
				nodes[index].scale.x *= profile.base_scaling.x;
				nodes[index].scale.y *= profile.base_scaling.y;
				nodes[index].scale.z *= profile.base_scaling.z;
				continue;
			}

			//	ボーン補助
			for (auto& retarget_node_index : retarget_node_indices)
			{
				if (retarget_node_index.second != index)
					continue;

				auto& name = dest_model_instance.get_nodes()[retarget_node_index.first].name;
				auto it = bone_map.find(name);
				if (it == bone_map.end())
					continue;

				auto& data = it->second;

				math::matrixf LocalMatrix;
				LocalMatrix = math::matrixf::scaling(nodes[index].scale.x, nodes[index].scale.y, nodes[index].scale.z);
				LocalMatrix *= math::matrixf::rotation_quaternion(math::quaternionf(nodes[index].rotation));
				LocalMatrix *= math::matrixf::translation(nodes[index].translation.x, nodes[index].translation.y, nodes[index].translation.z);

				math::matrixf AdjustMatrix;
				AdjustMatrix = math::matrixf::scaling(data.scale.x, data.scale.y, data.scale.z);
				AdjustMatrix *= math::matrixf::rotation_quaternion(math::quaternionf(data.rotation));
				AdjustMatrix *= math::matrixf::translation(data.translation.x, data.translation.y, data.translation.z);

				math::vector3f Scale, Translation;
				math::quaternionf Rotation;
				(AdjustMatrix * LocalMatrix).decompose(Scale, Rotation, Translation);

				nodes[index].scale = Scale.to_float3();
				nodes[index].rotation = Rotation.to_float4();
				nodes[index].translation = Translation.to_float3();
			}
		}
	}
}

data_converter::retarget::node_pair_list data_converter::retarget::compute_node_list(model_instance& source_model_instance, model_instance& dest_model_instance, const retarget_profile& retarget_profile)
{
	std::vector<std::pair<size_t, size_t>> node_lists;

	//	リターゲッティング用に存在するノードリスト算出
	auto& destination_nodes = dest_model_instance.get_nodes();
	for (UINT destination_node_index = 0; destination_node_index < destination_nodes.size(); ++destination_node_index)
	{
		auto& destination_node = destination_nodes[destination_node_index];

		//	ソース側がノードを持っているか判定
		size_t source_node_index = source_model_instance.get_node_index_by_name(destination_node.name);
		if (source_node_index == model_resource::invalid_id)
		{
			//	無ければリターゲットボーンマップから検索
			auto it = retarget_profile.bone_map.find(destination_node.name);
			if (it != retarget_profile.bone_map.end())
			{
				source_node_index = source_model_instance.get_node_index_by_name(it->second.target_name);
			}
		}
		if (source_node_index == model_resource::invalid_id)
			continue;

		node_lists.emplace_back(std::make_pair(destination_node_index, source_node_index));
	}

	return node_lists;
}

bool data_converter::retarget::normal_retarget(animation_resource& animation_resource,
											   model_instance& source_model_instance,
											   model_instance& dest_model_instance,
											   size_t source_animation_index,
											   const node_pair_list& retarget_node_indices,
											   const retarget_profile& profile)
{
	auto& source_animations = source_model_instance.get_resource()->get_animations();
	auto& source_animation = source_animations[source_animation_index];

	animation::data dest_animation;
	dest_animation.name = source_animation.name;
	dest_animation.end_time = source_animation.end_time;
	dest_animation.nodes.resize(dest_model_instance.get_nodes().size());
	for (auto& retarget_node_index : retarget_node_indices)
	{
		auto& dest_node_index = retarget_node_index.first;
		auto& source_node_index = retarget_node_index.second;
		auto& dest_instance_node = dest_model_instance.get_nodes()[dest_node_index];
		auto& source_instance_node = source_model_instance.get_nodes()[source_node_index];

		//	初期姿勢に変換
		std::vector<model_instance::node_animation> dest_animation_nodes;
		{
			std::vector<model_instance::node_animation> source_nodes;
			dest_model_instance.compute_animation_nodes(dest_animation_nodes, 0, 0.0f);
			source_model_instance.compute_animation_nodes(source_nodes, 0, 0.0f);
			::adjust_source_nodes(source_model_instance, dest_model_instance, retarget_node_indices, profile, source_nodes);

			dest_model_instance.set_node_poses(dest_animation_nodes);
			source_model_instance.set_node_poses(source_nodes);

			dest_model_instance.update_transform(math::transformd::identity());
			source_model_instance.update_transform(math::transformd::identity());
		}

		//	バインド行列を生成
		math::matrixf SourceParentMatrix;
		if (source_instance_node.parent_index != model_resource::invalid_id)
		{
			auto& parent_instance_node = source_model_instance.get_nodes()[source_instance_node.parent_index];
			SourceParentMatrix = math::matrixf(parent_instance_node.global_transform);
		}
		math::matrixf SourceMatrix(source_instance_node.global_transform);
		math::matrixf InverseSourceMatrix = SourceMatrix.inverted();

		math::matrixf DestParentMatrix;
		if (dest_instance_node.parent_index != model_resource::invalid_id)
		{
			auto& parent_instance_node = dest_model_instance.get_nodes()[dest_instance_node.parent_index];
			DestParentMatrix = math::matrixf(parent_instance_node.global_transform);
		}
		math::matrixf DestMatrix(dest_instance_node.global_transform);
		math::matrixf InverseDestParentMatrix = DestParentMatrix.inverted();

		math::matrixf DestRelativeMatrix = DestMatrix * InverseSourceMatrix;
		math::matrixf SourceRelativeParentMatrix = SourceParentMatrix * InverseDestParentMatrix;

		//	適応ロックフラグ
		bool is_lock_scale = false, is_lock_rotation = false, is_lock_translation = false;
		{
			//	ボーンマップに無いノードはロック無しとして扱う
			auto bone_it = profile.bone_map.find(dest_instance_node.name);
			if (bone_it != profile.bone_map.end())
			{
				auto& bone_data = bone_it->second;
				is_lock_scale = bone_data.is_lock_scale;
				is_lock_rotation = bone_data.is_lock_rotation;
				is_lock_translation = bone_data.is_lock_translation;
			}
		}

		//	フレーム数分処理
		std::vector<model_instance::node_animation> nodes;
		auto& dest_animation_node = dest_animation.nodes[dest_node_index];
		for (float sampling_time = 0; sampling_time <= source_animation.end_time; sampling_time += data_converter::animation_sampling_rate)
		{
			//	全体のアニメーション更新
			source_model_instance.compute_animation_nodes(nodes, source_animation_index, sampling_time);
			::adjust_source_nodes(source_model_instance, dest_model_instance, retarget_node_indices, profile, nodes);
			source_model_instance.set_node_poses(nodes);
			source_model_instance.update_transform(math::transformd::identity());

			//	親の初期行列からの差分を求めて納入
			math::matrixf LocalMatrix(source_instance_node.local_transform);
			LocalMatrix = DestRelativeMatrix * LocalMatrix * SourceRelativeParentMatrix;

			math::vector3f Scale, Translation;
			math::quaternionf Rotation;
			LocalMatrix.decompose(Scale, Rotation, Translation);

			//	ロックされた要素は初期姿勢の値を使う
			auto& na = dest_animation_node.nodes.emplace_back();
			na.time = sampling_time;
			if (!is_lock_scale)
				na.scale = Scale.to_float3();
			else
				na.scale = dest_animation_nodes[dest_node_index].scale;
			if (!is_lock_rotation)
				na.rotation = Rotation.to_float4();
			else
				na.rotation = dest_animation_nodes[dest_node_index].rotation;
			if (!is_lock_translation)
				na.translation = Translation.to_float3();
			else
				na.translation = dest_animation_nodes[dest_node_index].translation;
		}
	}

	//	対応ノードが無かったノードは初期姿勢のキーを置く
	for (UINT index = 0; index < dest_animation.nodes.size(); ++index)
	{
		auto& animation_node = dest_animation.nodes[index];
		auto& da = dest_model_instance.get_resource()->get_nodes()[index];
		animation_node.node_name = da.name;
		if (!animation_node.nodes.empty())
			continue;

		auto& na = animation_node.nodes.emplace_back();
		na.time = 0.0f;
		na.scale = da.scale;
		na.rotation = da.rotation;
		na.translation = da.translation;
	}

	//	リソースに追加
	animation_resource.add_animation_data(dest_animation);
	return true;
}

bool data_converter::retarget::global_retarget(animation_resource& animation_resource,
											   model_instance& source_model_instance,
											   model_instance& dest_model_instance,
											   size_t source_animation_index,
											   const node_pair_list& retarget_node_indices,
											   const retarget_profile& profile)
{
	auto& source_animations = source_model_instance.get_resource()->get_animations();
	if (source_animation_index >= source_animations.size())
		return false;
	auto& source_animation = source_animations[source_animation_index];

	auto& dest_resource_nodes = dest_model_instance.get_resource()->get_nodes();
	const size_t dest_node_count = dest_resource_nodes.size();

	//	出力先ノード番号から対応するソースノード番号を引く表。親の無いノードは対象外
	std::vector<size_t> source_index_map(dest_node_count, model_resource::invalid_id);
	for (auto& retarget_node_index : retarget_node_indices)
	{
		if (dest_resource_nodes[retarget_node_index.first].parent_index == model_resource::invalid_id)
			continue;
		source_index_map[retarget_node_index.first] = retarget_node_index.second;
	}

	//	リソースの初期姿勢から親順にグローバル行列を作り、祖先に対応ノードがあるかを調べる
	//	祖先に対応ノードが無く、移動ロックも無いノードだけ移動を適用する
	std::vector<math::matrixf> dest_rest_local(dest_node_count), dest_rest_global(dest_node_count);
	std::vector<bool> has_mapped_ancestor(dest_node_count, false);
	std::vector<bool> is_lock_rotation(dest_node_count, false);
	std::vector<bool> is_apply_translation(dest_node_count, false);
	for (size_t index = 0; index < dest_node_count; ++index)
	{
		auto& node = dest_resource_nodes[index];
		dest_rest_local[index] = math::matrixf::affine_transformation(node.scale, math::quaternionf(node.rotation), node.translation);
		dest_rest_global[index] = dest_rest_local[index];
		if (node.parent_index != model_resource::invalid_id)
		{
			assert(node.parent_index < index);
			dest_rest_global[index] = dest_rest_local[index] * dest_rest_global[node.parent_index];
			has_mapped_ancestor[index] = has_mapped_ancestor[node.parent_index] || source_index_map[node.parent_index] != model_resource::invalid_id;
		}

		bool is_lock_translation = false;
		auto it = profile.bone_map.find(node.name);
		if (it != profile.bone_map.end())
		{
			is_lock_rotation[index] = it->second.is_lock_rotation;
			is_lock_translation = it->second.is_lock_translation;
		}
		is_apply_translation[index] = !has_mapped_ancestor[index] && !is_lock_translation;
	}

	//	ソースの初期グローバル行列
	std::vector<math::matrixf> source_rest_global;
	{
		auto& source_resource_nodes = source_model_instance.get_resource()->get_nodes();
		std::vector<model_instance::node_animation> rest_nodes(source_resource_nodes.size());
		for (size_t index = 0; index < rest_nodes.size(); ++index)
		{
			rest_nodes[index].scale = source_resource_nodes[index].scale;
			rest_nodes[index].rotation = source_resource_nodes[index].rotation;
			rest_nodes[index].translation = source_resource_nodes[index].translation;
		}
		::adjust_source_nodes(source_model_instance, dest_model_instance, retarget_node_indices, profile, rest_nodes);
		source_model_instance.set_node_poses(rest_nodes);
		source_model_instance.update_transform(math::transformd::identity());

		source_rest_global.reserve(source_model_instance.get_nodes().size());
		for (auto& node : source_model_instance.get_nodes())
			source_rest_global.emplace_back(math::matrixf(node.global_transform));
	}

	//	移動を適用するノードは、初期姿勢の高さの比で移動量を合わせる(体格差で足が滑らない様に)
	std::vector<float> translation_scale(dest_node_count, 1.0f);
	for (size_t index = 0; index < dest_node_count; ++index)
	{
		const size_t source_index = source_index_map[index];
		if (!is_apply_translation[index] || source_index == model_resource::invalid_id)
			continue;

		math::vector3f scale, source_rest_translation, dest_rest_translation;
		math::quaternionf rotation;
		source_rest_global[source_index].decompose(scale, rotation, source_rest_translation);
		dest_rest_global[index].decompose(scale, rotation, dest_rest_translation);

		constexpr float MinHeight = 1.0e-4f;
		if (source_rest_translation.y > MinHeight && dest_rest_translation.y > MinHeight)
			translation_scale[index] = dest_rest_translation.y / source_rest_translation.y;
	}

	animation::data dest_animation;
	dest_animation.name = source_animation.name;
	dest_animation.end_time = source_animation.end_time;
	dest_animation.nodes.resize(dest_node_count);
	for (size_t index = 0; index < dest_node_count; ++index)
		dest_animation.nodes[index].node_name = dest_resource_nodes[index].name;

	std::vector<model_instance::node_animation> source_nodes;
	std::vector<math::matrixf> dest_global(dest_node_count);
	//	ソースの現在のグローバル行列を求め、出力先の全ノードのキーを追加
	auto sample = [&](float sampling_time)
	{
		source_model_instance.compute_animation_nodes(source_nodes, source_animation_index, sampling_time);
		::adjust_source_nodes(source_model_instance, dest_model_instance, retarget_node_indices, profile, source_nodes);
		source_model_instance.set_node_poses(source_nodes);
		source_model_instance.update_transform(math::transformd::identity());

		//	親から順に出力先のグローバル行列を組み立てる
		for (size_t index = 0; index < dest_node_count; ++index)
		{
			auto& rest_node = dest_resource_nodes[index];
			math::matrixf parent_global;
			if (rest_node.parent_index != model_resource::invalid_id)
				parent_global = dest_global[rest_node.parent_index];

			const size_t source_index = source_index_map[index];
			if (source_index == model_resource::invalid_id)
			{
				//	対応ボーンが無いノードは初期姿勢のまま
				dest_global[index] = dest_rest_local[index] * parent_global;
				continue;
			}

			math::vector3f source_scale, source_translation, source_rest_scale, source_rest_translation, dest_rest_scale, dest_rest_translation;
			math::quaternionf source_rotation, source_rest_rotation, dest_rest_rotation;
			math::matrixf(source_model_instance.get_nodes()[source_index].global_transform).decompose(source_scale, source_rotation, source_translation);
			source_rest_global[source_index].decompose(source_rest_scale, source_rest_rotation, source_rest_translation);
			dest_rest_global[index].decompose(dest_rest_scale, dest_rest_rotation, dest_rest_translation);

			//	ソースのワールド空間での回転変化量を、出力先の初期姿勢に掛ける
			const math::matrixf delta_rotation = math::matrixf::rotation_quaternion(source_rest_rotation).inverted() * math::matrixf::rotation_quaternion(source_rotation);
			const math::matrixf global_rotation = math::matrixf::rotation_quaternion(dest_rest_rotation) * delta_rotation;
			const math::vector3f global_translation = dest_rest_translation + (source_translation - source_rest_translation) * translation_scale[index];

			//	組み立てたグローバル行列を、出力先の親の現在のグローバル行列でローカルに戻す
			const math::matrixf global_matrix = math::matrixf::scaling(dest_rest_scale.x, dest_rest_scale.y, dest_rest_scale.z) * global_rotation * math::matrixf::translation(global_translation);
			const math::matrixf local_matrix = global_matrix * parent_global.inverted();

			math::vector3f scale, translation;
			math::quaternionf rotation;
			local_matrix.decompose(scale, rotation, translation);

			//	スケールは常に初期値、回転はロック時のみ初期値、移動は適用ノード以外は初期値(ボーンの長さを保つ)
			auto& na = dest_animation.nodes[index].nodes.emplace_back();
			na.time = sampling_time;
			na.scale = rest_node.scale;
			na.rotation = is_lock_rotation[index] ? rest_node.rotation : rotation.normalized().to_float4();
			na.translation = is_apply_translation[index] ? translation.to_float3() : rest_node.translation;

			//	ロック適用後の値で、子の為にグローバル行列を更新
			dest_global[index] = math::matrixf::affine_transformation(na.scale, math::quaternionf(na.rotation), na.translation) * parent_global;
		}
	};

	//	サンプリング間隔ごとに処理し、終端がずれた場合は最後のフレームを追加
	float sampling_time = 0.0f;
	for (; sampling_time <= dest_animation.end_time; sampling_time += data_converter::animation_sampling_rate)
		sample(sampling_time);
	if (sampling_time > dest_animation.end_time)
		sample(dest_animation.end_time);

	//	対応ノードが無かったノードは初期姿勢のキーを置く
	for (size_t index = 0; index < dest_node_count; ++index)
	{
		auto& animation_node = dest_animation.nodes[index];
		if (!animation_node.nodes.empty())
			continue;

		auto& rest_node = dest_resource_nodes[index];
		auto& na = animation_node.nodes.emplace_back();
		na.time = 0.0f;
		na.scale = rest_node.scale;
		na.rotation = rest_node.rotation;
		na.translation = rest_node.translation;
	}

	//	リソースに追加
	animation_resource.add_animation_data(dest_animation);
	return true;
}

#endif	//	defined(USE_IMGUI)
