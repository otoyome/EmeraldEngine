#include "System/StateGraph/layer.h"
#include "System/state_graph.h"
#include "system/misc.h"

#include <cfloat>
#include <functional>
#include <variant>

namespace state_graph
{
	namespace
	{
		//	最大深度
		static constexpr size_t max_resolve_depth = 16;

		//	数値の比較
		template<class T>
		bool compare_value(const T& value, const T& reference, desc::condition_modes mode)
		{
			switch (mode)
			{
				case desc::condition_modes::equal:			return value == reference;
				case desc::condition_modes::not_equal:		return value != reference;
				case desc::condition_modes::less:			return value < reference;
				case desc::condition_modes::less_equal:		return value <= reference;
				case desc::condition_modes::greater:		return value > reference;
				case desc::condition_modes::greater_equal:	return value >= reference;
			}
			return false;
		}

		//	bool / stringの比較
		template<class T>
		bool compare_equality(const T& value, const T& reference, desc::condition_modes mode)
		{
			switch (mode)
			{
				case desc::condition_modes::equal:			return value == reference;
				case desc::condition_modes::not_equal:		return value != reference;
				default:									break;
			}
			return false;
		}
	}

	layer::layer(graph& owner, std::string_view name)
	: owner(owner)
	, name(name)
	{
	}

	layer::~layer()
	{
		clear();
	}

