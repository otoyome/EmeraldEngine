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
	struct event_table;

	//	アニメーションイベントの通知情報
	struct event_args
	{
		instance& owner;								//	オーナー
		const state_graph::layer& source_layer;			//	発行レイヤー
		const animation_state_node& source_state;		//	発行ステートノード
		const state_graph::active_state& state;			//	再生中のステート情報
		const animation::event& event;					//	イベント本体
		size_t clip = animation::target::invalid_index;	//	発行クリップ番号
		float clip_weight = 1.0f;						//	ステート内でのクリップの重み
	};

	//	イベント関数
	using event_handler = std::function<void(const event_args&)>;

	//	イベントリスナー
	class event_listener
	{
	public:
		event_listener() = default;
		event_listener(std::weak_ptr<event_table> table, core::hash_key name, std::uint64_t id);
		event_listener(event_listener&& other) noexcept;
		event_listener& operator=(event_listener&& other) noexcept;
		~event_listener();

		event_listener(const event_listener&) = delete;
		event_listener& operator=(const event_listener&) = delete;

		//	登録解除
		void remove();

	private:
		std::weak_ptr<event_table> table;	//	オーナー
		core::hash_key name = 0;			//	イベント名ハッシュ
		std::uint64_t id = 0;				//	識別ID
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
		//	構築済みのイベント
		struct event_entry
		{
			core::hash_key name = 0;					//	関数名ハッシュ
			double phase = 0.0;							//	正規化時間
			const animation::event* source = nullptr;	//	イベント本体
		};

		//	ルートノードの親空間
		struct root_space
		{
			math::matrixf parent;			//	親のグローバル行列
			math::matrixf inverse_parent;	//	その逆行列
		};

	public:
		//	アニメーション対象取得
		const animation::target_ptr& get_target() const { return target; }

		//	アニメーターリソース取得
		const animator_resource_ptr& get_animator_resource() const { return source; }

		//	アニメーションクリップ取得
		const animation::clip* get_clip(size_t index) const;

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

		//	イベントリスナー登録
		[[nodiscard]] event_listener listen_event(std::string_view function_name, event_handler handler);

	protected:
		std::shared_ptr<state_graph::state_node> create_state_node(state_graph::data::id state_index, const state_graph::data::state& source) override;
		void on_state_advanced(const state_graph::layer& source_layer, const state_graph::active_state& state) override;

	private:
		//	姿勢を蓄積
		void accumulate(size_t clip_index, float weight, const state_graph::state_clock& clock, const animation_state_node& state) const;

		//	ルートモーションを取り出して積む
		void accumulate_root_motion(const animation::clip& clip, size_t node_index, const root_space& space, float weight, const state_graph::state_clock& clock, const animation_state_node& state) const;

	private:
		animation::target_ptr target;							//	アニメーション対象
		animation::clip_list_ptr clips;							//	実行用アニメーションクリップ
		animator_resource_ptr source;							//	アニメーターリソース
		std::unordered_map<core::hash_key, size_t> clip_lookup;	//	クリップ名参照テーブル
		std::vector<std::vector<size_t>> morph_slots;			//	モーフトラック番号
		std::vector<std::vector<event_entry>> clip_events;		//	イベントリスト
		std::shared_ptr<event_table> event_handlers;			//	イベントハンドル
		std::vector<size_t> root_nodes;							//	クリップごとのルートモーションのノード
		std::vector<root_space> root_spaces;					//	クリップごとのルートノードの親空間

	private:	//	作業用
		const std::vector<data::animation>* building_animations;				//	構築用
		mutable std::vector<animation::node> sample_pose;						//	サンプリングノード情報
		mutable std::vector<animation::morph> sample_morphs;					//	サンプリングモーフ情報
		mutable animation::pose blend_pose;										//	ブレンドポーズ情報
		mutable float total_weight = 0.0f;										//	合計ウェイト
		mutable math::float3 root_translation_sum = { 0.0f, 0.0f, 0.0f };		//	ルートの移動の合計
		mutable math::float4 root_rotation_sum = { 0.0f, 0.0f, 0.0f, 0.0f };	//	ルートの回転の合計
		mutable float root_node_weight = 0.0f;									//	ルートのノードを決めたクリップの重み
		mutable size_t root_node = animation::target::invalid_index;			//	一番重いクリップのルートのノード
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