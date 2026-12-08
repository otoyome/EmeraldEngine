#include "Editor/Windows/animator_editor_window.h"

#if defined(USE_IMGUI)
#include <algorithm>
#include <cfloat>
#include <cmath>

#include "imgui.h"
#include "ImGuiExternal/imgui_external.h"

#include "Core/charset.h"

namespace
{
	using data = state_graph::data;

	constexpr ImVec2 state_node_size = { 160.0f, 36.0f };	//	ステート/マシンの大きさ
	constexpr ImVec2 special_node_size = { 120.0f, 30.0f };	//	Entry/Any/Exit/Up の大きさ
	constexpr float grid_step = 32.0f;						//	グリッドの間隔
	constexpr float zoom_min = 0.3f;
	constexpr float zoom_max = 2.0f;

	ImVec2 add(const ImVec2& a, const ImVec2& b) { return ImVec2(a.x + b.x, a.y + b.y); }
	ImVec2 sub(const ImVec2& a, const ImVec2& b) { return ImVec2(a.x - b.x, a.y - b.y); }
	ImVec2 scale(const ImVec2& a, float s) { return ImVec2(a.x * s, a.y * s); }
	float length(const ImVec2& a) { return std::sqrt(a.x * a.x + a.y * a.y); }

	//	点と線分の距離
	float distance_to_segment(const ImVec2& point, const ImVec2& a, const ImVec2& b)
	{
		const ImVec2 ab = sub(b, a);
		const float length_sq = ab.x * ab.x + ab.y * ab.y;
		if (length_sq <= FLT_EPSILON)
			return length(sub(point, a));

		const float t = std::clamp(((point.x - a.x) * ab.x + (point.y - a.y) * ab.y) / length_sq, 0.0f, 1.0f);
		return length(sub(point, add(a, scale(ab, t))));
	}

	std::string to_utf8(std::string_view text)
	{
		return core::convert_shift_jis_to_utf8(text);
	}
}

ImVec2 animator_editor_window::world_to_screen(const ImVec2& world) const
{
	return add(canvas_origin, scale(add(world, scroll), zoom));
}

ImVec2 animator_editor_window::screen_to_world(const ImVec2& screen) const
{
	return sub(scale(sub(screen, canvas_origin), 1.0f / zoom), scroll);
}

ImVec2 animator_editor_window::get_node_position(const node_ref& ref) const
{
	const data& graph = editing.graph;
	switch (ref.kind)
	{
		case node_kinds::state:
		{
			if (ref.index < graph.states.size())
				return ImVec2(static_cast<float>(graph.states[ref.index].editor_x), static_cast<float>(graph.states[ref.index].editor_y));
			return ImVec2(0.0f, 0.0f);
		}
		case node_kinds::machine:
		{
			if (ref.index < graph.machines.size())
				return ImVec2(static_cast<float>(graph.machines[ref.index].editor_x), static_cast<float>(graph.machines[ref.index].editor_y));
			return ImVec2(0.0f, 0.0f);
		}
		default:
		{
			break;
		}
	}

	//	Entry/Any/Exit/Up はウィンドウ内だけで覚える
	const std::uint64_t key = (static_cast<std::uint64_t>(ref.index) << 8) | static_cast<std::uint64_t>(ref.kind);
	const auto it = virtual_positions.find(key);
	if (it != virtual_positions.end())
		return it->second;

	switch (ref.kind)
	{
		case node_kinds::any_state:	return ImVec2(40.0f, 40.0f);
		case node_kinds::entry:		return ImVec2(40.0f, 140.0f);
		case node_kinds::exit:		return ImVec2(640.0f, 140.0f);
		case node_kinds::up:		return ImVec2(640.0f, 40.0f);
		default:					return ImVec2(0.0f, 0.0f);
	}
}

void animator_editor_window::set_node_position(const node_ref& ref, const ImVec2& position)
{
	data& graph = editing.graph;
	switch (ref.kind)
	{
		case node_kinds::state:
		{
			if (ref.index < graph.states.size())
			{
				graph.states[ref.index].editor_x = static_cast<std::int32_t>(std::round(position.x));
				graph.states[ref.index].editor_y = static_cast<std::int32_t>(std::round(position.y));
			}
			break;
		}
		case node_kinds::machine:
		{
			if (ref.index < graph.machines.size())
			{
				graph.machines[ref.index].editor_x = static_cast<std::int32_t>(std::round(position.x));
				graph.machines[ref.index].editor_y = static_cast<std::int32_t>(std::round(position.y));
			}
			break;
		}
		default:
		{
			const std::uint64_t key = (static_cast<std::uint64_t>(ref.index) << 8) | static_cast<std::uint64_t>(ref.kind);
			virtual_positions[key] = position;
			break;
		}
	}
}

