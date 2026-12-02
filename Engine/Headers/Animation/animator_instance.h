#pragma once

#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Animation/animation_target.h"
#include "Animation/animator_desc.h"
#include "Animation/animator_resource.h"
#include "System/state_graph.h"

namespace animator
{
	class instance;

	//	アニメーション再生ステート
	class animation_state_node : public state_graph::state_node
	{
	public:
		//	クリップ番号取得
		size_t get_clip() const { return clip; }

		//	ループフラグ取得
		bool is_loop() const { return loop; }

	public:
		animation_state_node(const instance& owner, size_t clip, bool loop);

		//	正規化時間からクリップの再生時間
		float compute_clip_time(double normalized, float end_time) const;

		//	ステートの秒数
		state_graph::seconds compute_length_seconds(const state_graph::active_state& state) const override;

		//	ブレンドツリーの葉(クリップ)の秒数
		state_graph::seconds compute_child_length_seconds(std::string_view child_name) const override;

	private:
		const instance& owner;								//	オーナー
		size_t clip = animation::target::invalid_index;		//	クリップID
		bool loop = true;									//	ループするか
	};

	//	アニメーターインスタンス
	class instance : public state_graph::graph
	{
	public:
		//	アニメーション対象取得
		const animation::target_ptr& get_target() const { return target; }

		//	アニメーターリソース取得
		const animator_resource_ptr& get_animator_resource() const { return source; }

		//	クリップ取得
		const animation::data* get_clip(size_t index) const;

	public:
		explicit instance(animation::target_ptr target);
		~instance() override;

		//	構築
		bool build(animator_resource_ptr source);
		bool build(const data& source);

		//	姿勢算出
		bool evaluate(animation::pose& out) const;

		//	クリップ検索
		size_t find_clip(std::string_view name) const;

	protected:
		//	ステートノード生成
		std::shared_ptr<state_graph::state_node> create_state_node(state_graph::data::id state_index, const state_graph::data::state& source) override;

	private:
		//	1 クリップ分の姿勢を重み付きで足し込む
		void accumulate(size_t clip_index, float weight, double normalized, const animation_state_node& state) const;

	private:
		animation::target_ptr target;							//	アニメーション対象
		animator_resource_ptr source;							//	アニメーターリソース
		std::unordered_map<core::hash_key, size_t> clip_lookup;	//	クリップ名参照テーブル
		std::vector<std::vector<size_t>> morph_slots;			//	モーフトラック番号

	private:	//	作業用
		const std::vector<data::animation>* building_animations;	//	構築用
		mutable std::vector<animation::node> sample_pose;			//	サンプリングノード情報
		mutable std::vector<animation::morph> sample_morphs;		//	サンプリングモーフ情報
		mutable animation::pose blend_pose;							//	ブレンドポーズ情報
		mutable float total_weight = 0.0f;							//	合計ウェイト
	};

	using instance_ptr = std::shared_ptr<instance>;

}	//	namespace animator