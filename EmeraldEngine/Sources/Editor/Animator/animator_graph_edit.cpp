#include "Editor/Animator/animator_graph_edit.h"

#if defined(USE_IMGUI)
#include <algorithm>
#include <functional>

namespace
{
	using data = state_graph::data;
	using id = animator_graph_edit::id;
	constexpr id invalid_id = animator_graph_edit::invalid_id;

	//	グラフ内のすべての遷移リストを処理
	void for_each_transition_list(data& graph, const std::function<void(std::vector<data::transition>&)>& function)
	{
		for (data::state& state : graph.states)
			function(state.transitions);
		for (data::machine& machine : graph.machines)
		{
			function(machine.entry_transitions);
			function(machine.exit_transitions);
			function(machine.any_state_transitions);
		}
	}

	//	グラフ内のすべての条件を処理
	void for_each_condition(data& graph, const std::function<void(std::vector<data::condition>&)>& function)
	{
		for_each_transition_list(graph, [&](std::vector<data::transition>& transitions)
		{
			for (data::transition& transition : transitions)
				function(transition.conditions);
		});
	}

	//	削除した ID より後ろを 1 つ詰める
	void shift_target(data::transition_target& target, data::target_kinds kind, id removed)
	{
		if (target.kind == kind && target.index != invalid_id && target.index > removed)
			--target.index;
	}

	//	グラフ内のすべての遷移先 (Entry のデフォルト含む) の ID を詰める
	void shift_all_targets(data& graph, data::target_kinds kind, id removed)
	{
		for_each_transition_list(graph, [&](std::vector<data::transition>& transitions)
		{
			for (data::transition& transition : transitions)
				shift_target(transition.target, kind, removed);
		});
		for (data::machine& machine : graph.machines)
			shift_target(machine.default_target, kind, removed);
	}

	//	ID リストから削除して、後ろの ID を詰める
	void erase_and_shift(std::vector<id>& ids, id removed)
	{
		ids.erase(std::remove(ids.begin(), ids.end(), removed), ids.end());
		for (id& value : ids)
		{
			if (value > removed)
				--value;
		}
	}

	//	サブツリーのステート/マシンを集める
	void collect_subtree(const data& graph, id machine, std::vector<id>& out_states, std::vector<id>& out_machines)
	{
		if (machine >= graph.machines.size())
			return;
		if (std::find(out_machines.begin(), out_machines.end(), machine) != out_machines.end())
			return;

		out_machines.emplace_back(machine);
		const data::machine& source = graph.machines[machine];
		out_states.insert(out_states.end(), source.states.begin(), source.states.end());
		for (id child : source.machines)
			collect_subtree(graph, child, out_states, out_machines);
	}

	//	マシン 1 つだけを削除 (中身は呼び出し側で先に消す)
	void remove_single_machine(animator::data& source, id machine)
	{
		data& graph = source.graph;
		if (machine >= graph.machines.size())
			return;

		animator_graph_edit::remove_transitions_to(graph, data::target_kinds::machine, machine);
		graph.machines.erase(graph.machines.begin() + machine);
		for (data::machine& other : graph.machines)
			erase_and_shift(other.machines, machine);
		shift_all_targets(graph, data::target_kinds::machine, machine);

		for (data::layer& layer : graph.layers)
		{
			if (layer.root_machine == machine)
				layer.root_machine = invalid_id;
			else if (layer.root_machine != invalid_id && layer.root_machine > machine)
				--layer.root_machine;
		}
	}

	//	名前の候補から重複しない名前を作る
	std::string make_unique_name(std::string_view base, const std::function<bool(std::string_view)>& exists)
	{
		if (!exists(base))
			return std::string(base);

		for (int number = 0; ; ++number)
		{
			std::string candidate = std::string(base) + " " + std::to_string(number);
			if (!exists(candidate))
				return candidate;
		}
	}
}

std::vector<state_graph::data::transition>* animator_graph_edit::get_transition_list(state_graph::data& graph, owner_kinds owner, id owner_index)
{
	switch (owner)
	{
		case owner_kinds::state:
			return owner_index < graph.states.size() ? &graph.states[owner_index].transitions : nullptr;
		case owner_kinds::entry:
			return owner_index < graph.machines.size() ? &graph.machines[owner_index].entry_transitions : nullptr;
		case owner_kinds::any_state:
			return owner_index < graph.machines.size() ? &graph.machines[owner_index].any_state_transitions : nullptr;
		case owner_kinds::exit:
			return owner_index < graph.machines.size() ? &graph.machines[owner_index].exit_transitions : nullptr;
		default:
			return nullptr;
	}
}