void animator_editor_window::validate_view()
{
	data& graph = editing.graph;
	if (graph.layers.empty())
	{
		machine_path.clear();
		return;
	}
	if (current_layer >= graph.layers.size())
		current_layer = 0;

	const id root = get_root_machine();
	if (root >= graph.machines.size())
	{
		machine_path.clear();
		return;
	}

	//	パスの先頭はルート、以降は前のマシンの子でなければ切る
	if (machine_path.empty() || machine_path.front() != root)
	{
		machine_path.assign(1, root);
		selection = {};
		request_frame_all = true;
	}
	for (size_t index = 1; index < machine_path.size(); ++index)
	{
		const std::vector<id>& children = graph.machines[machine_path[index - 1]].machines;
		if (machine_path[index] >= graph.machines.size() ||
			std::find(children.begin(), children.end(), machine_path[index]) == children.end())
		{
			machine_path.resize(index);
			selection = {};
			break;
		}
	}

	//	消えたものを選んでいたら外す
	if (selection.kind == selection_kinds::node)
	{
		const bool valid =
			(selection.node.kind == node_kinds::state && selection.node.index < graph.states.size()) ||
			(selection.node.kind == node_kinds::machine && selection.node.index < graph.machines.size()) ||
			(selection.node.kind != node_kinds::state && selection.node.kind != node_kinds::machine && selection.node.index == get_current_machine());
		if (!valid)
			selection = {};
	}
}

animator_editor_window::node_ref animator_editor_window::resolve_target(id machine_index, const state_graph::data::transition_target& target) const
{
	const data& graph = editing.graph;
	if (machine_index >= graph.machines.size())
		return {};

	const data::machine& machine = graph.machines[machine_index];
	const node_ref up = machine_path.size() > 1 ? node_ref{ node_kinds::up, machine_index } : node_ref{};
	switch (target.kind)
	{
		case data::target_kinds::exit:
		{
			return { node_kinds::exit, machine_index };
		}
		case data::target_kinds::state:
		{
			if (target.index >= graph.states.size())
				return {};
			if (std::find(machine.states.begin(), machine.states.end(), target.index) != machine.states.end())
				return { node_kinds::state, target.index };

			//	子マシンの中なら子マシンのノード、外なら Up
			for (id child : machine.machines)
			{
				if (animator_graph_edit::contains_state(graph, child, target.index))
					return { node_kinds::machine, child };
			}
			return up;
		}
		case data::target_kinds::machine:
		{
			if (target.index >= graph.machines.size())
				return {};
			if (std::find(machine.machines.begin(), machine.machines.end(), target.index) != machine.machines.end())
				return { node_kinds::machine, target.index };
			for (id child : machine.machines)
			{
				if (animator_graph_edit::contains_machine(graph, child, target.index))
					return { node_kinds::machine, child };
			}
			return up;
		}
		default:
		{
			return {};
		}
	}
}

