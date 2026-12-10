#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Animation/animation_resource.h"

namespace animation
{
	//	アニメーション対象
	class target
	{
	public:
		static constexpr size_t invalid_index = static_cast<size_t>(-1);

	public:
		//	クリップ一覧取得
		virtual animation::clip_list_ptr get_clips() const = 0;

		//	ノード名一覧取得
		const std::vector<std::string>& get_node_names() const { return node_names; }

		//	ノードの初期姿勢取得
		const std::vector<animation::node>& get_rest_pose() const { return rest_pose; }

		//	ノードの親番号一覧取得
		const std::vector<size_t>& get_parent_indices() const { return parent_indices; }

		//	モーフ名一覧取得
		const std::vector<std::string>& get_morph_names() const { return morph_names; }

	public:
		virtual ~target() = default;

	protected:
		std::vector<std::string> node_names;	//	ノード名一覧
		std::vector<animation::node> rest_pose;	//	ノードの初期姿勢
		std::vector<size_t> parent_indices;		//	ノードの親番号一覧
		std::vector<std::string> morph_names;	//	モーフ名一覧
	};

	using target_ptr = std::shared_ptr<const target>;

	//	ルートモーション情報
	struct root_motion
	{
		size_t node = target::invalid_index;				//	ルートノード
		math::float3 translation = { 0.0f, 0.0f, 0.0f };	//	移動
		math::float4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };	//	回転
	};

	//	アニメーターの出力
	struct pose
	{
		std::vector<animation::node> nodes;	//	ノードの姿勢
		std::vector<float> morphs;			//	モーフの重み
		root_motion root;					//	ルートモーション
	};

}	//	namespace animation