state_graph::data::transition* animator_graph_edit::get_transition(state_graph::data& graph, const transition_ref& ref)
{
	std::vector<data::transition>* transitions = get_transition_list(graph, ref.owner, ref.owner_index);
	if (!transitions || ref.index >= transitions->size())
		return nullptr;
	return &(*transitions)[ref.index];
}

animator::data animator_graph_edit::create_default()
{
	animator::data result;
	add_layer(result, "Base Layer");
	return result;
}

void animator_graph_edit::normalize(animator::data& data)
{
	data.animations.resize(data.graph.states.size());
	if (data.graph.layers.empty())
		add_layer(data, "Base Layer");
}

animator_graph_edit::id animator_graph_edit::find_parent_machine_of_state(const state_graph::data& graph, id state)
{
	for (id index = 0; index < graph.machines.size(); ++index)
	{
		const std::vector<id>& states = graph.machines[index].states;
		if (std::find(states.begin(), states.end(), state) != states.end())
			return index;
	}
	return invalid_id;
}

animator_graph_edit::id animator_graph_edit::find_parent_machine_of_machine(const state_graph::data& graph, id machine)
{
	for (id index = 0; index < graph.machines.size(); ++index)
	{
		const std::vector<id>& machines = graph.machines[index].machines;
		if (std::find(machines.begin(), machines.end(), machine) != machines.end())
			return index;
	}
	return invalid_id;
}

bool animator_graph_edit::contains_state(const state_graph::data& graph, id machine, id state)
{
	std::vector<id> states, machines;
	collect_subtree(graph, machine, states, machines);
	return std::find(states.begin(), states.end(), state) != states.end();
}

bool animator_graph_edit::contains_machine(const state_graph::data& graph, id machine, id target)
{
	std::vector<id> states, machines;
	collect_subtree(graph, machine, states, machines);
	return std::find(machines.begin(), machines.end(), target) != machines.end();
}

std::string animator_graph_edit::make_unique_child_name(const state_graph::data& graph, id machine, std::string_view base)
{
	return make_unique_name(base, [&](std::string_view name) { return count_child_name(graph, machine, name) > 0; });
}

std::string animator_graph_edit::make_unique_variable_name(const state_graph::data& graph, std::string_view base)
{
	return make_unique_name(base, [&](std::string_view name) { return find_variable(graph, name) != nullptr; });
}

std::string animator_graph_edit::make_unique_layer_name(const state_graph::data& graph, std::string_view base)
{
	return make_unique_name(base, [&](std::string_view name)
	{
		return std::any_of(graph.layers.begin(), graph.layers.end(), [&](const data::layer& layer) { return layer.name == name; });
	});
}

int animator_graph_edit::count_child_name(const state_graph::data& graph, id machine, std::string_view name)
{
	if (machine >= graph.machines.size())
		return 0;

	int count = 0;
	const data::machine& source = graph.machines[machine];
	for (id state : source.states)
	{
		if (state < graph.states.size() && graph.states[state].name == name)
			++count;
	}
	for (id child : source.machines)
	{
		if (child < graph.machines.size() && graph.machines[child].name == name)
			++count;
	}
	return count;
}

animator_graph_edit::id animator_graph_edit::add_state(animator::data& data, id machine, std::string_view name, int x, int y)
{
	state_graph::data& graph = data.graph;
	const id result = static_cast<id>(graph.states.size());

	state_graph::data::state& state = graph.states.emplace_back();
	state.name = std::string(name);
	state.editor_x = x;
	state.editor_y = y;
	data.animations.resize(graph.states.size());

	if (machine < graph.machines.size())
	{
		state_graph::data::machine& owner = graph.machines[machine];
		owner.states.emplace_back(result);

		//	最初のステートは Entry のデフォルトにする
		if (owner.default_target.kind == state_graph::data::target_kinds::none)
		{
			owner.default_target.kind = state_graph::data::target_kinds::state;
			owner.default_target.index = result;
		}
	}
	return result;
}

animator_graph_edit::id animator_graph_edit::add_machine(animator::data& data, id parent, std::string_view name, int x, int y)
{
	state_graph::data& graph = data.graph;
	const id result = static_cast<id>(graph.machines.size());

	state_graph::data::machine& machine = graph.machines.emplace_back();
	machine.name = std::string(name);
	machine.editor_x = x;
	machine.editor_y = y;

	if (parent < graph.machines.size())
		graph.machines[parent].machines.emplace_back(result);
	return result;
}

