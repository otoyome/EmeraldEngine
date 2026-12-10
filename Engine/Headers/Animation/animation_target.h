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

		//	モーフ名一覧取得
		const std::vector<std::string>& get_morph_names() const { return morph_names; }

	public:
		virtual ~target() = default;

	protected:
		std::vector<std::string> node_names;	//	ノード名一覧
		std::vector<animation::node> rest_pose;	//	ノードの初期姿勢
		std::vector<std::string> morph_names;	//	モーフ名一覧
	};

	using target_ptr = std::shared_ptr<const target>;

	//	アニメーターの出力
	struct pose
	{
		std::vector<animation::node> nodes;	//	ノードの姿勢
		std::vector<float> morphs;			//	モーフの重み
	};

}	//	namespace animation