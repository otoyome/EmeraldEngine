#include "Editor/Windows/animator_editor_window.h"

#if defined(USE_IMGUI)
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <filesystem>

#include "imgui.h"
#include "ImGuiExternal/imgui_external.h"

#include "Core/charset.h"
#include "Core/logger.h"
#include "Resource/resource_manager.h"
#include "System/asset_browser.h"
#include "System/StateGraph/blend_tree.h"

namespace
{
	using data = state_graph::data;

	const ImVec4 warning_color = { 1.0f, 0.75f, 0.3f, 1.0f };
	const ImVec4 error_color = { 1.0f, 0.4f, 0.4f, 1.0f };

	//	内部の文字列 (Shift-JIS) を ImGui 表示用 (UTF-8) にする
	std::string to_utf8(std::string_view text)
	{
		return core::convert_shift_jis_to_utf8(text);
	}

	//	変数の型の表示名
	const char* get_variable_type_name(state_graph::variable_types type)
	{
		switch (type)
		{
			case state_graph::variable_types::int_value:		return "Int";
			case state_graph::variable_types::float_value:		return "Float";
			case state_graph::variable_types::bool_value:		return "Bool";
			case state_graph::variable_types::trigger_value:	return "Trigger";
			case state_graph::variable_types::string_value:		return "String";
			default:											return "None";
		}
	}

	//	変数の型の選択肢
	constexpr state_graph::variable_types variable_type_list[] =
	{
		state_graph::variable_types::float_value,
		state_graph::variable_types::int_value,
		state_graph::variable_types::bool_value,
		state_graph::variable_types::trigger_value,
		state_graph::variable_types::string_value,
	};

	//	比較方法の表示名
	const char* get_condition_mode_name(data::condition_modes mode)
	{
		switch (mode)
		{
			case data::condition_modes::equal:			return "==";
			case data::condition_modes::not_equal:		return "!=";
			case data::condition_modes::less:			return "<";
			case data::condition_modes::less_equal:		return "<=";
			case data::condition_modes::greater:		return ">";
			case data::condition_modes::greater_equal:	return ">=";
			default:									return "?";
		}
	}