size_t animator_graph_edit::add_layer(animator::data& data, std::string_view name)
{
	const std::string layer_name = make_unique_layer_name(data.graph, name);
	const id root = add_machine(data, invalid_id, layer_name, 0, 0);

	state_graph::data::layer& layer = data.graph.layers.emplace_back();
	layer.name = layer_name;
	layer.root_machine = root;
	return data.graph.layers.size() - 1;
}

void animator_graph_edit::remove_state(animator::data& data, id state)
{
	state_graph::data& graph = data.graph;
	if (state >= graph.states.size())
		return;

	remove_transitions_to(graph, state_graph::data::target_kinds::state, state);
	graph.states.erase(graph.states.begin() + state);
	if (state < data.animations.size())
		data.animations.erase(data.animations.begin() + state);

	for (state_graph::data::machine& machine : graph.machines)
		erase_and_shift(machine.states, state);
	shift_all_targets(graph, state_graph::data::target_kinds::state, state);

	remove_unused_blend_trees(graph);
}

void animator_graph_edit::remove_machine(animator::data& data, id machine)
{
	std::vector<id> states, machines;
	collect_subtree(data.graph, machine, states, machines);

	//	後ろの ID から消せば、残りの削除対象の ID はずれない
	std::sort(states.begin(), states.end(), std::greater<id>());
	states.erase(std::unique(states.begin(), states.end()), states.end());
	for (id state : states)
		remove_state(data, state);

	std::sort(machines.begin(), machines.end(), std::greater<id>());
	for (id target : machines)
		remove_single_machine(data, target);
}

void animator_graph_edit::remove_layer(animator::data& data, size_t layer)
{
	if (layer >= data.graph.layers.size())
		return;

	const id root = data.graph.layers[layer].root_machine;
	if (root != invalid_id)
		remove_machine(data, root);
	data.graph.layers.erase(data.graph.layers.begin() + layer);
}

void animator_graph_edit::remove_transitions_to(state_graph::data& graph, state_graph::data::target_kinds kind, id index)
{
	auto matches = [&](const state_graph::data::transition_target& target) { return target.kind == kind && target.index == index; };

	for_each_transition_list(graph, [&](std::vector<state_graph::data::transition>& transitions)
	{
		transitions.erase(std::remove_if(transitions.begin(), transitions.end(),
			[&](const state_graph::data::transition& transition) { return matches(transition.target); }), transitions.end());
	});
	for (state_graph::data::machine& machine : graph.machines)
	{
		if (matches(machine.default_target))
			machine.default_target = {};
	}
}

animator_graph_edit::id animator_graph_edit::add_blend_tree(state_graph::data& graph, id state)
{
	const id result = static_cast<id>(graph.blend_trees.size());
	graph.blend_trees.emplace_back();
	if (state < graph.states.size())
		graph.states[state].blend_tree = result;
	return result;
}

void animator_graph_edit::remove_unused_blend_trees(state_graph::data& graph)
{
	std::vector<bool> used(graph.blend_trees.size(), false);
	for (const state_graph::data::state& state : graph.states)
	{
		if (state.blend_tree < used.size())
			used[state.blend_tree] = true;
	}

	//	詰めた後の ID 表
	std::vector<id> remap(graph.blend_trees.size(), invalid_id);
	std::vector<state_graph::data::blend_tree> kept;
	for (size_t index = 0; index < graph.blend_trees.size(); ++index)
	{
		if (!used[index])
			continue;
		remap[index] = static_cast<id>(kept.size());
		kept.emplace_back(std::move(graph.blend_trees[index]));
	}
	graph.blend_trees = std::move(kept);

	for (state_graph::data::state& state : graph.states)
		state.blend_tree = state.blend_tree < remap.size() ? remap[state.blend_tree] : invalid_id;
}

const state_graph::variable_definition* animator_graph_edit::find_variable(const state_graph::data& graph, std::string_view name)
{
	for (const state_graph::variable_definition& variable : graph.variables)
	{
		if (variable.name == name)
			return &variable;
	}
	return nullptr;
}

state_graph::variable_value animator_graph_edit::make_default_value(state_graph::variable_types type)
{
	switch (type)
	{
		case state_graph::variable_types::int_value:		return 0;
		case state_graph::variable_types::float_value:		return 0.0f;
		case state_graph::variable_types::bool_value:		return false;
		case state_graph::variable_types::trigger_value:	return state_graph::trigger{};
		case state_graph::variable_types::string_value:		return std::string();
		default:											return std::monostate{};
	}
}