void animator_editor_window::build_view()
{
	nodes.clear();
	edges.clear();

	const data& graph = editing.graph;
	const id machine_index = get_current_machine();
	if (machine_index >= graph.machines.size())
		return;

	const data::machine& machine = graph.machines[machine_index];
	auto add_node = [&](const node_ref& ref, const ImVec2& size, std::string label, bool is_default)
	{
		view_node& node = nodes.emplace_back();
		node.ref = ref;
		node.position = get_node_position(ref);
		node.size = size;
		node.label = std::move(label);
		node.is_default = is_default;
	};

	//	ノード
	add_node({ node_kinds::any_state, machine_index }, special_node_size, "Any State", false);
	add_node({ node_kinds::entry, machine_index }, special_node_size, "Entry", false);
	add_node({ node_kinds::exit, machine_index }, special_node_size, "Exit", false);
	if (machine_path.size() > 1)
	{
		const id parent = machine_path[machine_path.size() - 2];
		add_node({ node_kinds::up, machine_index }, special_node_size, "(Up) " + to_utf8(graph.machines[parent].name), false);
	}
	for (id state : machine.states)
	{
		if (state >= graph.states.size())
			continue;
		const bool is_default = machine.default_target.kind == data::target_kinds::state && machine.default_target.index == state;
		add_node({ node_kinds::state, state }, state_node_size, to_utf8(graph.states[state].name), is_default);
	}
	for (id child : machine.machines)
	{
		if (child >= graph.machines.size())
			continue;
		const bool is_default = machine.default_target.kind == data::target_kinds::machine && machine.default_target.index == child;
		add_node({ node_kinds::machine, child }, state_node_size, to_utf8(graph.machines[child].name), is_default);
	}

	//	矢印 (同じ 2 ノード間はまとめる)
	auto add_edge = [&](const node_ref& source, const data::transition_target& target, const transition_ref* ref, bool is_default)
	{
		const node_ref destination = resolve_target(machine_index, target);
		if (!destination.is_valid())
			return;

		if (!is_default)
		{
			for (view_edge& edge : edges)
			{
				if (!edge.is_default && edge.source == source && edge.target == destination)
				{
					edge.transitions.emplace_back(*ref);
					return;
				}
			}
		}

		view_edge& edge = edges.emplace_back();
		edge.source = source;
		edge.target = destination;
		edge.is_default = is_default;
		if (ref)
			edge.transitions.emplace_back(*ref);
	};

	if (machine.default_target.kind != data::target_kinds::none)
		add_edge({ node_kinds::entry, machine_index }, machine.default_target, nullptr, true);

	for (size_t index = 0; index < machine.entry_transitions.size(); ++index)
	{
		const transition_ref ref = { animator_graph_edit::owner_kinds::entry, machine_index, index };
		add_edge({ node_kinds::entry, machine_index }, machine.entry_transitions[index].target, &ref, false);
	}
	for (size_t index = 0; index < machine.any_state_transitions.size(); ++index)
	{
		const transition_ref ref = { animator_graph_edit::owner_kinds::any_state, machine_index, index };
		add_edge({ node_kinds::any_state, machine_index }, machine.any_state_transitions[index].target, &ref, false);
	}
	for (id state : machine.states)
	{
		if (state >= graph.states.size())
			continue;
		const std::vector<data::transition>& transitions = graph.states[state].transitions;
		for (size_t index = 0; index < transitions.size(); ++index)
		{
			const transition_ref ref = { animator_graph_edit::owner_kinds::state, state, index };
			add_edge({ node_kinds::state, state }, transitions[index].target, &ref, false);
		}
	}
	for (id child : machine.machines)
	{
		if (child >= graph.machines.size())
			continue;
		const std::vector<data::transition>& transitions = graph.machines[child].exit_transitions;
		for (size_t index = 0; index < transitions.size(); ++index)
		{
			const transition_ref ref = { animator_graph_edit::owner_kinds::exit, child, index };
			add_edge({ node_kinds::machine, child }, transitions[index].target, &ref, false);
		}
	}
}

void animator_editor_window::frame_all(const ImVec2& size)
{
	if (nodes.empty() || size.x <= 0.0f || size.y <= 0.0f)
		return;

	ImVec2 minimum(FLT_MAX, FLT_MAX);
	ImVec2 maximum(-FLT_MAX, -FLT_MAX);
	for (const view_node& node : nodes)
	{
		minimum.x = (std::min)(minimum.x, node.position.x);
		minimum.y = (std::min)(minimum.y, node.position.y);
		maximum.x = (std::max)(maximum.x, node.position.x + node.size.x);
		maximum.y = (std::max)(maximum.y, node.position.y + node.size.y);
	}

	constexpr float margin = 80.0f;
	const float width = maximum.x - minimum.x + margin * 2.0f;
	const float height = maximum.y - minimum.y + margin * 2.0f;
	zoom = std::clamp((std::min)(size.x / width, size.y / height), zoom_min, 1.0f);

	const ImVec2 center = scale(add(minimum, maximum), 0.5f);
	scroll = sub(scale(size, 0.5f / zoom), center);
}

void animator_editor_window::imgui_render_breadcrumbs()
{
	const data& graph = editing.graph;
	for (size_t index = 0; index < machine_path.size(); ++index)
	{
		if (index > 0)
		{
			ImGui::SameLine();
			ImGui::TextUnformatted(">");
			ImGui::SameLine();
		}

		const id machine_index = machine_path[index];
		const std::string name = machine_index < graph.machines.size() ? to_utf8(graph.machines[machine_index].name) : std::string("?");
		ImGui::PushID(static_cast<int>(index));
		const bool clicked = ImGui::SmallButton(name.c_str());
		ImGui::PopID();
		if (clicked)
		{
			machine_path.resize(index + 1);
			selection = {};
			request_frame_all = true;
			break;
		}
	}

	ImGui::SameLine(0.0f, 24.0f);
	if (ImGui::SmallButton("frame all"))
		request_frame_all = true;
	ImGui::SameLine();
	ImGui::TextDisabled("zoom %.0f%%", zoom * 100.0f);
	if (making_transition)
	{
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "click the target node (right click / Esc: cancel)");
	}
}

