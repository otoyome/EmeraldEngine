#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "System/StateGraph/desc.h"
#include "System/StateGraph/variable_container.h"

namespace state_graph
{
	class blend_tree;
	class layer;
	class machine_node;
	class node;
	struct active_state;

	//	フルパスからハッシュ生成
	core::hash_key generate_path_hash(std::string_view full_path);

	//	遷移先
	struct target
	{
		state_graph::node* node = nullptr;	//	遷移先のステート
		bool exit = false;					//	Exitステートか？
	};

	//	遷移条件
	struct condition
	{
		core::hash_key variable = 0;								//	名前ハッシュ
		variable_types type = variable_types::none;					//	変数の型
		desc::condition_modes mode = desc::condition_modes::equal;	//	比較方法
		variable_value value;										//	値
	};

	//	遷移情報
	struct transition
	{
		state_graph::target target;				//	遷移先
		std::optional<exit_timing> exit_time;	//	終了待ち
		normalized_time duration;				//	フェード時間
		normalized_time offset;					//	遷移先の開始位置
		bool can_transition_to_self = false;	//	AnyState遷移で、今と同じステートへの遷移を許可するか？
		std::vector<condition> conditions;		//	遷移条件
	};

	//	ノード基底
	class node
	{
		friend class machine_node;
		friend class layer;

	public:
		//	識別子取得
		std::uint32_t get_id() const { return id; }

		//	オーナー取得
		machine_node* get_parent() const { return parent; }

		//	深度取得
		std::uint32_t get_depth() const { return depth; }

		//	入退場時通知キー取得/設定
		core::hash_key get_enter_notify() const { return enter_notify; }
		core::hash_key get_exit_notify() const { return exit_notify; }
		void set_notifies(std::string_view enter, std::string_view exit);

		//	マシンステートか？
		virtual bool is_machine() const { return false; }

	public:
		node() {}
		virtual ~node() {}
		virtual void on_initialize() {}
		virtual void on_finalize() {}

		virtual void enter() {}
		virtual void exit() {}

	private:
		std::uint32_t id = 0;						//	識別子
		machine_node* parent = nullptr;				//	オーナー
		std::uint32_t depth = 0;					//	ルートからの深さ
		core::hash_key enter_notify = 0;			//	入場時に送る通知キー
		core::hash_key exit_notify = 0;				//	退場時に送る通知キー
	};

	//	ステートノード
	class state_node : public node
	{
	public:
		//	ブレンドツリー取得/設定
		const blend_tree* get_blend_tree() const { return blend; }
		void set_blend_tree(const blend_tree* tree) { blend = tree; }

		//	タグ取得/設定
		core::hash_key get_tag_hash() const { return tag_hash; }
		void set_tag(std::string_view tag) { tag_hash = tag.empty() ? 0 : core::generate_hash(tag); }

		//	再生速度設定/取得
		float get_speed() const { return speed; }
		void set_speed(float speed) { this->speed = speed; }

		//	再生速度設定/取得
		core::hash_key get_speed_variable() const { return speed_variable; }
		void set_speed_variable(std::string_view name) { speed_variable = name.empty() ? 0 : core::generate_hash(name); }

		//	更新時通知キー取得/設定
		core::hash_key get_update_notify() const { return update_notify; }
		void set_update_notify(std::string_view notify) { update_notify = notify.empty() ? 0 : core::generate_hash(notify); }

		//	遷移リスト取得/設定
		const std::vector<transition>& get_transitions() const { return transitions; }
		void add_transition(const transition& source) { transitions.emplace_back(source); }

	public:
		state_node() {}
		~state_node() override {}

		virtual void update(float elapsed_time) {}

		//	ノード秒数算出
		virtual seconds compute_length_seconds(const active_state& state) const;

		//	ブレンドツリーの葉の長さ
		virtual seconds compute_child_length_seconds(std::string_view child_name) const { return {}; }

	private:
		core::hash_key tag_hash = 0;			//	タグ
		float speed = 1.0f;						//	再生速度
		core::hash_key speed_variable = 0;		//	再生速度変数
		core::hash_key update_notify = 0;		//	更新時通知キー
		std::vector<transition> transitions;	//	遷移リスト
		const blend_tree* blend = nullptr;		//	ブレンドツリー
	};

	//	マシンステートノード
	class machine_node : public node
	{
		friend class layer;

	public:
		bool is_machine() const override { return true; }

		//	デフォルトの遷移情報取得/設定
		const state_graph::target& get_default_target() const { return default_target; }
		void set_default_target(const state_graph::target& target) { default_target = target; }

		//	Entry遷移情報取得/設定
		const std::vector<transition>& get_entry_transitions() const { return entry_transitions; }
		void add_entry_transition(const transition& source) { entry_transitions.emplace_back(source); }

		//	Exit遷移情報取得/設定
		const std::vector<transition>& get_exit_transitions() const { return exit_transitions; }
		void add_exit_transition(const transition& source) { exit_transitions.emplace_back(source); }

		//	Any遷移情報取得/設定
		const std::vector<transition>& get_any_state_transitions() const { return any_state_transitions; }
		void add_any_state_transition(const transition& source) { any_state_transitions.emplace_back(source); }

		//	子ノード取得
		const std::vector<std::shared_ptr<state_graph::node>>& get_children() const { return children; }

	public:
		machine_node();
		~machine_node() override;

		void on_finalize() override;

	public:
		//	子ノード追加
		bool add_child(std::shared_ptr<state_graph::node> node);

		//	子供クリア
		void clear_children();

	private:
		std::vector<std::shared_ptr<state_graph::node>> children;	//	子ノードリスト
		target default_target;										//	デフォルトの遷移先
		std::vector<transition> entry_transitions;					//	Entryからの遷移リスト
		std::vector<transition> exit_transitions;					//	Exit後の遷移リスト
		std::vector<transition> any_state_transitions;				//	Anyからの遷移リスト
	};

}	//	namespace state_graph