	bool layer::change_state(std::string_view key, seconds duration)
	{
		state_graph::node* state = find_node(key);
		if (!state)
		{
			DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "not found state : %s", std::string(key).c_str());
			return false;
		}
		return change_state(state, duration);
	}

	bool layer::change_state(state_graph::node* state, seconds duration)
	{
		if (!state)
			return false;

		//	リクエスト登録
		pending_request.valid = true;
		pending_request.state = state;
		pending_request.duration.value = (std::max)(duration.value, 0.0f);
		return true;
	}

	state_node* layer::get_current_state() const
	{
		const active_state* state = get_current_active_state();
		return state ? state->node : nullptr;
	}

	const active_state* layer::get_current_active_state() const
	{
		if (active_states.empty())
			return nullptr;
		if (fade.is_active() && active_states.size() >= 2)
			return &active_states[active_states.size() - 2];
		return &active_states.back();
	}

	state_node* layer::get_next_state() const
	{
		const active_state* state = get_next_active_state();
		return state ? state->node : nullptr;
	}

	const active_state* layer::get_next_active_state() const
	{
		if (!fade.is_active() || active_states.size() < 2)
			return nullptr;
		return &active_states.back();
	}

	bool layer::check_in_machine(std::string_view machine_full_path) const
	{
		const state_graph::node* machine = find_node(machine_full_path);

		//	マシンステート以外が指定された場合は判定しない
		if (!machine || !machine->is_machine())
			return false;

		for (const state_graph::node* current = get_current_state(); current; current = current->get_parent())
		{
			if (current == machine)
				return true;
		}
		return false;
	}

	state_graph::node* layer::find_node(std::string_view full_path) const
	{
		return find_node(generate_path_hash(full_path));
	}

	state_graph::node* layer::find_node(core::hash_key full_path_hash) const
	{
		const auto it = lookup.find(full_path_hash);
		return it != lookup.end() ? it->second : nullptr;
	}

	bool layer::build(const desc& source_desc, id root_machine)
	{
		clear();
		if (root_machine >= source_desc.machines.size())
		{
			DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "layer build failed: root machine invalid");
			return false;
		}

		//	ルートノード登録
		const core::hash_key root_path_hash = generate_path_hash(name);
		register_node(root, nullptr, root_path_hash, source_desc.machines[root_machine].name);

		state_nodes.assign(source_desc.states.size(), nullptr);
		machine_nodes.assign(source_desc.machines.size(), nullptr);
		std::vector<id> state_scopes(source_desc.states.size(), invalid_id);
		machine_nodes[root_machine] = &root;

		//	ブレンドツリー生成
		for (const desc::blend_tree& source : source_desc.blend_trees)
		{
			std::unique_ptr<blend_tree> tree = std::make_unique<blend_tree>(source.type, source.variable_x, source.variable_y);
			for (const desc::blend_point& point : source.points)
				tree->add_point({ point.name, point.position });
			blend_trees.emplace_back(std::move(tree));
		}

		//	ノード構築
		std::function<void(id, core::hash_key)> build_node = [&](id machine_index, core::hash_key machine_path_hash)
		{
			machine_node* machine = machine_nodes[machine_index];
			const desc::machine& source = source_desc.machines[machine_index];

			//	ステートノード構築
			for (id state_index : source.states)
			{
				if (state_index >= source_desc.states.size() || state_nodes[state_index])
				{
					DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "layer build: invalid state[%u]", state_index);
					continue;
				}

				//	ステートノード生成
				const desc::state& state = source_desc.states[state_index];
				std::shared_ptr<state_node> node = owner.create_state_node(state_index, state);
				if (!node)
					continue;

				//	情報設定
				node->set_tag(state.tag);
				node->set_speed(state.speed);
				node->set_speed_variable(state.speed_variable);
				node->set_notifies(state.enter_notify, state.exit_notify);
				node->set_update_notify(state.update_notify);
				if (state.blend_tree < blend_trees.size())
					node->set_blend_tree(blend_trees[state.blend_tree].get());

				//	ノード登録
				const core::hash_key path_hash = core::hash_combine(machine_path_hash, core::generate_hash(state.name));
				if (!register_node(*node, machine, path_hash, state.name))
				{
					DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "layer build: duplicate name[%s]", state.name.c_str());
					continue;
				}
				machine->add_child(node);
				state_nodes[state_index] = node.get();
				state_scopes[state_index] = machine_index;
			}

			//	マシンノード構築
			for (id child_index : source.machines)
			{
				if (child_index >= source_desc.machines.size() || machine_nodes[child_index])
				{
					DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "layer build: invalid machine[%u]", child_index);
					continue;
				}

				//	マシンノード生成
				const desc::machine& child = source_desc.machines[child_index];
				std::shared_ptr<machine_node> node = owner.create_machine_node(child_index, child);
				if (!node)
					continue;

				//	情報設定
				node->set_notifies(child.enter_notify, child.exit_notify);

				//	ノード登録
				const core::hash_key path_hash = core::hash_combine(machine_path_hash, core::generate_hash(child.name));
				if (!register_node(*node, machine, path_hash, child.name))
				{
					DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "layer build: duplicate name[%s]", child.name.c_str());
					continue;
				}
				machine->add_child(node);
				machine_nodes[child_index] = node.get();

				//	このマシンノードを構築
				build_node(child_index, path_hash);
			}
		};

		//	ルートマシンから順次構築
		build_node(root_machine, root_path_hash);

		//	遷移生成
		for (id state_index = 0; state_index < static_cast<id>(source_desc.states.size()); ++state_index)
		{
			state_node* node = state_nodes[state_index];
			if (!node)
				continue;
			for (const auto& source : source_desc.states[state_index].transitions)
				node->add_transition(convert_transition(source, state_scopes[state_index]));
		}

		//	遷移構築
		for (id machine_index = 0; machine_index < static_cast<id>(source_desc.machines.size()); ++machine_index)
		{
			machine_node* machine = machine_nodes[machine_index];
			if (!machine)
				continue;

			const desc::machine& source = source_desc.machines[machine_index];

			//	デフォルト遷移登録
			machine->set_default_target(convert_target(source.default_target, machine_index));

			//	Entry遷移登録
			for (const auto& source_transition : source.entry_transitions)
				machine->add_entry_transition(convert_transition(source_transition, machine_index));

			//	Exit遷移登録
			for (const auto& source_transition : source.exit_transitions)
				machine->add_exit_transition(convert_transition(source_transition, machine_index));

			//	Any遷移登録
			for (const auto& source_transition : source.any_state_transitions)
				machine->add_any_state_transition(convert_transition(source_transition, machine_index));
		}

		//	AnyState の一覧を保持しておく
		for (auto& child : root.get_children())
			collect_any_state_transitions(*child);
		for (const auto& any_transition : root.get_any_state_transitions())
			any_state_transitions.emplace_back(&any_transition);
		return true;
	}

	void layer::update(float elapsed_time)
	{
		//	何も再生していなければ、ルートの Entry から開始
		if (active_states.empty() && !root.get_children().empty())
		{
			std::vector<core::hash_key> used_triggers;
			std::vector<machine_passage> passages;
			if (state_node* state = find_destination_state({ &root }, used_triggers, passages))
			{
				owner.consumed_triggers.insert(owner.consumed_triggers.end(), used_triggers.begin(), used_triggers.end());
				start_transition(state, {}, {}, passages);
			}
		}

		//	ステート更新
		for (active_state& target : active_states)
			advance_state(target, elapsed_time);

		//	遷移判定
		if (!active_states.empty())
		{
			const active_state* newest = &active_states.back();

			//	AnyState遷移処理
			if (!try_transitions(any_state_transitions, true, newest) && !fade.is_active())
				try_transitions(newest->node->get_transitions(), false, newest);
		}

		//	フェード更新
		update_fade(elapsed_time);

		//	ステート更新
		for (size_t index = 0; index < active_states.size(); ++index)
		{
			active_state& target = active_states[index];
			target.node->update(elapsed_time);
			call_notify(target.node->get_update_notify(), *target.node, notify_kinds::update, elapsed_time, &target);
		}
	}

	void layer::clear()
	{
		active_states.clear();
		fade.stop();
		pending_request = {};
		any_state_transitions.clear();
		lookup.clear();
		node_count = 0;
#if defined(USE_IMGUI)
		debug_infos.clear();
#endif
		state_nodes.clear();
		machine_nodes.clear();
		root.clear_children();
		blend_trees.clear();
		root.default_target = {};
		root.entry_transitions.clear();
		root.exit_transitions.clear();
		root.any_state_transitions.clear();
	}

	void layer::collect_any_state_transitions(state_graph::node& node)
	{
		if (!node.is_machine())
			return;

		machine_node& machine = static_cast<machine_node&>(node);
		for (const auto& any_transition : machine.get_any_state_transitions())
			any_state_transitions.emplace_back(&any_transition);
		for (auto& child : machine.get_children())
			collect_any_state_transitions(*child);
	}

	bool layer::register_node(state_graph::node& target, const machine_node* parent, core::hash_key path_hash, std::string_view node_name)
	{
		//	重複は登録しない
		if (parent && lookup.contains(path_hash))
			return false;

		//	識別子設定
		target.id = node_count++;

		//	ルートは検索対象にしない
		if (parent)
			lookup.emplace(path_hash, &target);

#if defined(USE_IMGUI)
		//	フルパス保存
		node_debug_info& info = debug_infos.emplace_back();
		info.name = node_name;
		if (parent)
		{
			//	親の名前を「.」でつなげていく
			const std::string& parent_path = debug_infos[parent->get_id()].full_path;
			info.full_path = parent_path.empty() ? info.name : parent_path + "." + info.name;
		}
		else
		{
			info.full_path = name;
		}
#endif	//	defined(USE_IMGUI)
		return true;
	}