void animator_editor_window::imgui_render_canvas()
{
	imgui_render_breadcrumbs();

	canvas_origin = ImGui::GetCursorScreenPos();
	canvas_size = ImGui::GetContentRegionAvail();
	canvas_size.x = (std::max)(canvas_size.x, 50.0f);
	canvas_size.y = (std::max)(canvas_size.y, 50.0f);

	ImGui::InvisibleButton("canvas", canvas_size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	const bool hovered = ImGui::IsItemHovered();
	const bool active = ImGui::IsItemActive();
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;

	build_view();
	if (request_frame_all)
	{
		frame_all(canvas_size);
		request_frame_all = false;
	}

	//	ホイールでズーム (マウス位置を中心に)
	if (hovered && io.MouseWheel != 0.0f)
	{
		const ImVec2 before = screen_to_world(mouse);
		zoom = std::clamp(zoom * (1.0f + io.MouseWheel * 0.1f), zoom_min, zoom_max);
		scroll = sub(scale(sub(mouse, canvas_origin), 1.0f / zoom), before);
	}

	//	中ボタン、または Alt + 左ドラッグで移動
	if (active && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) || (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))))
		scroll = add(scroll, scale(io.MouseDelta, 1.0f / zoom));

	//	描画
	ImDrawList* draw_list = ImGui::GetWindowDrawList();
	draw_list->PushClipRect(canvas_origin, add(canvas_origin, canvas_size), true);
	draw_grid(draw_list, canvas_origin, canvas_size);

	const node_ref hovered_node = hovered ? hit_test_node(mouse) : node_ref{};
	const int hovered_edge = (hovered && !hovered_node.is_valid()) ? hit_test_edge(mouse) : -1;
	const view_edge* selected_edge = find_selected_edge();
	for (size_t index = 0; index < edges.size(); ++index)
		draw_edge(draw_list, edges[index], &edges[index] == selected_edge, static_cast<int>(index) == hovered_edge);

	if (making_transition)
	{
		if (const view_node* source = find_view_node(transition_source))
		{
			const ImVec2 start = world_to_screen(add(source->position, scale(source->size, 0.5f)));
			ImVec2 end = mouse;
			if (const view_node* destination = find_view_node(hovered_node))
				end = world_to_screen(add(destination->position, scale(destination->size, 0.5f)));
			draw_list->AddLine(start, end, IM_COL32(255, 220, 80, 255), 2.0f * zoom);
		}
	}

	//	実行中のインスタンスがあれば、再生中のステートを重ねて描く
	const animator::instance_ptr debug = debug_target.lock();
	const state_graph::layer* debug_layer = debug ? debug->get_layer(current_layer) : nullptr;
	for (const view_node& node : nodes)
	{
		draw_node(draw_list, node, selection.kind == selection_kinds::node && selection.node == node.ref, node.ref == hovered_node);
		if (debug_layer)
			draw_node_debug(draw_list, node, *debug_layer);
	}
	draw_list->PopClipRect();

	//	操作
	if (making_transition)
	{
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			if (hovered_node.is_valid())
				create_transition(transition_source, hovered_node);
			making_transition = false;
		}
		else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			making_transition = false;
		}
	}
	else
	{
		//	選択とドラッグ開始
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt)
		{
			if (hovered_node.is_valid())
			{
				selection = {};
				selection.kind = selection_kinds::node;
				selection.node = hovered_node;
				drag_node = hovered_node;
				drag_offset = sub(screen_to_world(mouse), get_node_position(hovered_node));
			}
			else if (hovered_edge >= 0)
			{
				const view_edge& edge = edges[hovered_edge];
				select_edge(edge.source, edge.target, edge.is_default);
			}
			else
			{
				selection = {};
			}
		}

		//	ダブルクリックでマシンに入る/Up で戻る
		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			if (hovered_node.kind == node_kinds::machine)
			{
				machine_path.emplace_back(hovered_node.index);
				selection = {};
				drag_node = {};
				request_frame_all = true;
			}
			else if (hovered_node.kind == node_kinds::up && machine_path.size() > 1)
			{
				machine_path.pop_back();
				selection = {};
				drag_node = {};
				request_frame_all = true;
			}
		}

		//	ノードのドラッグ
		if (drag_node.is_valid())
		{
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f))
			{
				const ImVec2 position = sub(screen_to_world(mouse), drag_offset);
				const ImVec2 current = get_node_position(drag_node);
				if (std::fabs(position.x - current.x) >= 1.0f || std::fabs(position.y - current.y) >= 1.0f)
				{
					set_node_position(drag_node, position);
					if (drag_node.kind == node_kinds::state || drag_node.kind == node_kinds::machine)
						notify_changed();
				}
			}
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
				drag_node = {};
		}

		//	右クリックメニュー
		if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Right))
		{
			context_node = hovered_node;
			context_world_position = screen_to_world(mouse);
			if (hovered_node.is_valid())
			{
				selection = {};
				selection.kind = selection_kinds::node;
				selection.node = hovered_node;
			}
			else if (hovered_edge >= 0)
			{
				const view_edge& edge = edges[hovered_edge];
				select_edge(edge.source, edge.target, edge.is_default);
			}
			ImGui::OpenPopup("canvas_context");
		}
	}

	//	キー操作
	if (ImGui::IsWindowFocused() && !io.WantTextInput)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Delete))
			delete_selection();
		if (ImGui::IsKeyPressed(ImGuiKey_F))
			request_frame_all = true;
	}

	imgui_render_canvas_context_menu();
}

