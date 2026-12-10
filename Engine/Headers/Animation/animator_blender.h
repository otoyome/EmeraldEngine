#pragma once

#include <memory>
#include <vector>

#include "Animation/animation_target.h"
#include "Animation/animator_instance.h"

namespace animator
{
	//	アニメーションクリップから姿勢をブレンド
	class blender
	{
	public:
		explicit blender(animation::target_ptr target);

		//	ブレンドした姿勢を求める
		bool blend(const std::vector<clip_play>& plays, animation::pose& out);

	private:
		animation::target_ptr target;					//	アニメーション対象
		animation::clip_list_ptr clips;					//	実行用アニメーションクリップ
		std::vector<std::vector<size_t>> morph_slots;	//	クリップごとのモーフトラックの出力先

	private:	//	作業用
		std::vector<animation::node> sample_pose;		//	サンプリングノード情報
		std::vector<animation::morph> sample_morphs;	//	サンプリングモーフ情報
		animation::pose sum_pose;						//	重み付きの合計
	};

	using blender_ptr = std::unique_ptr<blender>;

}	//	namespace animator