	//	比較方法を選択肢から選ぶ
	bool select_condition_mode(data::condition_modes& mode, std::initializer_list<data::condition_modes> modes)
	{
		bool changed = false;
		ImGui::SetNextItemWidth(60.0f);
		if (ImGui::BeginCombo("##mode", get_condition_mode_name(mode)))
		{
			for (data::condition_modes candidate : modes)
			{
				if (ImGui::Selectable(get_condition_mode_name(candidate), candidate == mode))
				{
					mode = candidate;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	//	変数の値を型に合わせて編集
	bool edit_variable_value(const char* label, state_graph::variable_value& value)
	{
		if (int* int_value = std::get_if<int>(&value))
			return ImGui::InputInt(label, int_value);
		if (float* float_value = std::get_if<float>(&value))
			return ImGui::DragFloat(label, float_value, 0.01f);
		if (bool* bool_value = std::get_if<bool>(&value))
			return ImGui::Checkbox(label, bool_value);
		if (state_graph::trigger* trigger_value = std::get_if<state_graph::trigger>(&value))
			return ImGui::Checkbox(label, &trigger_value->value);
		if (std::string* string_value = std::get_if<std::string>(&value))
			return ImGui::InputTextUtf8(label, *string_value);
		ImGui::TextDisabled("-");
		return false;
	}

	//	実行中の変数を型に合わせて編集
	void edit_live_variable(const char* label, state_graph::variable_container& variables, const state_graph::variable_definition& definition)
	{
		const core::hash_key key = core::generate_hash(definition.name);
		switch (definition.get_type())
		{
			case state_graph::variable_types::int_value:
			{
				if (const int* current = variables.get<int>(key))
				{
					int value = *current;
					if (ImGui::InputInt(label, &value))
						variables.set(key, value);
					return;
				}
				break;
			}
			case state_graph::variable_types::float_value:
			{
				if (const float* current = variables.get<float>(key))
				{
					float value = *current;
					if (ImGui::DragFloat(label, &value, 0.01f))
						variables.set(key, value);
					return;
				}
				break;
			}
			case state_graph::variable_types::bool_value:
			{
				if (const bool* current = variables.get<bool>(key))
				{
					bool value = *current;
					if (ImGui::Checkbox(label, &value))
						variables.set(key, value);
					return;
				}
				break;
			}
			case state_graph::variable_types::trigger_value:
			{
				if (const state_graph::trigger* current = variables.get<state_graph::trigger>(key))
				{
					state_graph::trigger value = *current;
					if (ImGui::Checkbox(label, &value.value))
						variables.set(key, value);
					return;
				}
				break;
			}
			case state_graph::variable_types::string_value:
			{
				if (const std::string* current = variables.get<std::string>(key))
				{
					std::string value = *current;
					if (ImGui::InputTextUtf8(label, value))
						variables.set(key, value);
					return;
				}
				break;
			}
			default:
			{
				break;
			}
		}
		ImGui::TextDisabled("-");
	}
}

animator_editor_window::animator_editor_window(std::string_view file_path)
: file_path(file_path)
{
	load();
}

animator_editor_window::~animator_editor_window()
{
}

void animator_editor_window::register_asset_handlers(std::shared_ptr<editor_items::context> context)
{
	auto* browser = asset_browser::instance();
	const std::string extension = std::string(".") + std::string(animator_resource::extension);

	//	ダブルクリックでファイルごとの窓を開く
	asset_browser::open_handler open;
	open.label = "Animator Editor";
	open.extensions = { extension };
	open.open_file = [context](const core::cache_string& file_path) mutable
	{
		editor_items::open_window<animator_editor_window>(context, file_path.view());
	};
	browser->register_open_handler(std::move(open));

	//	Base Layer だけを持つアニメーターを作る
	asset_browser::create_handler create;
	create.label = "Animator";
	create.default_name = "NewAnimator";
	create.extension = extension;
	create.create = [](std::string_view file_path)
	{
		auto resource = std::make_shared<animator_resource>();
		resource->set_data(animator_graph_edit::create_default());
		return resource_manager::instance()->save(resource, file_path);
	};
	browser->register_create_handler(std::move(create));
}

std::string animator_editor_window::get_label() const
{
	const std::string name = std::filesystem::path(file_path).filename().string();
	return "Animator : " + to_utf8(name) + (dirty ? " *" : "");
}

void animator_editor_window::on_file_moved(std::string_view new_file_path)
{
	file_path = std::string(new_file_path);
}

bool animator_editor_window::load()
{
	auto operation = resource_manager::instance()->load<animator_resource>(file_path);
	if (!operation || !operation->is_succeeded())
	{
		message = "load failed: " + to_utf8(file_path);
		DEBUG_ERROR_CATEGORY(core::logger::categorys::system, "animator_editor open failed[%s]", file_path.c_str());
		return false;
	}

	target = operation->get_resource();
	loaded = true;
	revert();
	return true;
}

void animator_editor_window::revert()
{
	if (!target)
		return;

	editing = target->get_data();
	animator_graph_edit::normalize(editing);
	committed = editing;
	undo_stack.clear();
	redo_stack.clear();
	changed_this_frame = false;
	dirty = false;

	selection = {};
	drag_node = {};
	making_transition = false;
	machine_path.clear();
	current_layer = 0;
	request_frame_all = true;
	message.clear();
}

bool animator_editor_window::save()
{
	if (!target)
		return false;

	animator_graph_edit::normalize(editing);
	target->set_data(editing);
	if (!resource_manager::instance()->save(target, file_path))
	{
		message = "save failed: " + to_utf8(file_path);
		return false;
	}

	dirty = false;
	message = "saved: " + to_utf8(file_path);
	return true;
}

void animator_editor_window::notify_changed()
{
	//	同じ項目を操作し続けている間 (ドラッグ/入力中) は 1 回分にまとめる
	const ImGuiID active_id = ImGui::GetActiveID();
	if (!changed_this_frame)
	{
		if (active_id == 0 || active_id != coalesce_id)
		{
			undo_stack.emplace_back(committed);
			if (undo_stack.size() > undo_max)
				undo_stack.erase(undo_stack.begin());
			redo_stack.clear();
		}
		coalesce_id = active_id;
		changed_this_frame = true;
	}
	dirty = true;
}

void animator_editor_window::end_frame_changes()
{
	if (!changed_this_frame)
		return;

	committed = editing;
	changed_this_frame = false;
}

void animator_editor_window::undo()
{
	if (undo_stack.empty())
		return;

	redo_stack.emplace_back(std::move(editing));
	editing = std::move(undo_stack.back());
	undo_stack.pop_back();
	committed = editing;
	changed_this_frame = false;
	dirty = true;

	selection = {};
	drag_node = {};
	making_transition = false;
}

void animator_editor_window::redo()
{
	if (redo_stack.empty())
		return;

	undo_stack.emplace_back(std::move(editing));
	editing = std::move(redo_stack.back());
	redo_stack.pop_back();
	committed = editing;
	changed_this_frame = false;
	dirty = true;

	selection = {};
	drag_node = {};
	making_transition = false;
}

void animator_editor_window::render_window(std::shared_ptr<editor_items::context>& context, bool& open)
{
	const std::string title = get_label() + "###animator_editor:" + to_utf8(file_path);
	ImGui::SetNextWindowSize(ImVec2(1280.0f, 720.0f), ImGuiCond_FirstUseEver);
	if (ImGui::Begin(title.c_str(), &open))
	{
		//	何も操作していなければ、次の変更は新しい「元に戻す」にする
		if (ImGui::GetActiveID() == 0)
			coalesce_id = 0;

		imgui_render_toolbar(context);
		if (!message.empty())
			ImGui::TextUnformatted(message.c_str());
		ImGui::Separator();

		if (loaded && target)
		{
			//	ショートカット (文字入力中は除く)
			const ImGuiIO& io = ImGui::GetIO();
			if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput)
			{
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
					undo();
				else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
					redo();
				else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
					save();
			}

			collect_clip_names();
			validate_view();

			//	左: レイヤー/パラメーター
			if (ImGui::BeginChild("side", ImVec2(240.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
			{
				if (ImGui::BeginTabBar("side_tabs"))
				{
					if (ImGui::BeginTabItem("Layers"))
					{
						imgui_render_layers();
						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem("Parameters"))
					{
						imgui_render_parameters();
						ImGui::EndTabItem();
					}
					ImGui::EndTabBar();
				}
			}
			ImGui::EndChild();
			ImGui::SameLine();

			//	中央: グラフ
			constexpr float inspector_width = 340.0f;
			const float graph_width = std::max(200.0f, ImGui::GetContentRegionAvail().x - inspector_width);
			if (ImGui::BeginChild("graph", ImVec2(graph_width, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove))
				imgui_render_canvas();
			ImGui::EndChild();
			ImGui::SameLine();

			//	右: インスペクター
			if (ImGui::BeginChild("inspector", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
				imgui_render_inspector();
			ImGui::EndChild();
		}

		end_frame_changes();
	}
	ImGui::End();
}

void animator_editor_window::imgui_render_toolbar(std::shared_ptr<editor_items::context>& context)
{
	ImGui::BeginDisabled(!dirty);
	if (ImGui::Button("save"))
		save();
	ImGui::SameLine();
	if (ImGui::Button("revert"))
		revert();
	ImGui::EndDisabled();

	ImGui::SameLine();
	ImGui::BeginDisabled(undo_stack.empty());
	if (ImGui::Button("undo"))
		undo();
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(redo_stack.empty());
	if (ImGui::Button("redo"))
		redo();
	ImGui::EndDisabled();

	//	クリップ名の候補を出すモデル (保存しない)
	ImGui::SameLine();
	ImGui::TextUnformatted("clip source:");
	ImGui::SameLine();
	editor_items::edit_model_resource_item(context, clip_source_model);

	ImGui::SameLine();
	ImGui::TextDisabled("%s", dirty ? "* modified" : "");

	ImGui::SameLine();
	imgui_render_debug_target();
}

void animator_editor_window::collect_clip_names()
{
	clip_names.clear();
	if (!clip_source_model)
		return;

	for (const animation::data& clip : clip_source_model->get_animations())
		clip_names.emplace_back(clip.name);
}

void animator_editor_window::imgui_render_layers()
{
	data& graph = editing.graph;

	if (ImGui::Button("+ layer"))
	{
		current_layer = animator_graph_edit::add_layer(editing, "New Layer");
		machine_path.clear();
		selection = {};
		request_frame_all = true;
		notify_changed();
	}

	for (size_t index = 0; index < graph.layers.size(); ++index)
	{
		ImGui::PushID(static_cast<int>(index));
		if (ImGui::Selectable(to_utf8(graph.layers[index].name).c_str(), index == current_layer))
		{
			current_layer = index;
			machine_path.clear();
			selection = {};
			request_frame_all = true;
		}
		ImGui::PopID();
	}

	if (current_layer >= graph.layers.size())
		return;

	ImGui::SeparatorText("Layer");
	data::layer& layer = graph.layers[current_layer];
	if (ImGui::InputTextUtf8("name", layer.name))
	{
		//	ルートマシンの名前もレイヤー名に合わせる
		if (layer.root_machine < graph.machines.size())
			graph.machines[layer.root_machine].name = layer.name;
		notify_changed();
	}

	ImGui::BeginDisabled(graph.layers.size() <= 1);
	if (ImGui::Button("delete layer"))
	{
		animator_graph_edit::remove_layer(editing, current_layer);
		current_layer = std::min(current_layer, graph.layers.size() - 1);
		machine_path.clear();
		selection = {};
		request_frame_all = true;
		notify_changed();
	}
	ImGui::EndDisabled();
}

void animator_editor_window::imgui_render_parameters()
{
	data& graph = editing.graph;

	if (ImGui::Button("+ parameter"))
		ImGui::OpenPopup("add_parameter");
	if (ImGui::BeginPopup("add_parameter"))
	{
		for (state_graph::variable_types type : variable_type_list)
		{
			if (ImGui::MenuItem(get_variable_type_name(type)))
			{
				animator_graph_edit::add_variable(graph, type);
				notify_changed();
			}
		}
		ImGui::EndPopup();
	}

	if (!ImGui::BeginTable("parameters", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
		return;

	ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 2.0f);
	ImGui::TableSetupColumn("type", ImGuiTableColumnFlags_WidthStretch, 1.2f);
	ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 1.5f);
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 20.0f);

	for (size_t index = 0; index < graph.variables.size(); ++index)
	{
		state_graph::variable_definition& variable = graph.variables[index];
		ImGui::PushID(static_cast<int>(index));
		ImGui::TableNextRow();

		//	名前 (入力を確定した時に参照ごと付け替える)
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		std::string temporary = variable.name;
		std::string& text = renaming_variable == static_cast<int>(index) ? rename_buffer : temporary;
		ImGui::InputTextUtf8("##name", text);
		if (ImGui::IsItemActivated())
		{
			renaming_variable = static_cast<int>(index);
			rename_buffer = variable.name;
		}
		if (ImGui::IsItemDeactivated() && renaming_variable == static_cast<int>(index))
		{
			if (rename_buffer != variable.name)
			{
				if (animator_graph_edit::rename_variable(graph, index, rename_buffer))
					notify_changed();
				else
					message = "rename failed (empty or duplicated): " + to_utf8(rename_buffer);
			}
			renaming_variable = -1;
		}

		//	型
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo("##type", get_variable_type_name(variable.get_type())))
		{
			for (state_graph::variable_types type : variable_type_list)
			{
				if (ImGui::Selectable(get_variable_type_name(type), type == variable.get_type()))
				{
					animator_graph_edit::change_variable_type(graph, index, type);
					notify_changed();
				}
			}
			ImGui::EndCombo();
		}

		//	初期値
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (edit_variable_value("##value", graph.variables[index].value))
			notify_changed();

		//	削除
		ImGui::TableNextColumn();
		const bool remove = ImGui::SmallButton("x");
		ImGui::PopID();
		if (remove)
		{
			animator_graph_edit::remove_variable(graph, index);
			renaming_variable = -1;
			notify_changed();
			break;
		}
	}
	ImGui::EndTable();

	//	実行中のインスタンスの値
	if (const animator::instance_ptr debug = debug_target.lock())
		imgui_render_debug_parameters(*debug);
}

void animator_editor_window::imgui_render_debug_target()
{
	ImGui::TextUnformatted("debug:");
	ImGui::SameLine();

	const std::vector<animator::debug_entry> entries = animator::collect_debug_instances(target);
	const animator::instance_ptr current = debug_target.lock();
	std::string preview = "(none)";
	for (const animator::debug_entry& entry : entries)
	{
		if (current && entry.target.lock() == current)
			preview = to_utf8(entry.name);
	}

	ImGui::SetNextItemWidth(200.0f);
	if (ImGui::BeginCombo("##debug_target", preview.c_str()))
	{
		if (ImGui::Selectable("(none)", !current))
			debug_target.reset();
		for (size_t index = 0; index < entries.size(); ++index)
		{
			const animator::instance_ptr candidate = entries[index].target.lock();
			if (!candidate)
				continue;
			ImGui::PushID(static_cast<int>(index));
			if (ImGui::Selectable(to_utf8(entries[index].name).c_str(), candidate == current))
				debug_target = candidate;
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}

	//	実行中のインスタンスは構築した時のグラフで動いているので、編集後はずれる
	if (current && dirty)
	{
		ImGui::SameLine();
		ImGui::TextColored(warning_color, "(edited: may not match)");
	}
}

void animator_editor_window::imgui_render_debug_parameters(animator::instance& debug)
{
	ImGui::SeparatorText("Live");
	if (!ImGui::BeginTable("live_parameters", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
		return;

	state_graph::variable_container& variables = debug.get_variables();
	for (size_t index = 0; index < editing.graph.variables.size(); ++index)
	{
		const state_graph::variable_definition& definition = editing.graph.variables[index];
		ImGui::PushID(static_cast<int>(index));
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(to_utf8(definition.name).c_str());
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		edit_live_variable("##live", variables, definition);
		ImGui::PopID();
	}
	ImGui::EndTable();
}

void animator_editor_window::imgui_render_inspector()
{
	switch (selection.kind)
	{
		case selection_kinds::node:
		{
			switch (selection.node.kind)
			{
				case node_kinds::state:		imgui_render_state_inspector(selection.node.index);			break;
				case node_kinds::machine:	imgui_render_machine_inspector(selection.node.index);		break;
				case node_kinds::entry:		imgui_render_entry_inspector(selection.node.index);			break;
				case node_kinds::any_state:	imgui_render_any_state_inspector(selection.node.index);		break;
				case node_kinds::exit:
				{
					ImGui::SeparatorText("Exit");
					ImGui::TextWrapped("Leaves this state machine. Transitions after exit are set on this machine's node in the parent machine.");
					break;
				}
				case node_kinds::up:
				{
					ImGui::SeparatorText("Up");
					ImGui::TextWrapped("Parent state machine. Double click to go up.");
					break;
				}
				default:
				{
					break;
				}
			}
			break;
		}
		case selection_kinds::edge:
		{
			if (const view_edge* edge = find_selected_edge())
				imgui_render_edge_inspector(*edge);
			break;
		}
		default:
		{
			ImGui::SeparatorText("Animator");
			ImGui::TextWrapped("Right click: create state / sub-state machine, make transition");
			ImGui::TextWrapped("Double click machine: open / Up: go back");
			ImGui::TextWrapped("Middle drag or Alt + left drag: pan, wheel: zoom, F: frame all");
			ImGui::TextWrapped("Delete: delete selection, Ctrl+Z / Ctrl+Y: undo / redo");
			break;
		}
	}
}

void animator_editor_window::imgui_render_state_inspector(id state_index)
{
	data& graph = editing.graph;
	if (state_index >= graph.states.size() || state_index >= editing.animations.size())
		return;

	data::state& state = graph.states[state_index];
	animator::data::animation& animation = editing.animations[state_index];

	ImGui::SeparatorText("State");
	if (ImGui::InputTextUtf8("name", state.name))
		notify_changed();
	if (animator_graph_edit::count_child_name(graph, animator_graph_edit::find_parent_machine_of_state(graph, state_index), state.name) > 1)
		ImGui::TextColored(error_color, "name is duplicated in this machine");
	if (ImGui::InputTextUtf8("tag", state.tag))
		notify_changed();
	if (ImGui::DragFloat("speed", &state.speed, 0.01f, 0.0f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		notify_changed();
	if (select_float_variable("speed parameter", state.speed_variable))
		notify_changed();

	ImGui::SeparatorText("Motion");
	const bool use_blend_tree = state.blend_tree != invalid_id;
	if (ImGui::RadioButton("clip##motion_type", !use_blend_tree) && use_blend_tree)
	{
		state.blend_tree = invalid_id;
		animator_graph_edit::remove_unused_blend_trees(graph);
		notify_changed();
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("blend tree##motion_type", use_blend_tree) && !use_blend_tree)
	{
		animator_graph_edit::add_blend_tree(graph, state_index);
		notify_changed();
	}

	if (state.blend_tree == invalid_id)
	{
		if (select_clip("clip", animation.clip))
			notify_changed();
		if (!clip_names.empty() && !animation.clip.empty() &&
			std::find(clip_names.begin(), clip_names.end(), animation.clip) == clip_names.end())
			ImGui::TextColored(warning_color, "clip is not found in clip source");
	}
	else
	{
		imgui_render_blend_tree(state_index);
	}
	if (ImGui::Checkbox("loop", &animation.loop))
		notify_changed();

	ImGui::SeparatorText("Notify");
	if (ImGui::InputTextUtf8("enter", state.enter_notify))
		notify_changed();
	if (ImGui::InputTextUtf8("update", state.update_notify))
		notify_changed();
	if (ImGui::InputTextUtf8("exit", state.exit_notify))
		notify_changed();

	ImGui::SeparatorText("Transitions");
	imgui_render_transition_list(animator_graph_edit::owner_kinds::state, state_index);
}

void animator_editor_window::imgui_render_blend_tree(id state_index)
{
	data& graph = editing.graph;
	if (state_index >= graph.states.size())
		return;

	const id tree_index = graph.states[state_index].blend_tree;
	if (tree_index >= graph.blend_trees.size())
		return;

	data::blend_tree& tree = graph.blend_trees[tree_index];
	int type = static_cast<int>(tree.type);
	if (ImGui::Combo("type", &type, "1D\0" "2D\0"))
	{
		tree.type = static_cast<data::blend_types>(type);
		notify_changed();
	}

	const bool two_dimension = tree.type == data::blend_types::dimension2;
	if (select_float_variable("parameter x", tree.variable_x))
		notify_changed();
	if (two_dimension && select_float_variable("parameter y", tree.variable_y))
		notify_changed();

	draw_blend_tree_diagram(tree_index);

	const int column_count = two_dimension ? 4 : 3;
	if (ImGui::BeginTable("points", column_count, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("clip", ImGuiTableColumnFlags_WidthStretch, 2.0f);
		ImGui::TableSetupColumn("x", ImGuiTableColumnFlags_WidthStretch, 1.0f);
		if (two_dimension)
			ImGui::TableSetupColumn("y", ImGuiTableColumnFlags_WidthStretch, 1.0f);
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 20.0f);
		ImGui::TableHeadersRow();

		for (size_t index = 0; index < tree.points.size(); ++index)
		{
			data::blend_point& point = tree.points[index];
			ImGui::PushID(static_cast<int>(index));
			ImGui::TableNextRow();

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (select_clip("##clip", point.name))
				notify_changed();

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::DragFloat("##x", &point.position.x, 0.01f, 0.0f, 0.0f, "%.2f"))
				notify_changed();

			if (two_dimension)
			{
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::DragFloat("##y", &point.position.y, 0.01f, 0.0f, 0.0f, "%.2f"))
					notify_changed();
			}

			ImGui::TableNextColumn();
			const bool remove = ImGui::SmallButton("x##remove_point");
			ImGui::PopID();
			if (remove)
			{
				tree.points.erase(tree.points.begin() + index);
				notify_changed();
				break;
			}
		}
		ImGui::EndTable();
	}

	if (ImGui::Button("+ point"))
	{
		tree.points.emplace_back();
		notify_changed();
	}
}

namespace
{
	//	ブレンドツリーの図のポイントの色 (順番に使う)
	constexpr ImU32 blend_point_colors[] =
	{
		IM_COL32(86, 156, 214, 255),
		IM_COL32(220, 140, 70, 255),
		IM_COL32(120, 200, 120, 255),
		IM_COL32(200, 110, 190, 255),
		IM_COL32(220, 200, 90, 255),
		IM_COL32(110, 200, 210, 255),
	};

	//	ポイントの色 (alpha は 0?255)
	ImU32 get_blend_point_color(size_t index, int alpha)
	{
		const ImU32 color = blend_point_colors[index % std::size(blend_point_colors)];
		return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::clamp(alpha, 0, 255)) << IM_COL32_A_SHIFT);
	}

	constexpr int blend_drag_none = -1;		//	ドラッグしていない
	constexpr int blend_drag_preview = -2;	//	試す位置をドラッグ中
}

void animator_editor_window::draw_blend_tree_diagram(id tree_index)
{
	data& graph = editing.graph;
	if (tree_index >= graph.blend_trees.size())
		return;

	data::blend_tree& tree = graph.blend_trees[tree_index];
	const bool two_dimension = tree.type == data::blend_types::dimension2;

	//	別のブレンドツリーに切り替わったら試す位置を戻す
	if (blend_preview_tree != tree_index)
	{
		blend_preview_tree = tree_index;
		blend_preview = ImVec2(0.0f, 0.0f);
		blend_drag_point = blend_drag_none;
	}

	//	図の領域
	const float line_height = ImGui::GetTextLineHeight();
	const float width = std::max(ImGui::GetContentRegionAvail().x, 120.0f);
	const float height = two_dimension ? std::min(width, 300.0f) : 70.0f + line_height * 2.0f;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 corner(origin.x + width, origin.y + height);
	ImGui::InvisibleButton("##blend_diagram", ImVec2(width, height));
	const bool hovered = ImGui::IsItemHovered();
	const bool active = ImGui::IsItemActive();
	const bool activated = ImGui::IsItemActivated();

	//	表示範囲はポイントから決める (ポイントをドラッグしている間は固定して、図が動かないようにする)
	if (blend_drag_point < 0)
	{
		ImVec4 range(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
		for (const data::blend_point& point : tree.points)
		{
			range.x = std::min(range.x, point.position.x);
			range.y = std::min(range.y, point.position.y);
			range.z = std::max(range.z, point.position.x);
			range.w = std::max(range.w, point.position.y);
		}
		if (tree.points.empty())
			range = ImVec4(-1.0f, -1.0f, 1.0f, 1.0f);
		blend_view_range = range;
	}

	//	値の範囲と描く範囲
	ImVec2 view_min;
	ImVec2 view_max;
	ImVec2 plot_min;
	ImVec2 plot_max;
	if (two_dimension)
	{
		//	2D は縦横同じ縮尺にして、ポイントが全部入る正方形にする
		const float center_x = (blend_view_range.x + blend_view_range.z) * 0.5f;
		const float center_y = (blend_view_range.y + blend_view_range.w) * 0.5f;
		float half = std::max(blend_view_range.z - blend_view_range.x, blend_view_range.w - blend_view_range.y) * 0.5f;
		if (half < 0.001f)
			half = 1.0f;
		half *= 1.2f;
		view_min = ImVec2(center_x - half, center_y - half);
		view_max = ImVec2(center_x + half, center_y + half);

		const float side = std::min(width, height) - 16.0f;
		plot_min = ImVec2(origin.x + (width - side) * 0.5f, origin.y + (height - side) * 0.5f);
		plot_max = ImVec2(plot_min.x + side, plot_min.y + side);
	}
	else
	{
		//	1D は横が値、縦が影響度 (下が 0、上が 1)
		float min_x = blend_view_range.x;
		float max_x = blend_view_range.z;
		if (max_x - min_x < 0.001f)
		{
			min_x -= 0.5f;
			max_x += 0.5f;
		}
		const float margin = (max_x - min_x) * 0.08f;
		view_min = ImVec2(min_x - margin, 0.0f);
		view_max = ImVec2(max_x + margin, 1.0f);

		plot_min = ImVec2(origin.x + 8.0f, origin.y + 10.0f);
		plot_max = ImVec2(corner.x - 8.0f, origin.y + 70.0f);
	}

	const auto to_screen = [&](float x, float y)
	{
		const float u = (x - view_min.x) / (view_max.x - view_min.x);
		const float v = (y - view_min.y) / (view_max.y - view_min.y);
		return ImVec2(plot_min.x + u * (plot_max.x - plot_min.x), plot_max.y - v * (plot_max.y - plot_min.y));
	};
	const auto from_screen = [&](const ImVec2& position)
	{
		const float u = (position.x - plot_min.x) / (plot_max.x - plot_min.x);
		const float v = (plot_max.y - position.y) / (plot_max.y - plot_min.y);
		return ImVec2(view_min.x + u * (view_max.x - view_min.x), view_min.y + v * (view_max.y - view_min.y));
	};
	const auto get_marker = [&](const data::blend_point& point)
	{
		return two_dimension ? to_screen(point.position.x, point.position.y) : to_screen(point.position.x, 1.0f);
	};

	//	カーソルの下のポイント
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	int hovered_point = blend_drag_none;
	if (hovered)
	{
		float nearest = 8.0f * 8.0f;
		for (size_t index = 0; index < tree.points.size(); ++index)
		{
			const ImVec2 marker = get_marker(tree.points[index]);
			const float distance = (marker.x - mouse.x) * (marker.x - mouse.x) + (marker.y - mouse.y) * (marker.y - mouse.y);
			if (distance < nearest)
			{
				nearest = distance;
				hovered_point = static_cast<int>(index);
			}
		}
	}

	//	ポイントを掴んだらポイントを動かし、何も無い所を掴んだら試す位置を動かす
	if (activated)
		blend_drag_point = hovered_point >= 0 ? hovered_point : blend_drag_preview;
	if (active)
	{
		const ImVec2 value = from_screen(mouse);
		if (blend_drag_point >= 0 && blend_drag_point < static_cast<int>(tree.points.size()))
		{
			data::blend_point& point = tree.points[blend_drag_point];
			const float x = std::round(value.x * 100.0f) / 100.0f;
			const float y = two_dimension ? std::round(value.y * 100.0f) / 100.0f : point.position.y;
			if (point.position.x != x || point.position.y != y)
			{
				point.position.x = x;
				point.position.y = y;
				notify_changed();
			}
		}
		else if (blend_drag_point == blend_drag_preview)
		{
			blend_preview.x = std::clamp(value.x, view_min.x, view_max.x);
			if (two_dimension)
				blend_preview.y = std::clamp(value.y, view_min.y, view_max.y);
		}
	}
	else
	{
		blend_drag_point = blend_drag_none;
	}

	//	試す位置での各ポイントの影響度 (実行時と同じ計算)
	state_graph::blend_tree preview_tree(tree.type, std::string_view(), std::string_view());
	for (const data::blend_point& point : tree.points)
		preview_tree.add_point({ point.name, point.position });
	std::vector<float> weights;
	preview_tree.compute_weights(blend_preview.x, blend_preview.y, weights);

	//	背景
	ImDrawList* draw_list = ImGui::GetWindowDrawList();
	draw_list->AddRectFilled(origin, corner, IM_COL32(28, 28, 32, 255), 4.0f);
	draw_list->AddRect(origin, corner, IM_COL32(70, 70, 80, 255), 4.0f);
	draw_list->PushClipRect(origin, corner, true);

	const ImU32 preview_color = IM_COL32(230, 70, 70, 255);
	const ImU32 live_color = IM_COL32(80, 220, 120, 255);
	const ImU32 text_color = ImGui::GetColorU32(ImGuiCol_Text);

	if (two_dimension)
	{
		//	枠と 0 の軸
		draw_list->AddRect(plot_min, plot_max, IM_COL32(60, 60, 70, 255));
		if (view_min.x < 0.0f && view_max.x > 0.0f)
			draw_list->AddLine(to_screen(0.0f, view_min.y), to_screen(0.0f, view_max.y), IM_COL32(70, 70, 85, 255));
		if (view_min.y < 0.0f && view_max.y > 0.0f)
			draw_list->AddLine(to_screen(view_min.x, 0.0f), to_screen(view_max.x, 0.0f), IM_COL32(70, 70, 85, 255));

		//	ポイント (影響度が大きいほど円が大きい)
		for (size_t index = 0; index < tree.points.size(); ++index)
		{
			const data::blend_point& point = tree.points[index];
			const ImVec2 marker = get_marker(point);
			const float weight = index < weights.size() ? weights[index] : 0.0f;
			if (weight > 0.0f)
				draw_list->AddCircleFilled(marker, 4.0f + weight * 18.0f, get_blend_point_color(index, 70));

			const bool highlight = static_cast<int>(index) == hovered_point || static_cast<int>(index) == blend_drag_point;
			const float size = highlight ? 6.0f : 4.5f;
			draw_list->AddQuadFilled(ImVec2(marker.x, marker.y - size), ImVec2(marker.x + size, marker.y), ImVec2(marker.x, marker.y + size), ImVec2(marker.x - size, marker.y), get_blend_point_color(index, 255));

			char label[160];
			sprintf_s(label, "%s %.2f", to_utf8(point.name).c_str(), weight);
			draw_list->AddText(ImVec2(marker.x + 8.0f, marker.y - line_height * 0.5f), text_color, label);
		}

		//	試す位置
		const ImVec2 preview = to_screen(blend_preview.x, blend_preview.y);
		draw_list->AddCircleFilled(preview, 5.0f, preview_color);
		draw_list->AddCircle(preview, 5.0f, IM_COL32(255, 255, 255, 200));
	}
	else
	{
		//	ポイントを値の順に並べて、隣のポイントまでの三角形で影響範囲を描く (両端は外側まで 1 のまま)
		std::vector<size_t> order(tree.points.size());
		for (size_t index = 0; index < order.size(); ++index)
			order[index] = index;
		std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return tree.points[a].position.x < tree.points[b].position.x; });

		for (size_t rank = 0; rank < order.size(); ++rank)
		{
			const size_t index = order[rank];
			const float x = tree.points[index].position.x;
			const float weight = index < weights.size() ? weights[index] : 0.0f;

			ImVec2 shape[5];
			int count = 0;
			if (rank == 0)
			{
				shape[count++] = to_screen(view_min.x, 0.0f);
				shape[count++] = to_screen(view_min.x, 1.0f);
			}
			else
			{
				shape[count++] = to_screen(tree.points[order[rank - 1]].position.x, 0.0f);
			}
			shape[count++] = to_screen(x, 1.0f);
			if (rank + 1 == order.size())
			{
				shape[count++] = to_screen(view_max.x, 1.0f);
				shape[count++] = to_screen(view_max.x, 0.0f);
			}
			else
			{
				shape[count++] = to_screen(tree.points[order[rank + 1]].position.x, 0.0f);
			}
			draw_list->AddConvexPolyFilled(shape, count, get_blend_point_color(index, 35 + static_cast<int>(weight * 90.0f)));
			draw_list->AddPolyline(shape, count, get_blend_point_color(index, 255), ImDrawFlags_None, 1.5f);
		}

		//	ポイントの印と名前 (重ならないように 2 段に分ける)
		for (size_t rank = 0; rank < order.size(); ++rank)
		{
			const size_t index = order[rank];
			const data::blend_point& point = tree.points[index];
			const ImVec2 marker = get_marker(point);
			const bool highlight = static_cast<int>(index) == hovered_point || static_cast<int>(index) == blend_drag_point;
			const float size = highlight ? 6.0f : 4.5f;
			draw_list->AddQuadFilled(ImVec2(marker.x, marker.y - size), ImVec2(marker.x + size, marker.y), ImVec2(marker.x, marker.y + size), ImVec2(marker.x - size, marker.y), get_blend_point_color(index, 255));

			char label[160];
			sprintf_s(label, "%s %.2f", to_utf8(point.name).c_str(), index < weights.size() ? weights[index] : 0.0f);
			const float text_width = ImGui::CalcTextSize(label).x;
			const float text_y = plot_max.y + 2.0f + line_height * static_cast<float>(rank % 2);
			draw_list->AddText(ImVec2(marker.x - text_width * 0.5f, text_y), get_blend_point_color(index, 255), label);
		}

		//	試す位置
		const ImVec2 top = to_screen(blend_preview.x, 1.0f);
		const ImVec2 bottom = to_screen(blend_preview.x, 0.0f);
		draw_list->AddLine(ImVec2(top.x, plot_min.y - 6.0f), bottom, preview_color, 2.0f);
		draw_list->AddTriangleFilled(ImVec2(bottom.x - 5.0f, bottom.y + 6.0f), ImVec2(bottom.x + 5.0f, bottom.y + 6.0f), bottom, preview_color);
	}

	//	実行中のインスタンスがあれば、その値の位置を緑で出す
	if (const animator::instance_ptr debug = debug_target.lock())
	{
		const state_graph::variable_container& variables = debug->get_variables();
		const float* live_x = tree.variable_x.empty() ? nullptr : variables.get<float>(core::generate_hash(tree.variable_x));
		const float* live_y = tree.variable_y.empty() ? nullptr : variables.get<float>(core::generate_hash(tree.variable_y));
		if (live_x && two_dimension)
		{
			const ImVec2 live = to_screen(*live_x, live_y ? *live_y : 0.0f);
			draw_list->AddCircle(live, 8.0f, live_color, 0, 2.0f);
		}
		else if (live_x)
		{
			const ImVec2 top = to_screen(*live_x, 1.0f);
			const ImVec2 bottom = to_screen(*live_x, 0.0f);
			draw_list->AddLine(ImVec2(top.x, plot_min.y - 6.0f), bottom, live_color, 2.0f);
		}
	}
	draw_list->PopClipRect();

	//	ポイントの位置を出す
	if (hovered_point >= 0 && !active)
	{
		const data::blend_point& point = tree.points[hovered_point];
		if (two_dimension)
			ImGui::SetTooltip("%s (%.2f, %.2f)", to_utf8(point.name).c_str(), point.position.x, point.position.y);
		else
			ImGui::SetTooltip("%s (%.2f)", to_utf8(point.name).c_str(), point.position.x);
	}

	if (two_dimension)
		ImGui::TextDisabled("preview (%.2f, %.2f)  drag: point = move / empty = preview", blend_preview.x, blend_preview.y);
	else
		ImGui::TextDisabled("preview %.2f  drag: point = move / empty = preview", blend_preview.x);
}

void animator_editor_window::imgui_render_machine_inspector(id machine_index)
{
	data& graph = editing.graph;
	if (machine_index >= graph.machines.size())
		return;

	data::machine& machine = graph.machines[machine_index];
	ImGui::SeparatorText("Sub-State Machine");
	if (ImGui::InputTextUtf8("name", machine.name))
		notify_changed();
	if (animator_graph_edit::count_child_name(graph, animator_graph_edit::find_parent_machine_of_machine(graph, machine_index), machine.name) > 1)
		ImGui::TextColored(error_color, "name is duplicated in this machine");
	if (select_child_target("default", machine_index, machine.default_target))
		notify_changed();
	if (ImGui::Button("open"))
	{
		machine_path.emplace_back(machine_index);
		selection = {};
		request_frame_all = true;
		return;
	}

	ImGui::SeparatorText("Notify");
	if (ImGui::InputTextUtf8("enter", machine.enter_notify))
		notify_changed();
	if (ImGui::InputTextUtf8("exit", machine.exit_notify))
		notify_changed();

	ImGui::SeparatorText("Transitions (after exit)");
	imgui_render_transition_list(animator_graph_edit::owner_kinds::exit, machine_index);
}

void animator_editor_window::imgui_render_entry_inspector(id machine_index)
{
	data& graph = editing.graph;
	if (machine_index >= graph.machines.size())
		return;

	ImGui::SeparatorText("Entry");
	if (select_child_target("default", machine_index, graph.machines[machine_index].default_target))
		notify_changed();

	ImGui::SeparatorText("Transitions");
	imgui_render_transition_list(animator_graph_edit::owner_kinds::entry, machine_index);
}

void animator_editor_window::imgui_render_any_state_inspector(id machine_index)
{
	ImGui::SeparatorText("Any State");
	ImGui::SeparatorText("Transitions");
	imgui_render_transition_list(animator_graph_edit::owner_kinds::any_state, machine_index);
}

void animator_editor_window::imgui_render_transition_list(animator_graph_edit::owner_kinds owner, id owner_index)
{
	data& graph = editing.graph;
	std::vector<data::transition>* transitions = animator_graph_edit::get_transition_list(graph, owner, owner_index);
	if (!transitions)
		return;
	if (transitions->empty())
	{
		ImGui::TextDisabled("no transitions");
		return;
	}

	//	遷移元のノード
	node_ref source;
	switch (owner)
	{
		case animator_graph_edit::owner_kinds::state:		source = { node_kinds::state, owner_index };		break;
		case animator_graph_edit::owner_kinds::entry:		source = { node_kinds::entry, owner_index };		break;
		case animator_graph_edit::owner_kinds::any_state:	source = { node_kinds::any_state, owner_index };	break;
		case animator_graph_edit::owner_kinds::exit:		source = { node_kinds::machine, owner_index };		break;
		default:																							break;
	}

	//	並び順が優先順位
	ImGui::TextDisabled("priority: top first");
	for (size_t index = 0; index < transitions->size(); ++index)
	{
		const data::transition& transition = (*transitions)[index];
		ImGui::PushID(static_cast<int>(index));

		const std::string label = "-> " + get_target_label(transition.target);
		if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowOverlap, ImVec2(ImGui::GetContentRegionAvail().x - 70.0f, 0.0f)))
			select_edge(source, resolve_target(get_current_machine(), transition.target), false);

		ImGui::SameLine();
		bool changed = false;
		ImGui::BeginDisabled(index == 0);
		if (ImGui::ArrowButton("up", ImGuiDir_Up))
		{
			std::swap((*transitions)[index], (*transitions)[index - 1]);
			changed = true;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(index + 1 >= transitions->size());
		if (!changed && ImGui::ArrowButton("down", ImGuiDir_Down))
		{
			std::swap((*transitions)[index], (*transitions)[index + 1]);
			changed = true;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (!changed && ImGui::SmallButton("x"))
		{
			transitions->erase(transitions->begin() + index);
			changed = true;
		}
		ImGui::PopID();

		if (changed)
		{
			notify_changed();
			break;
		}
	}
}

void animator_editor_window::imgui_render_edge_inspector(const view_edge& edge)
{
	data& graph = editing.graph;

	ImGui::SeparatorText("Transition");
	ImGui::Text("%s -> %s", get_node_label(edge.source).c_str(), get_node_label(edge.target).c_str());

	if (edge.is_default)
	{
		const id machine_index = get_current_machine();
		ImGui::TextDisabled("entry default transition");
		if (machine_index < graph.machines.size() && select_child_target("default", machine_index, graph.machines[machine_index].default_target))
			notify_changed();
		return;
	}

	for (size_t index = 0; index < edge.transitions.size(); ++index)
	{
		const transition_ref& ref = edge.transitions[index];
		data::transition* transition = animator_graph_edit::get_transition(graph, ref);
		if (!transition)
			continue;

		ImGui::PushID(static_cast<int>(index));
		const std::string header = "transition " + std::to_string(index) + " (priority " + std::to_string(ref.index) + ")";
		bool removed = false;
		if (ImGui::CollapsingHeader(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (edit_transition(*transition, ref.owner == animator_graph_edit::owner_kinds::any_state))
				notify_changed();

			if (ImGui::Button("delete transition"))
			{
				std::vector<data::transition>* transitions = animator_graph_edit::get_transition_list(graph, ref.owner, ref.owner_index);
				transitions->erase(transitions->begin() + ref.index);
				notify_changed();
				removed = true;
			}
		}
		ImGui::PopID();

		//	番号がずれるので、残りは次のフレームで描く
		if (removed)
			break;
	}
}

bool animator_editor_window::edit_transition(state_graph::data::transition& transition, bool any_state)
{
	bool changed = false;

	bool has_exit_time = transition.exit_time.has_value();
	if (ImGui::Checkbox("has exit time", &has_exit_time))
	{
		if (has_exit_time)
			transition.exit_time = state_graph::normalized_time{ 0.75f };
		else
			transition.exit_time.reset();
		changed = true;
	}
	if (transition.exit_time)
		changed |= ImGui::DragFloat("exit time", &transition.exit_time->value, 0.01f, 0.0f, 100.0f, "%.2f");
	changed |= ImGui::DragFloat("duration (sec)", &transition.duration.value, 0.01f, 0.0f, 10.0f, "%.2f");
	changed |= ImGui::DragFloat("offset", &transition.offset.value, 0.01f, 0.0f, 1.0f, "%.2f");
	if (any_state)
		changed |= ImGui::Checkbox("can transition to self", &transition.can_transition_to_self);

	ImGui::SeparatorText("Conditions");
	for (size_t index = 0; index < transition.conditions.size(); ++index)
	{
		ImGui::PushID(static_cast<int>(index));
		changed |= edit_condition(transition.conditions[index]);
		ImGui::SameLine();
		const bool remove = ImGui::SmallButton("x");
		ImGui::PopID();
		if (remove)
		{
			transition.conditions.erase(transition.conditions.begin() + index);
			changed = true;
			break;
		}
	}
	if (ImGui::Button("+ condition"))
	{
		data::condition& condition = transition.conditions.emplace_back();
		if (!editing.graph.variables.empty())
		{
			condition.variable = editing.graph.variables.front().name;
			animator_graph_edit::fit_condition(editing.graph, condition);
		}
		changed = true;
	}

	if (!transition.exit_time && transition.conditions.empty())
		ImGui::TextColored(warning_color, "no exit time and no conditions: transitions immediately");
	return changed;
}

bool animator_editor_window::edit_condition(state_graph::data::condition& condition)
{
	const data& graph = editing.graph;
	bool changed = animator_graph_edit::fit_condition(graph, condition);

	//	変数
	ImGui::SetNextItemWidth(120.0f);
	const std::string preview = condition.variable.empty() ? std::string("(none)") : to_utf8(condition.variable);
	if (ImGui::BeginCombo("##variable", preview.c_str()))
	{
		for (const state_graph::variable_definition& variable : graph.variables)
		{
			if (ImGui::Selectable(to_utf8(variable.name).c_str(), variable.name == condition.variable))
			{
				condition.variable = variable.name;
				condition.value = animator_graph_edit::make_default_value(variable.get_type());
				condition.mode = animator_graph_edit::default_condition_mode(variable.get_type());
				changed = true;
			}
		}
		ImGui::EndCombo();
	}

	const state_graph::variable_definition* variable = animator_graph_edit::find_variable(graph, condition.variable);
	if (!variable)
	{
		ImGui::SameLine();
		ImGui::TextColored(error_color, "missing");
		return changed;
	}

	//	比較方法と値 (変数の型ごと)
	ImGui::SameLine();
	switch (variable->get_type())
	{
		case state_graph::variable_types::int_value:
		{
			changed |= select_condition_mode(condition.mode,
				{ data::condition_modes::equal, data::condition_modes::not_equal, data::condition_modes::less,
				  data::condition_modes::less_equal, data::condition_modes::greater, data::condition_modes::greater_equal });
			ImGui::SameLine();
			ImGui::SetNextItemWidth(80.0f);
			changed |= ImGui::InputInt("##value", std::get_if<int>(&condition.value), 0);
			break;
		}
		case state_graph::variable_types::float_value:
		{
			changed |= select_condition_mode(condition.mode,
				{ data::condition_modes::greater, data::condition_modes::greater_equal, data::condition_modes::less, data::condition_modes::less_equal });
			ImGui::SameLine();
			ImGui::SetNextItemWidth(80.0f);
			changed |= ImGui::DragFloat("##value", std::get_if<float>(&condition.value), 0.01f, 0.0f, 0.0f, "%.2f");
			break;
		}
		case state_graph::variable_types::bool_value:
		{
			bool* value = std::get_if<bool>(&condition.value);
			int selected = *value ? 0 : 1;
			ImGui::SetNextItemWidth(80.0f);
			if (ImGui::Combo("##value", &selected, "true\0" "false\0"))
			{
				*value = selected == 0;
				condition.mode = data::condition_modes::equal;
				changed = true;
			}
			break;
		}
		case state_graph::variable_types::trigger_value:
		{
			ImGui::TextDisabled("trigger");
			break;
		}
		case state_graph::variable_types::string_value:
		{
			changed |= select_condition_mode(condition.mode, { data::condition_modes::equal, data::condition_modes::not_equal });
			ImGui::SameLine();
			ImGui::SetNextItemWidth(100.0f);
			changed |= ImGui::InputTextUtf8("##value", *std::get_if<std::string>(&condition.value));
			break;
		}
		default:
		{
			ImGui::TextDisabled("-");
			break;
		}
	}
	return changed;
}

bool animator_editor_window::select_clip(const char* label, std::string& clip)
{
	//	クリップの取得元が無ければ名前を直接入力する
	if (clip_names.empty())
		return ImGui::InputTextUtf8(label, clip);

	bool changed = false;
	const std::string preview = clip.empty() ? std::string("(none)") : to_utf8(clip);
	if (ImGui::BeginCombo(label, preview.c_str()))
	{
		if (ImGui::Selectable("(none)", clip.empty()))
		{
			clip.clear();
			changed = true;
		}
		for (const std::string& name : clip_names)
		{
			if (ImGui::Selectable(to_utf8(name).c_str(), name == clip))
			{
				clip = name;
				changed = true;
			}
		}
		ImGui::EndCombo();
	}
	return changed;
}

bool animator_editor_window::select_float_variable(const char* label, std::string& variable)
{
	bool changed = false;
	const std::string preview = variable.empty() ? std::string("(none)") : to_utf8(variable);
	if (ImGui::BeginCombo(label, preview.c_str()))
	{
		if (ImGui::Selectable("(none)", variable.empty()))
		{
			variable.clear();
			changed = true;
		}
		for (const state_graph::variable_definition& definition : editing.graph.variables)
		{
			if (definition.get_type() != state_graph::variable_types::float_value)
				continue;
			if (ImGui::Selectable(to_utf8(definition.name).c_str(), definition.name == variable))
			{
				variable = definition.name;
				changed = true;
			}
		}
		ImGui::EndCombo();
	}
	return changed;
}

bool animator_editor_window::select_child_target(const char* label, id machine_index, state_graph::data::transition_target& target)
{
	const data& graph = editing.graph;
	if (machine_index >= graph.machines.size())
		return false;

	bool changed = false;
	const std::string preview = get_target_label(target);
	if (ImGui::BeginCombo(label, preview.c_str()))
	{
		if (ImGui::Selectable("(none)", target.kind == data::target_kinds::none))
		{
			target = {};
			changed = true;
		}

		const data::machine& machine = graph.machines[machine_index];
		for (id state : machine.states)
		{
			if (state >= graph.states.size())
				continue;
			ImGui::PushID(static_cast<int>(state));
			const bool selected = target.kind == data::target_kinds::state && target.index == state;
			if (ImGui::Selectable(to_utf8(graph.states[state].name).c_str(), selected))
			{
				target.kind = data::target_kinds::state;
				target.index = state;
				changed = true;
			}
			ImGui::PopID();
		}
		for (id child : machine.machines)
		{
			if (child >= graph.machines.size())
				continue;
			ImGui::PushID(static_cast<int>(child) + 0x10000);
			const bool selected = target.kind == data::target_kinds::machine && target.index == child;
			const std::string name = to_utf8(graph.machines[child].name) + " (machine)";
			if (ImGui::Selectable(name.c_str(), selected))
			{
				target.kind = data::target_kinds::machine;
				target.index = child;
				changed = true;
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	return changed;
}

animator_editor_window::id animator_editor_window::get_root_machine() const
{
	const data& graph = editing.graph;
	return current_layer < graph.layers.size() ? graph.layers[current_layer].root_machine : invalid_id;
}

animator_editor_window::id animator_editor_window::get_current_machine() const
{
	return machine_path.empty() ? invalid_id : machine_path.back();
}

std::string animator_editor_window::get_target_label(const state_graph::data::transition_target& target) const
{
	const data& graph = editing.graph;
	switch (target.kind)
	{
		case data::target_kinds::state:
			return target.index < graph.states.size() ? to_utf8(graph.states[target.index].name) : std::string("(invalid state)");
		case data::target_kinds::machine:
			return target.index < graph.machines.size() ? to_utf8(graph.machines[target.index].name) + " (machine)" : std::string("(invalid machine)");
		case data::target_kinds::exit:
			return "Exit";
		default:
			return "(none)";
	}
}

std::string animator_editor_window::get_node_label(const node_ref& ref) const
{
	const data& graph = editing.graph;
	switch (ref.kind)
	{
		case node_kinds::state:		return ref.index < graph.states.size() ? to_utf8(graph.states[ref.index].name) : std::string("?");
		case node_kinds::machine:	return ref.index < graph.machines.size() ? to_utf8(graph.machines[ref.index].name) : std::string("?");
		case node_kinds::entry:		return "Entry";
		case node_kinds::any_state:	return "Any State";
		case node_kinds::exit:		return "Exit";
		case node_kinds::up:		return "(Up)";
		default:					return "";
	}
}
#endif	//	defined(USE_IMGUI)