void animator_editor_window::imgui_render_canvas_context_menu()
{
	if (!ImGui::BeginPopup("canvas_context"))
		return;

	data& graph = editing.graph;
	const id machine_index = get_current_machine();
	const int x = static_cast<int>(std::round(context_world_position.x));
	const int y = static_cast<int>(std::round(context_world_position.y));

	auto select_node = [&](node_kinds kind, id index)
	{
		selection = {};
		selection.kind = selection_kinds::node;
		selection.node = { kind, index };
	};

	switch (context_node.kind)
	{
		case node_kinds::none:
		{
			if (ImGui::MenuItem("Create State"))
			{
				const std::string name = animator_graph_edit::make_unique_child_name(graph, machine_index, "New State");
				select_node(node_kinds::state, animator_graph_edit::add_state(editing, machine_index, name, x, y));
				notify_changed();
			}
			if (ImGui::MenuItem("Create Blend Tree State"))
			{
				const std::string name = animator_graph_edit::make_unique_child_name(graph, machine_index, "Blend Tree");
				const id state = animator_graph_edit::add_state(editing, machine_index, name, x, y);
				animator_graph_edit::add_blend_tree(graph, state);
				select_node(node_kinds::state, state);
				notify_changed();
			}
			if (ImGui::MenuItem("Create Sub-State Machine"))
			{
				const std::string name = animator_graph_edit::make_unique_child_name(graph, machine_index, "New StateMachine");
				select_node(node_kinds::machine, animator_graph_edit::add_machine(editing, machine_index, name, x, y));
				notify_changed();
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Frame All", "F"))
				request_frame_all = true;
			break;
		}
		case node_kinds::state:
		case node_kinds::machine:
		{
			const bool is_machine = context_node.kind == node_kinds::machine;
			if (ImGui::MenuItem("Make Transition"))
			{
				making_transition = true;
				transition_source = context_node;
			}
			if (ImGui::MenuItem("Set as Default") && machine_index < graph.machines.size())
			{
				data::transition_target& target = graph.machines[machine_index].default_target;
				target.kind = is_machine ? data::target_kinds::machine : data::target_kinds::state;
				target.index = context_node.index;
				notify_changed();
			}
			if (is_machine && ImGui::MenuItem("Open"))
			{
				machine_path.emplace_back(context_node.index);
				selection = {};
				request_frame_all = true;
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Delete", "Del"))
			{
				select_node(context_node.kind, context_node.index);
				delete_selection();
			}
			break;
		}
		case node_kinds::entry:
		case node_kinds::any_state:
		{
			if (ImGui::MenuItem("Make Transition"))
			{
				making_transition = true;
				transition_source = context_node;
			}
			break;
		}
		default:
		{
			ImGui::TextDisabled("no actions");
			break;
		}
	}
	ImGui::EndPopup();
}

bool animator_editor_window::create_transition(const node_ref& source, const node_ref& target)
{
	data& graph = editing.graph;
	const id machine_index = get_current_machine();
	if (machine_index >= graph.machines.size())
		return false;

	//	遷移先
	data::transition transition;
	switch (target.kind)
	{
		case node_kinds::state:		transition.target.kind = data::target_kinds::state;		transition.target.index = target.index;	break;
		case node_kinds::machine:	transition.target.kind = data::target_kinds::machine;	transition.target.index = target.index;	break;
		case node_kinds::exit:		transition.target.kind = data::target_kinds::exit;		transition.target.index = invalid_id;	break;
		default:
		{
			message = "cannot make a transition to this node";
			return false;
		}
	}

	//	遷移元ごとの登録先
	switch (source.kind)
	{
		case node_kinds::state:
		{
			if (source.index >= graph.states.size())
				return false;
			transition.exit_time = state_graph::normalized_time{ 0.75f };
			transition.duration = state_graph::seconds{ 0.25f };
			graph.states[source.index].transitions.emplace_back(std::move(transition));
			break;
		}
		case node_kinds::entry:
		{
			if (target.kind == node_kinds::exit)
			{
				message = "entry cannot go to exit";
				return false;
			}

			//	デフォルトが無ければデフォルトにする
			data::machine& machine = graph.machines[machine_index];
			if (machine.default_target.kind == data::target_kinds::none)
			{
				machine.default_target = transition.target;
				notify_changed();
				select_edge(source, target, true);
				return true;
			}
			machine.entry_transitions.emplace_back(std::move(transition));
			break;
		}
		case node_kinds::any_state:
		{
			if (target.kind == node_kinds::exit)
			{
				message = "any state cannot go to exit";
				return false;
			}
			transition.duration = state_graph::seconds{ 0.25f };
			graph.machines[machine_index].any_state_transitions.emplace_back(std::move(transition));
			break;
		}
		case node_kinds::machine:
		{
			if (source.index >= graph.machines.size() || source == target)
			{
				message = "cannot make a transition to the same machine";
				return false;
			}
			transition.duration = state_graph::seconds{ 0.25f };
			graph.machines[source.index].exit_transitions.emplace_back(std::move(transition));
			break;
		}
		default:
		{
			message = "cannot make a transition from this node";
			return false;
		}
	}

	notify_changed();
	select_edge(source, target, false);
	return true;
}

void animator_editor_window::delete_selection()
{
	data& graph = editing.graph;
	switch (selection.kind)
	{
		case selection_kinds::node:
		{
			if (selection.node.kind == node_kinds::state)
			{
				animator_graph_edit::remove_state(editing, selection.node.index);
				notify_changed();
			}
			else if (selection.node.kind == node_kinds::machine)
			{
				animator_graph_edit::remove_machine(editing, selection.node.index);
				notify_changed();
			}
			break;
		}
		case selection_kinds::edge:
		{
			const view_edge* edge = find_selected_edge();
			if (!edge)
				break;

			if (edge->is_default)
			{
				const id machine_index = get_current_machine();
				if (machine_index < graph.machines.size())
					graph.machines[machine_index].default_target = {};
			}
			else
			{
				//	同じリスト内の番号がずれないよう後ろから消す
				std::vector<transition_ref> refs = edge->transitions;
				std::sort(refs.begin(), refs.end(), [](const transition_ref& a, const transition_ref& b) { return a.index > b.index; });
				for (const transition_ref& ref : refs)
				{
					std::vector<data::transition>* transitions = animator_graph_edit::get_transition_list(graph, ref.owner, ref.owner_index);
					if (transitions && ref.index < transitions->size())
						transitions->erase(transitions->begin() + ref.index);
				}
			}
			notify_changed();
			break;
		}
		default:
		{
			break;
		}
	}
	selection = {};
	drag_node = {};
}

void animator_editor_window::select_edge(const node_ref& source, const node_ref& target, bool is_default)
{
	selection = {};
	if (!source.is_valid() || !target.is_valid())
		return;

	selection.kind = selection_kinds::edge;
	selection.edge_source = source;
	selection.edge_target = target;
	selection.edge_default = is_default;
}

const animator_editor_window::view_node* animator_editor_window::find_view_node(const node_ref& ref) const
{
	if (!ref.is_valid())
		return nullptr;

	for (const view_node& node : nodes)
	{
		if (node.ref == ref)
			return &node;
	}
	return nullptr;
}

const animator_editor_window::view_edge* animator_editor_window::find_selected_edge() const
{
	if (selection.kind != selection_kinds::edge)
		return nullptr;

	for (const view_edge& edge : edges)
	{
		if (edge.source == selection.edge_source && edge.target == selection.edge_target && edge.is_default == selection.edge_default)
			return &edge;
	}
	return nullptr;
}

bool animator_editor_window::machine_contains_state(id machine_index, const state_graph::layer& layer, const state_graph::state_node* state) const
{
	const state_graph::data& graph = editing.graph;
	if (machine_index >= graph.machines.size())
		return false;

	const state_graph::data::machine& machine = graph.machines[machine_index];
	for (id state_index : machine.states)
	{
		if (layer.get_state_node(state_index) == state)
			return true;
	}
	for (id child : machine.machines)
	{
		if (machine_contains_state(child, layer, state))
			return true;
	}
	return false;
}

bool animator_editor_window::node_contains_state(const node_ref& ref, const state_graph::layer& layer, const state_graph::state_node* state) const
{
	switch (ref.kind)
	{
		case node_kinds::state:		return layer.get_state_node(ref.index) == state;
		case node_kinds::machine:	return machine_contains_state(ref.index, layer, state);
		default:					return false;
	}
}

void animator_editor_window::draw_node_debug(ImDrawList* draw_list, const view_node& node, const state_graph::layer& layer) const
{
	//	今のステートは緑、遷移先のステートは黄色で囲み、下に進捗バーを出す
	const state_graph::active_state* current = layer.get_current_active_state();
	const state_graph::active_state* next = layer.get_next_active_state();
	const state_graph::active_state* found = nullptr;
	ImU32 color = 0;
	if (current && node_contains_state(node.ref, layer, current->node))
	{
		found = current;
		color = IM_COL32(80, 220, 120, 255);
	}
	else if (next && node_contains_state(node.ref, layer, next->node))
	{
		found = next;
		color = IM_COL32(240, 200, 60, 255);
	}
	if (!found)
		return;

	const ImVec2 minimum = world_to_screen(node.position);
	const ImVec2 maximum = world_to_screen(add(node.position, node.size));
	draw_list->AddRect(minimum, maximum, color, 4.0f * zoom, 0, 3.0f);

	//	ループすると 1 を超えるので小数部分だけ出す
	const double normalized = found->clock.get_normalized_time();
	const float progress = static_cast<float>(normalized - std::floor(normalized));
	const float bar_height = 4.0f * zoom;
	const ImVec2 bar_min(minimum.x, maximum.y - bar_height);
	draw_list->AddRectFilled(bar_min, maximum, IM_COL32(20, 20, 20, 200));
	draw_list->AddRectFilled(bar_min, ImVec2(minimum.x + (maximum.x - minimum.x) * progress, maximum.y), color);
}

animator_editor_window::node_ref animator_editor_window::hit_test_node(const ImVec2& screen_position) const
{
	//	後ろに描いたもの (上に見えるもの) を優先
	for (auto it = nodes.rbegin(); it != nodes.rend(); ++it)
	{
		const ImVec2 minimum = world_to_screen(it->position);
		const ImVec2 maximum = world_to_screen(add(it->position, it->size));
		if (screen_position.x >= minimum.x && screen_position.x <= maximum.x &&
			screen_position.y >= minimum.y && screen_position.y <= maximum.y)
			return it->ref;
	}
	return {};
}

bool animator_editor_window::compute_edge_points(const view_edge& edge, ImVec2& out_start, ImVec2& out_end) const
{
	const view_node* source = find_view_node(edge.source);
	const view_node* target = find_view_node(edge.target);
	if (!source || !target)
		return false;

	const ImVec2 a = world_to_screen(add(source->position, scale(source->size, 0.5f)));
	const ImVec2 b = world_to_screen(add(target->position, scale(target->size, 0.5f)));
	if (source == target)
	{
		out_start = a;
		out_end = a;
		return true;
	}

	//	往復の矢印が重ならないよう、進行方向の右側にずらす
	const ImVec2 direction = sub(b, a);
	const float distance = length(direction);
	if (distance <= FLT_EPSILON)
		return false;
	const ImVec2 normal(-direction.y / distance, direction.x / distance);
	const ImVec2 offset = scale(normal, 6.0f * zoom);
	out_start = add(a, offset);
	out_end = add(b, offset);
	return true;
}

int animator_editor_window::hit_test_edge(const ImVec2& screen_position) const
{
	for (size_t index = 0; index < edges.size(); ++index)
	{
		ImVec2 start, end;
		if (!compute_edge_points(edges[index], start, end))
			continue;

		if (edges[index].source == edges[index].target)
		{
			//	自己遷移はノード右上の輪
			const view_node* node = find_view_node(edges[index].source);
			const ImVec2 center = world_to_screen(add(node->position, ImVec2(node->size.x, 0.0f)));
			const float radius = 12.0f * zoom;
			if (std::fabs(length(sub(screen_position, center)) - radius) <= 5.0f)
				return static_cast<int>(index);
			continue;
		}

		if (distance_to_segment(screen_position, start, end) <= 6.0f)
			return static_cast<int>(index);
	}
	return -1;
}

void animator_editor_window::draw_grid(ImDrawList* draw_list, const ImVec2& origin, const ImVec2& size) const
{
	draw_list->AddRectFilled(origin, add(origin, size), IM_COL32(38, 38, 40, 255));

	const float step = grid_step * zoom;
	if (step < 8.0f)
		return;

	const ImU32 color = IM_COL32(52, 52, 56, 255);
	for (float x = std::fmod(scroll.x * zoom, step); x < size.x; x += step)
		draw_list->AddLine(ImVec2(origin.x + x, origin.y), ImVec2(origin.x + x, origin.y + size.y), color);
	for (float y = std::fmod(scroll.y * zoom, step); y < size.y; y += step)
		draw_list->AddLine(ImVec2(origin.x, origin.y + y), ImVec2(origin.x + size.x, origin.y + y), color);
}

void animator_editor_window::draw_node(ImDrawList* draw_list, const view_node& node, bool selected, bool hovered) const
{
	const ImVec2 minimum = world_to_screen(node.position);
	const ImVec2 maximum = world_to_screen(add(node.position, node.size));
	const float rounding = 4.0f * zoom;

	ImU32 fill = IM_COL32(75, 75, 80, 255);
	switch (node.ref.kind)
	{
		case node_kinds::state:		fill = node.is_default ? IM_COL32(200, 105, 40, 255) : IM_COL32(75, 75, 80, 255);	break;
		case node_kinds::machine:	fill = node.is_default ? IM_COL32(200, 105, 40, 255) : IM_COL32(70, 75, 110, 255);	break;
		case node_kinds::entry:		fill = IM_COL32(45, 130, 65, 255);	break;
		case node_kinds::any_state:	fill = IM_COL32(45, 140, 150, 255);	break;
		case node_kinds::exit:		fill = IM_COL32(165, 55, 55, 255);	break;
		case node_kinds::up:		fill = IM_COL32(90, 90, 95, 255);	break;
		default:														break;
	}

	//	マシンは重ねたカードに見せる
	if (node.ref.kind == node_kinds::machine)
	{
		const ImVec2 shift(5.0f * zoom, 5.0f * zoom);
		draw_list->AddRectFilled(add(minimum, shift), add(maximum, shift), IM_COL32(40, 42, 64, 255), rounding);
	}

	draw_list->AddRectFilled(minimum, maximum, fill, rounding);
	if (selected)
		draw_list->AddRect(minimum, maximum, IM_COL32(80, 160, 255, 255), rounding, 0, 2.5f);
	else if (hovered)
		draw_list->AddRect(minimum, maximum, IM_COL32(220, 220, 220, 255), rounding, 0, 1.5f);
	else
		draw_list->AddRect(minimum, maximum, IM_COL32(20, 20, 20, 255), rounding, 0, 1.0f);

	//	名前 (小さすぎる時は描かない)
	if (zoom < 0.45f)
		return;
	ImFont* font = ImGui::GetFont();
	const float font_size = ImGui::GetFontSize() * zoom;
	const ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, node.label.c_str());
	const ImVec2 position((minimum.x + maximum.x - text_size.x) * 0.5f, (minimum.y + maximum.y - text_size.y) * 0.5f);
	const ImVec4 clip(minimum.x + 2.0f, minimum.y, maximum.x - 2.0f, maximum.y);
	draw_list->AddText(font, font_size, ImVec2((std::max)(position.x, minimum.x + 4.0f), position.y), IM_COL32(255, 255, 255, 255), node.label.c_str(), nullptr, 0.0f, &clip);
}

void animator_editor_window::draw_edge(ImDrawList* draw_list, const view_edge& edge, bool selected, bool hovered) const
{
	ImVec2 start, end;
	if (!compute_edge_points(edge, start, end))
		return;

	ImU32 color = IM_COL32(200, 200, 200, 255);
	if (selected)
		color = IM_COL32(80, 160, 255, 255);
	else if (hovered)
		color = IM_COL32(255, 255, 255, 255);
	else if (edge.is_default)
		color = IM_COL32(230, 140, 50, 255);
	const float thickness = 2.0f * zoom;

	//	自己遷移
	if (edge.source == edge.target)
	{
		const view_node* node = find_view_node(edge.source);
		const ImVec2 center = world_to_screen(add(node->position, ImVec2(node->size.x, 0.0f)));
		const float radius = 12.0f * zoom;
		draw_list->AddCircle(center, radius, color, 20, thickness);
		const float size = 5.0f * zoom;
		const ImVec2 tip(center.x - radius, center.y + size);
		draw_list->AddTriangleFilled(tip, ImVec2(tip.x - size, tip.y - size * 1.5f), ImVec2(tip.x + size, tip.y - size * 1.5f), color);
		return;
	}

	draw_list->AddLine(start, end, color, thickness);

	//	中央に矢印
	const ImVec2 direction = sub(end, start);
	const float distance = length(direction);
	if (distance <= FLT_EPSILON)
		return;
	const ImVec2 forward = scale(direction, 1.0f / distance);
	const ImVec2 normal(-forward.y, forward.x);
	const float size = 7.0f * zoom;
	const ImVec2 middle = scale(add(start, end), 0.5f);
	const int arrow_count = edge.transitions.size() > 1 ? 3 : 1;
	for (int index = 0; index < arrow_count; ++index)
	{
		const float shift = (static_cast<float>(index) - static_cast<float>(arrow_count - 1) * 0.5f) * size * 1.6f;
		const ImVec2 center = add(middle, scale(forward, shift));
		const ImVec2 tip = add(center, scale(forward, size));
		const ImVec2 back = sub(center, scale(forward, size));
		draw_list->AddTriangleFilled(tip, add(back, scale(normal, size * 0.8f)), sub(back, scale(normal, size * 0.8f)), color);
	}
}
#endif	//	defined(USE_IMGUI)
