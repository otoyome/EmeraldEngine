#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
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
	class animation_state_node;

	//	再生クリップ
	struct clip_play
	{
		size_t clip = animation::target::invalid_index;	//	クリップ番号
		float weight = 0.0f;							//	重み
		float previous_time = 0.0f;						//	前回のクリップ内時間
		float current_time = 0.0f;						//	今回のクリップ内時間
		int loops = 0;									//	前回から先頭に戻った回数
		size_t state = 0;								//	再生中ステートの並び順
	};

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
		//	アニメーターリソース取得
		const animator_resource_ptr& get_animator_resource() const { return source; }

		//	アニメーションクリップ取得
		const animation::clip* get_clip(size_t index) const;

	public:
		explicit instance(animation::clip_list_ptr clips);
		~instance() override;

		//	構築
		bool build(animator_resource_ptr source);
		bool build(const data& source);

		//	今フレームのクリップ一覧を取得
		void collect_clip_plays(std::vector<clip_play>& out) const;

		//	クリップ検索
		size_t find_clip(std::string_view name) const;

	protected:
		std::shared_ptr<state_graph::state_node> create_state_node(state_graph::data::id state_index, const state_graph::data::state& source) override;

	private:
		animation::clip_list_ptr clips;							//	実行用アニメーションクリップ
		animator_resource_ptr source;							//	アニメーターリソース
		std::unordered_map<core::hash_key, size_t> clip_lookup;	//	クリップ名参照テーブル

	private:	//	作業用
		const std::vector<data::animation>* building_animations;	//	構築用
	};

	using instance_ptr = std::shared_ptr<instance>;

#if defined(USE_IMGUI)
	//	デバッグ表示用の登録情報
	struct debug_entry
	{
		std::weak_ptr<instance> target;	//	インスタンス
		std::string name;				//	表示名
	};

	//	デバッグ表示用に登録
	void register_debug_instance(const instance_ptr& target, std::string_view name);

	//	source を使っている実行中のインスタンス一覧
	std::vector<debug_entry> collect_debug_instances(const animator_resource_ptr& source);
#endif	//	defined(USE_IMGUI)

}	//	namespace animator