#if defined(USE_IMGUI)
	std::string_view layer::get_node_name(const state_graph::node& target) const
	{
		const std::uint32_t node_id = target.get_id();
		if (node_id < debug_infos.size())
			return debug_infos[node_id].name;
		return {};
	}

	std::string_view layer::get_node_full_path(const state_graph::node& target) const
	{
		const std::uint32_t node_id = target.get_id();
		if (node_id < debug_infos.size())
			return debug_infos[node_id].full_path;
		return {};
	}
#endif	//	defined(USE_IMGUI)

	bool layer::apply_request()
	{
		if (!pending_request.valid)
			return false;

		const change_request request = pending_request;
		pending_request = {};

		//	マシンステートが指定された場合は、その Entry から入る
		std::vector<core::hash_key> used_triggers;
		std::vector<machine_passage> passages;
		state_node* state = find_destination_state({ request.state }, used_triggers, passages);
		if (!state)
			return true;

		//	遷移処理開始
		owner.consumed_triggers.insert(owner.consumed_triggers.end(), used_triggers.begin(), used_triggers.end());
		start_transition(state, request.duration, {}, passages);
		return true;
	}

	void layer::advance_state(active_state& target, float elapsed_time)
	{
		//	再生速度算出
		float speed = target.node->get_speed();
		if (target.node->get_speed_variable() != 0)
		{
			if (const float* multiplier = owner.variables.get<float>(target.node->get_speed_variable()))
				speed *= *multiplier;
		}

		//	ブレンドウェイト更新
		update_blend(target);

		//	時間経過
		target.clock.advance({ elapsed_time * speed }, target.node->compute_length_seconds(target));
	}

	void layer::update_blend(active_state& target) const
	{
		//	ブレンドウェイト算出
		target.blend_weights.clear();
		if (const blend_tree* tree = target.node->get_blend_tree())
			tree->evaluate(owner.variables, 1.0f, target.blend_weights);
	}

	bool layer::try_transitions(const std::vector<const transition*>& transitions, bool any_state, const active_state* source)
	{
		std::vector<core::hash_key> used_triggers;
		for (const transition* candidate : transitions)
		{
			if (try_transition(*candidate, any_state, source, used_triggers))
				return true;
		}
		return false;
	}

	bool layer::try_transitions(const std::vector<transition>& transitions, bool any_state, const active_state* source)
	{
		std::vector<core::hash_key> used_triggers;
		for (const transition& candidate : transitions)
		{
			if (try_transition(candidate, any_state, source, used_triggers))
				return true;
		}
		return false;
	}

	bool layer::try_transition(const transition& candidate, bool any_state, const active_state* source, std::vector<core::hash_key>& used_triggers)
	{
		if (!candidate.target.node)
			return false;

		//	終了待ち
		if (!check_exit_time(candidate, source))
			return false;

		//	条件判定
		used_triggers.clear();
		if (!check_conditions(candidate.conditions, used_triggers))
			return false;

		//	遷移先選定
		std::vector<machine_passage> passages;
		state_node* destination = find_destination_state(candidate.target, used_triggers, passages);
		if (!destination)
			return false;

		//	Anyからの場合、現在と同じステートへの遷移許可判定
		if (any_state && !candidate.can_transition_to_self &&
			!active_states.empty() && destination == active_states.back().node)
			return false;

		//	遷移で使ったトリガーを保持して後で下ろす
		owner.consumed_triggers.insert(owner.consumed_triggers.end(), used_triggers.begin(), used_triggers.end());

		//	フェード時間(秒)算出
		float length = 1.0f;
		if (!active_states.empty())
		{
			//	ノードの秒数取得
			const active_state& from = active_states.back();
			length = from.node->compute_length_seconds(from).value;
			if (length <= FLT_EPSILON)
				length = 1.0f;
		}

		//	遷移開始
		start_transition(destination, { candidate.duration.value * length }, candidate.offset, passages);
		return true;
	}

	bool layer::check_exit_time(const transition& candidate, const active_state* source) const
	{
		//	終了時間待ちしないならtrue
		if (!candidate.exit_time)
			return true;
		if (!source)
			return false;

		//	終了時間待ちを正規化時間かどうかで判定を分ける
		return std::visit([source](const auto& time) { return source->clock.has_passed(time); }, *candidate.exit_time);
	}

	bool layer::check_conditions(const std::vector<condition>& conditions, std::vector<core::hash_key>& used_triggers) const
	{
		//	状態定数を変数とで判定
		const variable_container& variables = owner.variables;
		for (const condition& condition : conditions)
		{
			bool satisfied = false;
			switch (condition.type)
			{
				case variable_types::int_value:
				{
					const int* value = variables.get<int>(condition.variable);
					satisfied = value && compare_value(*value, std::get<int>(condition.value), condition.mode);
					break;
				}
				case variable_types::float_value:
				{
					const float* value = variables.get<float>(condition.variable);
					satisfied = value && compare_value(*value, std::get<float>(condition.value), condition.mode);
					break;
				}
				case variable_types::bool_value:
				{
					const bool* value = variables.get<bool>(condition.variable);
					satisfied = value && compare_equality(*value, std::get<bool>(condition.value), condition.mode);
					break;
				}
				case variable_types::trigger_value:
				{
					satisfied = variables.is_trigger(condition.variable);
					if (satisfied)
						used_triggers.emplace_back(condition.variable);
					break;
				}
				case variable_types::string_value:
				{
					const std::string* value = variables.get<std::string>(condition.variable);
					satisfied = value && compare_equality(*value, std::get<std::string>(condition.value), condition.mode);
					break;
				}
				default:
				{
					break;
				}
			}
			if (!satisfied)
				return false;
		}
		return true;
	}

	state_node* layer::find_destination_state(state_graph::target target, std::vector<core::hash_key>& used_triggers, std::vector<machine_passage>& passages) const
	{
		//	今のステートが指定したマシンの中にいるか？
		const state_node* current = active_states.empty() ? nullptr : active_states.back().node;
		auto is_active = [current, &passages](const machine_node& machine)
		{
			for (auto it = passages.rbegin(); it != passages.rend(); ++it)
			{
				if (it->machine == &machine)
					return it->enter;
			}
			for (const machine_node* parent = current ? current->get_parent() : nullptr; parent; parent = parent->get_parent())
			{
				if (parent == &machine)
					return true;
			}
			return false;
		};

		//	遷移先選択
		auto select = [this, &used_triggers](const std::vector<transition>& transitions, const state_graph::target& fallback)
		{
			for (const transition& candidate : transitions)
			{
				const size_t trigger_count = used_triggers.size();
				//	条件判定
				if (check_conditions(candidate.conditions, used_triggers))
					return candidate.target;

				used_triggers.resize(trigger_count);
			}
			return fallback;
		};

		for (size_t depth = 0; depth < max_resolve_depth; ++depth)
		{
			if (!target.node)
				return nullptr;

			//	Exitノードの場合
			if (target.exit)
			{
				//	親マシンの遷移条件判定をここで行う
				machine_node* machine = static_cast<machine_node*>(target.node);
				machine_node* parent = machine->get_parent();
				if (parent && is_active(*machine))
					passages.push_back({ machine, false });
				state_graph::target fallback;
				fallback.node = parent ? static_cast<state_graph::node*>(parent) : machine;

				//	遷移条件判定をここで行う
				target = parent ? select(parent->get_exit_transitions(), fallback) : fallback;
			}
			else if (target.node->is_machine())	//	マシンノードへ入る
			{
				machine_node* machine = static_cast<machine_node*>(target.node);
				if (machine != &root && !is_active(*machine))
					passages.push_back({ machine, true });
				//	遷移条件判定をここで行う
				target = select(machine->get_entry_transitions(), machine->get_default_target());
			}
			else
			{
				//	ステートへ
				return static_cast<state_node*>(target.node);
			}
		}
		DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "layer resolve depth over");
		return nullptr;
	}

	void layer::start_transition(state_node* state, seconds duration, normalized_time offset, const std::vector<machine_passage>& passages)
	{
		//	即座に切り替える
		if (duration.value <= 0.0f || active_states.empty())
		{
			activate(state, offset, true, passages);
			fade.stop();
			return;
		}

		//	既存ステートは開始時の重みでフェードアウト
		for (active_state& target : active_states)
			target.start_weight = target.weight;

		//	ステートアクティブ化
		activate(state, offset, false, passages);

		//	フェードスタート
		fade.start(duration);
	}

	void layer::activate(state_node* state, normalized_time offset, bool immediate, const std::vector<machine_passage>& passages)
	{
		//	即座に切り替える場合、ステートを全て非アクティブに
		if (immediate)
		{
			for (const active_state& target : active_states)
				deactivate(target);
			active_states.clear();
		}

		//	通ってきたマシンのEnter/Exitを呼び出す。
		for (const machine_passage& passage : passages)
		{
			machine_node* machine = passage.machine;
			if (passage.enter)
			{
				machine->enter();
				call_notify(machine->get_enter_notify(), *machine, notify_kinds::enter, 0.0f, nullptr);
			}
			else
			{
				machine->exit();
				call_notify(machine->get_exit_notify(), *machine, notify_kinds::exit, 0.0f, nullptr);
			}
		}

		//	アクティブステートを追加
		active_state& added = active_states.emplace_back();
		added.node = state;

		//	ブレンドウェイト設定
		update_blend(added);

		//	フェード用情報設定
		added.clock.reset(offset);
		added.weight = immediate ? 1.0f : 0.0f;
		added.start_weight = added.weight;

		//	ステートEnter処理
		state->enter();
		call_notify(state->get_enter_notify(), *state, notify_kinds::enter, 0.0f, &active_states.back());
	}

	void layer::deactivate(const active_state& target)
	{
		//	ステートExit処理
		target.node->exit();
		call_notify(target.node->get_exit_notify(), *target.node, notify_kinds::exit, 0.0f, &target);
	}

	void layer::update_fade(float elapsed_time)
	{
		if (active_states.empty())
			return;

		//	フェード更新
		fade.advance(elapsed_time);

		//	ウェイト更新
		active_states.back().weight = fade.get_in_weight();
		for (size_t index = 0; index + 1 < active_states.size(); ++index)
			active_states[index].weight = fade.get_out_weight(active_states[index].start_weight);

		//	遷移完了
		if (fade.is_finished())
		{
			//	過去のアイテムの非アクティブ化
			for (size_t index = 0; index + 1 < active_states.size(); ++index)
				deactivate(active_states[index]);
			active_states.erase(active_states.begin(), active_states.end() - 1);

			//	フェード停止
			fade.stop();
		}
	}

	void layer::call_notify(core::hash_key notify, state_graph::node& source, notify_kinds kind, float elapsed_time, const active_state* state)
	{
		if (notify == 0)
			return;

		owner.call_notify(notify, { owner, *this, source, kind, elapsed_time, state });
	}

	condition layer::convert_condition(const desc::condition& source) const
	{
		//	状態定数登録
		condition out;
		out.variable = core::generate_hash(source.variable);
		out.mode = source.mode;
		out.value = source.value;

		//	型が問題ないかチェック
		const variable_types type = owner.variables.get_type(out.variable);
		if (type == variable_types::none)
		{
			DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "layer condition variable not found[%s]", source.variable.c_str());
			return out;
		}

		//	トリガー以外で型がおかしければエラー
		if (type != variable_types::trigger_value && get_variable_type(source.value) != type)
		{
			DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "layer condition type mismatch[%s]", source.variable.c_str());
			return out;
		}
		out.type = type;
		return out;
	}

	target layer::convert_target(const desc::transition_target& source, id scope_machine) const
	{
		target out;
		switch (static_cast<desc::target_kinds>(source.index()))
		{
			case desc::target_kinds::state:
			{
				const id index = std::get<desc::state_target>(source).state;
				if (index < state_nodes.size())
					out.node = state_nodes[index];
				break;
			}
			case desc::target_kinds::machine:
			{
				const id index = std::get<desc::machine_target>(source).machine;
				if (index < machine_nodes.size())
					out.node = machine_nodes[index];
				break;
			}
			case desc::target_kinds::exit:
			{
				if (scope_machine < machine_nodes.size() && machine_nodes[scope_machine])
				{
					out.node = machine_nodes[scope_machine];
					out.exit = true;
				}
				break;
			}
			default:
			{
				break;
			}
		}
		return out;
	}

	transition layer::convert_transition(const desc::transition& source, id scope_machine) const
	{
		transition out;
		out.target = convert_target(source.target, scope_machine);
		out.exit_time = source.exit_time;
		out.duration.value = (std::max)(source.duration.value, 0.0f);
		out.offset = source.offset;
		out.can_transition_to_self = source.can_transition_to_self;
		for (const auto& condition : source.conditions)
			out.conditions.emplace_back(convert_condition(condition));
		return out;
	}

}	//	namespace state_graph
