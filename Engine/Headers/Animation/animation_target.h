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
		//	@tool	クリップ一覧 (トラックの並びは get_rest_pose のノードと同じ)
		virtual const std::vector<animation::data>& get_clips() const = 0;

		//	@tool	ノードの初期姿勢 (要素数がノード数)
		const std::vector<animation::node>& get_rest_pose() const { return rest_pose; }

		//	@tool	モーフ名一覧 (pose::morphs の並び)
		const std::vector<std::string>& get_morph_names() const { return morph_names; }

	public:
		virtual ~target() = default;

	protected:
		std::vector<animation::node> rest_pose;	//	@tool	ノードの初期姿勢
		std::vector<std::string> morph_names;	//	@tool	モーフ名一覧
	};

	using target_ptr = std::shared_ptr<const target>;

	//	@tool	アニメーターの出力
	struct pose
	{
		std::vector<animation::node> nodes;	//	@tool	ノードの姿勢 (target のノードの並び)
		std::vector<float> morphs;			//	@tool	モーフの重み (target のモーフの並び)
	};

}	//	namespace animation