size_t animator_graph_edit::add_variable(state_graph::data& graph, state_graph::variable_types type)
{
	std::string_view base = "New Variable";
	switch (type)
	{
		case state_graph::variable_types::int_value:		base = "New Int";		break;
		case state_graph::variable_types::float_value:		base = "New Float";		break;
		case state_graph::variable_types::bool_value:		base = "New Bool";		break;
		case state_graph::variable_types::trigger_value:	base = "New Trigger";	break;
		case state_graph::variable_types::string_value:		base = "New String";	break;
		default:																	break;
	}

	state_graph::variable_definition& variable = graph.variables.emplace_back();
	variable.name = make_unique_variable_name(graph, base);
	variable.value = make_default_value(type);
	return graph.variables.size() - 1;
}

bool animator_graph_edit::rename_variable(state_graph::data& graph, size_t index, std::string_view name)
{
	if (index >= graph.variables.size() || name.empty())
		return false;

	const std::string old_name = graph.variables[index].name;
	if (old_name == name)
		return false;
	if (find_variable(graph, name))
		return false;

	graph.variables[index].name = std::string(name);

	//	参照も付け替える
	for_each_condition(graph, [&](std::vector<state_graph::data::condition>& conditions)
	{
		for (state_graph::data::condition& condition : conditions)
		{
			if (condition.variable == old_name)
				condition.variable = std::string(name);
		}
	});
	for (state_graph::data::state& state : graph.states)
	{
		if (state.speed_variable == old_name)
			state.speed_variable = std::string(name);
	}
	for (state_graph::data::blend_tree& tree : graph.blend_trees)
	{
		if (tree.variable_x == old_name)
			tree.variable_x = std::string(name);
		if (tree.variable_y == old_name)
			tree.variable_y = std::string(name);
	}
	return true;
}

void animator_graph_edit::change_variable_type(state_graph::data& graph, size_t index, state_graph::variable_types type)
{
	if (index >= graph.variables.size())
		return;

	state_graph::variable_definition& variable = graph.variables[index];
	if (variable.get_type() == type)
		return;
	variable.value = make_default_value(type);

	//	条件の値の型を合わせる (型が違うとランタイムの std::get が例外になる)
	const std::string name = variable.name;
	for_each_condition(graph, [&](std::vector<state_graph::data::condition>& conditions)
	{
		for (state_graph::data::condition& condition : conditions)
		{
			if (condition.variable != name)
				continue;
			condition.value = make_default_value(type);
			condition.mode = default_condition_mode(type);
		}
	});

	//	速度変数・ブレンド変数は float だけ
	if (type == state_graph::variable_types::float_value)
		return;
	for (state_graph::data::state& state : graph.states)
	{
		if (state.speed_variable == name)
			state.speed_variable.clear();
	}
	for (state_graph::data::blend_tree& tree : graph.blend_trees)
	{
		if (tree.variable_x == name)
			tree.variable_x.clear();
		if (tree.variable_y == name)
			tree.variable_y.clear();
	}
}

void animator_graph_edit::remove_variable(state_graph::data& graph, size_t index)
{
	if (index >= graph.variables.size())
		return;

	const std::string name = graph.variables[index].name;
	graph.variables.erase(graph.variables.begin() + index);

	//	参照している条件も消す
	for_each_condition(graph, [&](std::vector<state_graph::data::condition>& conditions)
	{
		conditions.erase(std::remove_if(conditions.begin(), conditions.end(),
			[&](const state_graph::data::condition& condition) { return condition.variable == name; }), conditions.end());
	});
	for (state_graph::data::state& state : graph.states)
	{
		if (state.speed_variable == name)
			state.speed_variable.clear();
	}
	for (state_graph::data::blend_tree& tree : graph.blend_trees)
	{
		if (tree.variable_x == name)
			tree.variable_x.clear();
		if (tree.variable_y == name)
			tree.variable_y.clear();
	}
}

bool animator_graph_edit::fit_condition(const state_graph::data& graph, state_graph::data::condition& condition)
{
	const state_graph::variable_definition* variable = find_variable(graph, condition.variable);
	if (!variable)
		return false;

	const state_graph::variable_types type = variable->get_type();
	if (state_graph::get_variable_type(condition.value) == type)
		return false;

	condition.value = make_default_value(type);
	condition.mode = default_condition_mode(type);
	return true;
}

state_graph::data::condition_modes animator_graph_edit::default_condition_mode(state_graph::variable_types type)
{
	switch (type)
	{
		case state_graph::variable_types::float_value:	return state_graph::data::condition_modes::greater;
		default:										return state_graph::data::condition_modes::equal;
	}
}
#endif	//	defined(USE_IMGUI)
