#pragma once

#if defined(USE_IMGUI)
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Animation/animator_desc.h"

namespace animator_graph_edit
{
	using id = state_graph::data::id;
	static constexpr id invalid_id = state_graph::data::invalid_id;

	//	遷移の持ち主
	enum class owner_kinds : std::uint8_t
	{
		state,		//	ステートの遷移
		entry,		//	マシンの Entry からの遷移
		any_state,	//	マシンの Any State からの遷移
		exit,		//	マシン (サブマシンのノード) から出る遷移
	};

	//	遷移の参照
	struct transition_ref
	{
		owner_kinds owner = owner_kinds::state;	//	持ち主の種類
		id owner_index = invalid_id;			//	持ち主のステート/マシン ID
		size_t index = 0;						//	遷移リスト内の番号

		bool operator==(const transition_ref&) const = default;
	};

	//	遷移リスト/遷移の取得 (無ければ nullptr)
	std::vector<state_graph::data::transition>* get_transition_list(state_graph::data& graph, owner_kinds owner, id owner_index);
	state_graph::data::transition* get_transition(state_graph::data& graph, const transition_ref& ref);

	//	新規データ (Base Layer とルートマシンを 1 つ持つ)
	animator::data create_default();

	//	整合を取る (animations の数をステート数に合わせる、レイヤーが無ければ作る)
	void normalize(animator::data& data);

	//	親マシン検索 (無ければ invalid_id)
	id find_parent_machine_of_state(const state_graph::data& graph, id state);
	id find_parent_machine_of_machine(const state_graph::data& graph, id machine);

	//	machine の配下 (子孫を含む) に入っているか
	bool contains_state(const state_graph::data& graph, id machine, id state);
	bool contains_machine(const state_graph::data& graph, id machine, id target);

	//	重複しない名前を作る (ステート/マシンは同じマシン内で重複させない)
	std::string make_unique_child_name(const state_graph::data& graph, id machine, std::string_view base);
	std::string make_unique_variable_name(const state_graph::data& graph, std::string_view base);
	std::string make_unique_layer_name(const state_graph::data& graph, std::string_view base);

	//	同じマシン内で、その名前を持つステート/マシンの数
	int count_child_name(const state_graph::data& graph, id machine, std::string_view name);

	//	追加 (追加した ID / 番号を返す)
	id add_state(animator::data& data, id machine, std::string_view name, int x, int y);
	id add_machine(animator::data& data, id parent, std::string_view name, int x, int y);
	size_t add_layer(animator::data& data, std::string_view name);

	//	削除 (参照している遷移も消し、ID を詰める)
	void remove_state(animator::data& data, id state);
	void remove_machine(animator::data& data, id machine);
	void remove_layer(animator::data& data, size_t layer);
	void remove_transitions_to(state_graph::data& graph, state_graph::data::target_kinds kind, id index);

	//	ブレンドツリー
	id add_blend_tree(state_graph::data& graph, id state);
	void remove_unused_blend_trees(state_graph::data& graph);

	//	変数 (名前/型の変更は、条件・速度変数・ブレンド変数の参照も合わせる)
	const state_graph::variable_definition* find_variable(const state_graph::data& graph, std::string_view name);
	state_graph::variable_value make_default_value(state_graph::variable_types type);
	size_t add_variable(state_graph::data& graph, state_graph::variable_types type);
	bool rename_variable(state_graph::data& graph, size_t index, std::string_view name);
	void change_variable_type(state_graph::data& graph, size_t index, state_graph::variable_types type);
	void remove_variable(state_graph::data& graph, size_t index);

	//	条件の値の型を変数の型に合わせる (変更したら true)
	bool fit_condition(const state_graph::data& graph, state_graph::data::condition& condition);

	//	変数の型に対する既定の比較方法
	state_graph::data::condition_modes default_condition_mode(state_graph::variable_types type);

}	//	namespace animator_graph_edit
#endif	//	defined(USE_IMGUI)
