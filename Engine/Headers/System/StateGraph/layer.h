#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "System/StateGraph/blend_tree.h"
#include "System/StateGraph/cross_fade.h"
#include "System/StateGraph/node.h"
#include "System/StateGraph/state_clock.h"

namespace state_graph
{
	class graph;
	enum class notify_kinds : std::uint8_t;

	//	再生中のステート
	struct active_state
	{
		state_node* node = nullptr;					//	ノード
		state_clock clock;							//	再生時間
		float weight = 1.0f;						//	レイヤー内での現在の重み
		float start_weight = 1.0f;					//	フェード開始時の重み
		std::vector<blend_weight> blend_weights;	//	ブレンドツリーの重み
	};

	//	レイヤー
	class layer
	{
		friend class graph;

	private:
		//	ステート変更リクエスト
		struct change_request
		{
			bool valid = false;
			state_graph::node* state = nullptr;
			seconds duration;
		};

		//	遷移中に通過したマシンの Entry / Exit情報
		struct machine_passage
		{
			machine_node* machine = nullptr;
			bool enter = false;
		};

#if defined(USE_IMGUI)
		//	デバッグ情報
		struct node_debug_info
		{
			std::string name;		//	名前
			std::string full_path;	//	フルパス
		};
#endif	//	defined(USE_IMGUI)

	public:
		using id = data::id;
		static constexpr id invalid_id = data::invalid_id;

	public:
		//	レイヤー名取得
		std::string_view get_name() const { return name; }

		//	オーナー取得
		graph& get_owner() { return owner; }
		const graph& get_owner() const { return owner; }

		//	現在のノード/アクティブステート
		state_node* get_current_state() const;
		const active_state* get_current_active_state() const;

		//	次のノード/アクティブステート
		state_node* get_next_state() const;
		const active_state* get_next_active_state() const;

		//	再生中のステートリスト取得
		const std::vector<active_state>& get_active_states() const { return active_states; }

		//	遷移中か？
		bool is_transitioning() const { return fade.is_active(); }

		//	ルート取得
		machine_node& get_root() { return root; }
		const machine_node& get_root() const { return root; }

		//	指定IDのステート取得
		state_node* get_state_node(id state_index) const { return state_index < state_nodes.size() ? state_nodes[state_index] : nullptr; }

#if	defined(USE_IMGUI)
		//	デバッグ用の名前/フルパス取得
		std::string_view get_node_name(const state_graph::node& target) const;
		std::string_view get_node_full_path(const state_graph::node& target) const;
#endif	//	defined(USE_IMGUI)

	public:
		layer(graph& owner, std::string_view name);
		virtual ~layer();

		layer(const layer&) = delete;
		layer& operator=(const layer&) = delete;

		//	ステート変更
		bool change_state(std::string_view key, seconds duration = {});
		bool change_state(state_graph::node* state, seconds duration = {});

	public:
		//	指定したマシンステートの中に入っているか？
		bool check_in_machine(std::string_view machine_full_path) const;

		//	ノード検索
		state_graph::node* find_node(std::string_view full_path) const;
		state_graph::node* find_node(core::hash_key full_path_hash) const;

	private:
		//	構築
		bool build(const data& source_data, id root_machine);

		//	更新
		void update(float elapsed_time);

		//	クリア
		void clear();

		//	Anyへの遷移を収集
		void collect_any_state_transitions(state_graph::node& node);

		//	ノード登録
		bool register_node(state_graph::node& target, const machine_node* parent, core::hash_key path_hash, std::string_view node_name);

		//	リクエスト処理
		bool apply_request();

		//	ステートを進める
		void advance_state(active_state& target, float elapsed_time);

		//	ブレンドウェイト更新
		void update_blend(active_state& target) const;

		//	遷移可能か判定
		bool try_transitions(const std::vector<const transition*>& transitions, bool any_state, const active_state* source);
		bool try_transitions(const std::vector<transition>& transitions, bool any_state, const active_state* source);
		bool try_transition(const transition& candidate, bool any_state, const active_state* source, std::vector<core::hash_key>& used_triggers);
		bool check_exit_time(const transition& candidate, const active_state* source) const;
		bool check_conditions(const std::vector<condition>& conditions, std::vector<core::hash_key>& used_triggers) const;

		//	遷移先を検索
		state_node* find_destination_state(state_graph::target target, std::vector<core::hash_key>& used_triggers, std::vector<machine_passage>& passages) const;

		//	遷移開始
		void start_transition(state_node* state, seconds duration, normalized_time offset, const std::vector<machine_passage>& passages);

		//	ノードをアクティブ/非アクティブに
		void activate(state_node* state, normalized_time offset, bool immediate, const std::vector<machine_passage>& passages);
		void deactivate(const active_state& target);

		//	フェード処理
		void update_fade(float elapsed_time);

		//	各タイミング事の通知処理
		void call_notify(core::hash_key notify, state_graph::node& source, notify_kinds kind, float elapsed_time, const active_state* state);

	private:
		//	ビルド処理
		condition convert_condition(const data::condition& source) const;
		target convert_target(const data::transition_target& source, id scope_machine) const;
		transition convert_transition(const data::transition& source, id scope_machine) const;

	private:
		graph& owner;													//	オーナー
		std::string name;												//	名前
		machine_node root;												//	ルートマシン

		std::uint32_t node_count = 0;									//	ノードの通し番号
		std::unordered_map<core::hash_key, state_graph::node*> lookup;	//	ノードの名前ハッシュテーブル
		std::vector<const transition*> any_state_transitions;			//	AnyState遷移を集めたリスト
		std::vector<state_node*> state_nodes;							//	ステートノードリスト
		std::vector<machine_node*> machine_nodes;						//	マシンノードリスト
		std::vector<std::unique_ptr<blend_tree>> blend_trees;			//	ブレンドツリーリスト

		std::vector<active_state> active_states;						//	アクティブステートリスト
		cross_fade fade;												//	遷移フェード
		change_request pending_request;									//	リクエストリスト

#if defined(USE_IMGUI)
		std::vector<node_debug_info> debug_infos;						//	デバッグ情報
#endif	//	defined(USE_IMGUI)
	};

}	//	namespace state_graph
