#include "SceneSystems/Editor/edit_model_system.h"
#include "Object/engine_context.h"

#include "Model/model_buffer_pool.h"
#include "Model/model_instance.h"
#include "Graphics/View/camera.h"
#include "Graphics/View/scene_view.h"

#include "Object/Graphics/light_object.h"
#include "Object/Graphics/light_probe_object.h"

#include "Object/Graphics/model_object.h"

#include "Graphics/Pipeline/custom_pipeline_state.h"

#if defined(USE_IMGUI)

#include "Editor/editor_camera.h"
#include "Core/charset.h"

namespace
{
	//	モデル
	constexpr const TCHAR* ModelFileDialogFilter =
		L"モデルファイル (*.emo, *.pmx, *.gltf, *.glb)\0*.emo;*.pmx;*.gltf;*.glb;\0\
		すべてのファイル (*.*)\0*.*\0";
}

bool edit_model_system::initialize_edit_core()
{
	//	エディターカメラ生成
	{
		editor_camera = std::make_shared<editor_camera_object>("エディターカメラ",
			system_units::convert_m_to_unit(math::vector3d(0.0, 1.0, 8.0)),
			math::rotatorf(0, math::constants<float>::pi, 0),
			0.25f);
		register_object(editor_camera);
	}

	//	エディターアイテム用コンテキスト生成
	{
		items_context = editor_items::generate_context();
		items_context->set_window_id(get_context().get_editor().get_window_id());
	}

	if (!initialize_vertex_color_edit())
		return false;

	if (!initialize_animation())
		return false;

	return true;
}

bool edit_model_system::uninitialize_edit_core()
{
	if (!uninitialize_vertex_color_edit())
		return false;

	if (!uninitialize_animation())
		return false;

	editor_camera.reset();

	return true;
}

void edit_model_system::update_edit_core(float elapsed_time)
{
	update_vertex_color_edit();

	update_animation();
}

bool edit_model_system::has_panel(panel_regions region) const
{
	switch (region)
	{
		case panel_regions::menu_bar:
		{
			return true;
		}
		case panel_regions::left:
		case panel_regions::right:
		{
			return edit_model != nullptr;
		}
		case panel_regions::bottom:
		{
			return has_editable_animation();
		}
	}
	return false;
}

void edit_model_system::imgui_render_panel(panel_regions region)
{
	switch (region)
	{
		case panel_regions::menu_bar:
		{
			imgui_render_menu_bar();
			break;
		}
		case panel_regions::left:
		{
			//	一覧をタブで切り替える
			if (ImGui::BeginTabBar("##model_left_tabs"))
			{
				//	メッシュごとに表示を切り替えたいとき用ウィンドウ
				if (ImGui::BeginTabItem("Node"))
				{
					imgui_render_node_list();
					ImGui::EndTabItem();
				}
				//	マテリアル編集系ウィンドウ
				if (ImGui::BeginTabItem("Material"))
				{
					imgui_render_material_list();
					ImGui::EndTabItem();
				}
				//	モーフィング編集系ウィンドウ
				if (ImGui::BeginTabItem("Morph"))
				{
					imgui_render_morph();
					ImGui::EndTabItem();
				}
				//	アニメーション編集系ウィンドウ
				if (ImGui::BeginTabItem("Animation"))
				{
					imgui_render_animation();
					ImGui::EndTabItem();
				}
				//	IK編集系ウィンドウ
				if (ImGui::BeginTabItem("IK"))
				{
					imgui_render_ik();
					ImGui::EndTabItem();
				}
				ImGui::EndTabBar();
			}
			break;
		}
		case panel_regions::right:
		{
			imgui_render_right_panel();
			break;
		}
		case panel_regions::bottom:
		{
			imgui_render_animation_timeline();
			break;
		}
	}
}

void edit_model_system::imgui_render_right_panel()
{
	//	View で開いたツールが無ければマテリアルの詳細のみ
	if (!is_edit_vertex_color && !is_open_lighting_window && !is_open_retarget_window)
	{
		focus_right_panel_tool = right_panel_tools::none;
		imgui_render_material_detail();
		return;
	}

	//	開いているツールをタブで切り替える(タブを閉じるとツールも閉じる)
	if (!ImGui::BeginTabBar("##model_right_tabs"))
		return;

	auto make_tab_flags = [this](right_panel_tools tool)
	{
		return (focus_right_panel_tool == tool) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
	};

	//	ツールを開いていてもマテリアルを編集できる様に、マテリアルの詳細は常にタブで出す(閉じられない)
	if (ImGui::BeginTabItem("Material", nullptr, make_tab_flags(right_panel_tools::material)))
	{
		imgui_render_material_detail();
		ImGui::EndTabItem();
	}

	//	頂点カラー編集系ウィンドウ
	if (is_edit_vertex_color)
	{
		bool is_open = true;
		if (ImGui::BeginTabItem("Vertex Color", &is_open, make_tab_flags(right_panel_tools::vertex_color)))
		{
			imgui_render_vertex_color_edit();
			ImGui::EndTabItem();
		}
		if (!is_open)
		{
			is_edit_vertex_color = false;
			if (vertex_color_edit_model)
				vertex_color_edit_model->set_active(is_edit_vertex_color);
		}
	}

	//	ライティング・露出の確認用ウィンドウ
	if (is_open_lighting_window)
	{
		if (ImGui::BeginTabItem("Lighting", &is_open_lighting_window, make_tab_flags(right_panel_tools::lighting)))
		{
			imgui_render_lighting();
			ImGui::EndTabItem();
		}
	}

	//	リターゲット編集ウィンドウ
	if (is_open_retarget_window)
	{
		if (ImGui::BeginTabItem("Retarget", &is_open_retarget_window, make_tab_flags(right_panel_tools::retarget)))
		{
			imgui_retarget_window();
			ImGui::EndTabItem();
		}
	}

	focus_right_panel_tool = right_panel_tools::none;
	ImGui::EndTabBar();
}

void edit_model_system::imgui_render_lighting()
{
	//	平行光源(向き・強度・色温度・影)
	if (directional_light && ImGui::CollapsingHeader("Directional Light", ImGuiTreeNodeFlags_DefaultOpen))
		directional_light->imgui_render_inspector();

	//	スカイライト(強度・IBL)
	if (sky_light && ImGui::CollapsingHeader("Sky Light"))
		sky_light->imgui_render_inspector();

	//	ポストプロセスボリューム(露出)はシーンファイル側に置いてあるので検索する
	auto volumes = get_context().get_objects().search_objects<post_process_volume_object>();
	if (!volumes.empty() && ImGui::CollapsingHeader("Post Process Volume", ImGuiTreeNodeFlags_DefaultOpen))
	{
		for (auto& volume : volumes)
			volume->imgui_render_inspector();
	}
}

void edit_model_system::imgui_render_node_list()
{
	if (!edit_model)
		return;

	auto& nodes = edit_model->get_model_instance()->get_nodes();
	const size_t node_count = nodes.size();

	//	階層表示用の子ノード一覧と、ノードごとのメッシュ・ボーン情報を作る
	node_list_view view;
	view.children.resize(node_count);
	view.mesh_data_indices.assign(node_count, model_resource::invalid_id);
	view.is_bone.assign(node_count, false);
	std::vector<size_t> root_indices;
	for (size_t index = 0; index < node_count; ++index)
	{
		const size_t parent_index = nodes[index].parent_index;
		if (parent_index < node_count)
			view.children[parent_index].emplace_back(index);
		else
			root_indices.emplace_back(index);
	}
	for (size_t index = 0; index < edit_model_meshes.size(); ++index)
	{
		const size_t node_index = edit_model_meshes[index].node_index;
		if (node_index < node_count && view.mesh_data_indices[node_index] == model_resource::invalid_id)
			view.mesh_data_indices[node_index] = index;
	}
	size_t bone_count = 0;
	for (auto& mesh : edit_model->get_model_instance()->get_meshes())
	{
		for (auto& bone : mesh.mesh->bones)
		{
			if (bone.node_index >= node_count || view.is_bone[bone.node_index])
				continue;
			view.is_bone[bone.node_index] = true;
			++bone_count;
		}
	}

	//	操作系
	ImGui::Text("Node : %zu  Mesh : %zu  Bone : %zu", node_count, edit_model_meshes.size(), bone_count);
	ImGui::InputTextUtf8("Filter", node_filter);
	if (ImGui::Button("Expand All"))
		view.open_request = 1;
	ImGui::SameLine();
	if (ImGui::Button("Collapse All"))
		view.open_request = -1;
	ImGui::Separator();

	//	選択中のノードがあれば下に詳細を出すので、その分の高さを空ける
	const bool has_selected = selected_node_index < node_count;
	const float detail_height = has_selected ? ImGui::GetTextLineHeightWithSpacing() * 11.0f : 0.0f;
	if (ImGui::BeginChild("##node_list", ImVec2(0.0f, -detail_height), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar))
	{
		if (node_filter.empty())
		{
			//	階層表示
			for (const size_t root_index : root_indices)
				imgui_render_node_tree(view, root_index);
		}
		else
		{
			//	絞り込み中は該当ノードだけを一覧で表示する
			for (size_t index = 0; index < node_count; ++index)
			{
				if (nodes[index].name.find(node_filter) == std::string::npos)
					continue;

				ImGui::PushID(static_cast<int>(index));
				imgui_render_node_mesh_checkbox(view, index);
				if (ImGui::Selectable(core::convert_utf8(nodes[index].name).c_str(), selected_node_index == index, ImGuiSelectableFlags_None, ImVec2(0.0f, 0.0f)))
					selected_node_index = index;
				imgui_render_node_tags(view, index);
				ImGui::PopID();
			}
		}
	}
	ImGui::EndChild();

	if (has_selected)
		imgui_render_node_detail(view);
}

void edit_model_system::imgui_render_node_tree(const node_list_view& view, size_t node_index)
{
	auto& node = edit_model->get_model_instance()->get_nodes()[node_index];
	auto& children = view.children[node_index];

	ImGui::PushID(static_cast<int>(node_index));
	imgui_render_node_mesh_checkbox(view, node_index);

	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
	if (children.empty())
		flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
	if (selected_node_index == node_index)
		flags |= ImGuiTreeNodeFlags_Selected;
	if (view.open_request != 0 && !children.empty())
		ImGui::SetNextItemOpen(view.open_request > 0);

	const bool is_open = ImGui::TreeNodeEx("##node", flags, "%s", core::convert_utf8(node.name).c_str());
	if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
		selected_node_index = node_index;
	imgui_render_node_tags(view, node_index);

	if (is_open && !children.empty())
	{
		for (const size_t child_index : children)
			imgui_render_node_tree(view, child_index);
		ImGui::TreePop();
	}
	ImGui::PopID();
}

void edit_model_system::imgui_render_node_mesh_checkbox(const node_list_view& view, size_t node_index)
{
	//	メッシュノードは表示切り替えのチェックボックスを先頭に置く
	const size_t mesh_data_index = view.mesh_data_indices[node_index];
	if (mesh_data_index == model_resource::invalid_id)
		return;

	auto& mesh = edit_model_meshes[mesh_data_index];
	if (ImGui::Checkbox("##visible", &mesh.visible))
	{
		for (auto& md : mesh.meshes)
		{
			md->visible = mesh.visible;
		}
	}
	ImGui::SameLine();
}

void edit_model_system::imgui_render_node_tags(const node_list_view& view, size_t node_index)
{
	//	ノードの種類を名前の後ろに出す
	if (view.mesh_data_indices[node_index] != model_resource::invalid_id)
	{
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(0.4f, 0.8f, 1.0f, 1.0f), "[Mesh]");
	}
	if (view.is_bone[node_index])
	{
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.4f, 1.0f), "[Bone]");
	}
}

void edit_model_system::imgui_render_node_detail(const node_list_view& view)
{
	auto& nodes = edit_model->get_model_instance()->get_nodes();
	auto& resource_nodes = edit_model->get_model_instance()->get_resource()->get_nodes();
	auto& node = nodes[selected_node_index];
	auto& resource_node = resource_nodes[selected_node_index];

	ImGui::Separator();
	ImGui::Text("Index : %zu", selected_node_index);
	ImGui::Text("Name : %s", core::convert_utf8(node.name).c_str());
	if (node.parent_index < nodes.size())
		ImGui::Text("Parent : %s (%zu)", core::convert_utf8(nodes[node.parent_index].name).c_str(), node.parent_index);
	else
		ImGui::TextUnformatted("Parent : (none)");
	ImGui::Text("Children : %zu", view.children[selected_node_index].size());

	//	メッシュノードならメッシュ数とモーフ数
	const size_t mesh_data_index = view.mesh_data_indices[selected_node_index];
	if (mesh_data_index != model_resource::invalid_id)
	{
		auto& mesh = edit_model_meshes[mesh_data_index];
		ImGui::Text("Mesh : %zu  Morph : %zu", mesh.meshes.size(), mesh.morphs.size());
	}
	else
	{
		ImGui::TextUnformatted("Mesh : -");
	}
	ImGui::Text("Skin Bone : %s", view.is_bone[selected_node_index] ? "Yes" : "No");

	//	初期姿勢(ローカル)と、現在のグローバル位置
	ImGui::Text("Translation : %.3f, %.3f, %.3f", resource_node.translation.x, resource_node.translation.y, resource_node.translation.z);
	ImGui::Text("Rotation : %.3f, %.3f, %.3f, %.3f", resource_node.rotation.x, resource_node.rotation.y, resource_node.rotation.z, resource_node.rotation.w);
	ImGui::Text("Scale : %.3f, %.3f, %.3f", resource_node.scale.x, resource_node.scale.y, resource_node.scale.z);
	ImGui::Text("Global Position : %.3f, %.3f, %.3f", node.global_transform._41, node.global_transform._42, node.global_transform._43);
}

void edit_model_system::imgui_render_morph()
{
	if (!edit_model)
		return;

	int edeit_id = 0x0FF1F38F;
	auto& morphs = edit_model->get_model_instance()->get_resource()->get_morphes_for_editor();

	//	リスト調整
	bool edit = false;
	int morph_list_size = static_cast<int>(morphs.size());
	ImGui::DragInt("List Size", &morph_list_size, 1);
	if (morph_list_size != morphs.size())
	{
		morphs.resize(morph_list_size);
		morphs.shrink_to_fit();
		edit = true;
	}
	ImGui::Separator();

	//	モーフ名リスト生成
	std::vector<std::string> mesh_names;
	for (auto& mesh : edit_model_meshes)
	{
		if (mesh.morphs.empty())
			continue;

		auto& node = edit_model->get_model_instance()->get_nodes()[mesh.node_index];
		for (auto& m : mesh.meshes)
		{
			for (auto& morph : m->mesh->morph_indices)
			{
				auto it = std::find_if(mesh_names.begin(),
									   mesh_names.end(),
									   [&](std::string& a){ return a == morph.first; });
				if (it != mesh_names.end())
					continue;

				mesh_names.emplace_back(morph.first);
			}
		}
	}

	for (auto& morph : morphs)
	{
		ImGui::PushID(edeit_id++);
		//if (ImGui::TreeNode(morph.name.c_str()))
		{
			ImGui::InputText("Name", morph.name);
			{
				auto& morphes = edit_model->get_model_instance()->get_morphes();
				auto it = std::find_if(morphes.begin(), morphes.end(),
					[&](model_instance::morph& m){ return m.morph->name == morph.name; });
				if (it != morphes.end())
				{
					ImGui::SliderFloat("weight", &it->weight, 0, 1);
				}
				else
				{
					ImGui::BeginDisabled();
					static float a = 0;
					ImGui::SliderFloat("weight", &a, 0, 1);
					ImGui::EndDisabled();
				}
			}

			//	リスト調整
			int list_size = static_cast<int>(morph.parts.size());
			ImGui::DragInt("List Size", &list_size, 1);
			if (list_size != morph.parts.size())
			{
				morph.parts.resize(list_size);
				morph.parts.shrink_to_fit();
				edit = true;
			}

			for (auto& morph_mesh : morph.parts)
			{
				ImGui::PushID(edeit_id++);
				ImGui::Separator();
				if (ImGui::Combo("Select Morph Mesh", morph_mesh.mesh_name, mesh_names))
					edit = true;
				ImGui::PopID();
			}
			ImGui::Separator();
		}
		ImGui::PopID();
	}

	if (edit)
	{
		auto& morphes = edit_model->get_model_instance()->get_morphes();
		morphes.clear();
		for (UINT index = 0; index < static_cast<UINT>(edit_model->get_model_instance()->get_resource()->get_morphes().size()); ++index)
		{
			auto& morph = morphes.emplace_back();
			morph.morph = &edit_model->get_model_instance()->get_resource()->get_morphes()[index];
			morph.weight = 0;
		}
	}
}

void edit_model_system::imgui_render_material_list()
{
	auto& materials = edit_model->get_model_instance()->get_resource_for_editor()->get_materials_for_editor();
	for (std::size_t index = 0; index < materials.size(); ++index)
	{
		ImGui::PushID(static_cast<int>(index));
		if (ImGui::Selectable(core::convert_utf8(materials[index]->get_name()).data(), selected_material_index == index))
		{
			selected_material_index = index;
			//	右パネルでツールを開いていてもマテリアルの詳細を出す
			focus_right_panel_tool = right_panel_tools::material;
		}
		ImGui::PopID();
	}
}

void edit_model_system::imgui_render_material_detail()
{
	auto& model_instance = *edit_model->get_model_instance();
	auto& materials = model_instance.get_resource_for_editor()->get_materials_for_editor();
	if (selected_material_index >= materials.size())
		return;

	const std::size_t index = selected_material_index;
	auto& material = materials[index];

	//	編集する UI を描く前に、編集する複製を追跡する物にする(前と違う複製なら変更前を取り直す)
	change_tracker.set_target("Edit Material " + core::convert_utf8(material->get_name()), editor_change_tracker::make_material_target(get_working_material(material)));

	ImGui::PushID(static_cast<int>(index));
	ImGui::TextUnformatted(core::convert_utf8(material->get_name()).data());
	ImGui::Separator();
	//	別のマテリアルリソースに差し替えたら、表示中のインスタンスも差し替える
	const material_resource_ptr before_material = material;
	if (editor_items::edit_material_slot(items_context, material, material_resource::domains::surface) &&
		index < model_instance.get_materials().size())
	{
		model_instance.get_materials()[index].set_resource(get_working_material(material));

		//	差し替えを履歴に積む
		const material_resource_ptr after_material = material;
		if (before_material != after_material)
		{
			history.push("Replace Material " + core::convert_utf8(after_material ? after_material->get_name() : std::string_view("(none)")),
				[this, index, before_material]() { return set_material_slot(index, before_material); },
				[this, index, after_material]() { return set_material_slot(index, after_material); });
		}
	}
	//	編集するのは複製
	if (auto working = get_working_material(material))
	{
		if (editor_items::edit_material(items_context, *working))
			change_tracker.notify_changed();
	}
	ImGui::PopID();
}

bool edit_model_system::set_material_slot(std::size_t index, const material_resource_ptr& material)
{
	if (!edit_model)
		return false;
	auto& model_instance = *edit_model->get_model_instance();
	auto& materials = model_instance.get_resource_for_editor()->get_materials_for_editor();
	if (index >= materials.size())
		return false;

	materials[index] = material;
	if (index < model_instance.get_materials().size())
		model_instance.get_materials()[index].set_resource(get_working_material(material));
	return true;
}

void edit_model_system::imgui_render()
{
	//	この窓の描画が全部終わった後なので、操作が終わっていて変更があれば履歴に積む
	change_tracker.end(history);
}

void edit_model_system::undo()
{
	if (!history.can_undo())
		return;
	history.undo();

	//	戻した中身を次の変更の変更前にする
	change_tracker.resync();
}

void edit_model_system::redo()
{
	if (!history.can_redo())
		return;
	history.redo();
	change_tracker.resync();
}

void edit_model_system::imgui_render_menu_bar()
{
	const bool has_model = edit_model != nullptr;

	//	Ctrl+Z / Ctrl+Y はこの窓がフォーカスしている時だけ受ける
	switch (editor_edit_tracker::check_shortcuts(ImGuiInputFlags_RouteFocused))
	{
		case editor_edit_tracker::shortcuts::undo:
		{
			undo();
			break;
		}
		case editor_edit_tracker::shortcuts::redo:
		{
			redo();
			break;
		}
		default:
		{
			break;
		}
	}

	if (ImGui::BeginMenu("File"))
	{
		//	モデル保存
		if (ImGui::MenuItem("Save", nullptr, false, has_model))
			save_model();
		ImGui::EndMenu();
	}

	//	元に戻す・やり直す(対象はマテリアルの差し替えと編集)
	if (ImGui::BeginMenu("Edit"))
	{
		const std::string undo_label = history.can_undo() ? "Undo (" + std::string(history.get_undo_label()) + ")###model_undo" : std::string("Undo###model_undo");
		if (ImGui::MenuItem(undo_label.c_str(), "Ctrl+Z", false, history.can_undo()))
			undo();
		const std::string redo_label = history.can_redo() ? "Redo (" + std::string(history.get_redo_label()) + ")###model_redo" : std::string("Redo###model_redo");
		if (ImGui::MenuItem(redo_label.c_str(), "Ctrl+Y", false, history.can_redo()))
			redo();
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Mesh", has_model))
	{
		//	LOD 生成
		if (ImGui::BeginMenu("LOD"))
		{
			ImGui::SliderInt("lod_level", &generate_lod_level, 1, 8);
			if (ImGui::MenuItem("Generate LOD"))
				generate_lod();
			if (ImGui::MenuItem("Discard LOD"))
				discard_lod();
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Shadow Mesh"))
		{
			if (ImGui::MenuItem("Generate Shadow Mesh"))
				generate_shadow_mesh_asset();
			if (ImGui::MenuItem("Discard Shadow Mesh"))
				discard_shadow_mesh();
			ImGui::EndMenu();
		}

		ImGui::Separator();
		if (ImGui::MenuItem("Optimize Mesh"))
			optimize_mesh_asset();
		if (ImGui::MenuItem("Generate Meshlets"))
			generate_meshlet_asset();
		//	全頂点が白の頂点カラーを削除
		if (ImGui::MenuItem("Strip White Vertex Color"))
			strip_white_vertex_color_asset();

		ImGui::Separator();
		//	スキンなしメッシュの空間グリッド結合
		if (ImGui::BeginMenu("Combine Meshes"))
		{
			ImGui::DragInt3("grid_divisions", &combine_grid_divisions.x, 0.1f, 1, 256);
			combine_grid_divisions.x = std::max(1, combine_grid_divisions.x);
			combine_grid_divisions.y = std::max(1, combine_grid_divisions.y);
			combine_grid_divisions.z = std::max(1, combine_grid_divisions.z);
			if (ImGui::MenuItem("Combine Meshes"))
				combine_meshes();
			if (ImGui::MenuItem("Clear Combine", nullptr, false, has_combine_backup))
				clear_combined_meshes();
			ImGui::EndMenu();
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Generate", has_model))
	{
		//	当たり判定メッシュ生成
		if (ImGui::BeginMenu("Bounding Mesh"))
		{
			ImGui::Checkbox("cull_reverse_flag", &bounding_mesh_option.reverse_flag);
			ImGui::Checkbox("use_lod", &bounding_mesh_option.use_lod);
			if (bounding_mesh_option.use_lod)
			{
				int lod_max = edit_model->get_model_instance()->get_lod_max();
				ImGui::BeginDisabled(lod_max <= 0);
				ImGui::SliderInt("bm_lod_level", &bounding_mesh_option.lod_level, 0, lod_max > 0 ? lod_max - 1 : 0);
				ImGui::EndDisabled();
			}
			ImGui::DragInt3("bm_combine_grid_divisions", &bounding_mesh_option.combine_grid_divisions.x, 0.1f, 1, 64);
			if (ImGui::MenuItem("Generate Bounding Mesh"))
				generate_bounding_mesh_asset();
			ImGui::EndMenu();
		}

		//	cubic SDF生成
		if (ImGui::BeginMenu("Cubic SDF"))
		{
			ImGui::SliderInt("sdf_resolution", &cubic_sdf_option.resolution, 4, 128);
			ImGui::SliderFloat("sdf_bounds_padding_rate", &cubic_sdf_option.bounds_padding_rate, 0.0f, 1.0f);
			if (ImGui::MenuItem("Generate Cubic SDF"))
				generate_cubic_sdf_asset();
			ImGui::EndMenu();
		}

		//	テクスチャの最大解像度制限
		if (ImGui::BeginMenu("Texture Resolution"))
		{
			ImGui::DragInt("texture_max_resolution", &texture_max_resolution, 16.0f, 4, 16384);
			if (ImGui::MenuItem("Limit Texture Resolution"))
				limit_texture_resolution_asset();
			ImGui::EndMenu();
		}
		ImGui::EndMenu();
	}

	//	表示設定の「View」に追加する
	if (ImGui::BeginMenu("View"))
	{
		int lod_max = has_model ? edit_model->get_model_instance()->get_lod_max() : 0;
		ImGui::BeginDisabled(lod_max <= 0);
		int lod_index = has_model ? edit_model->get_model_instance()->get_lod_index() : 0;
		if (ImGui::SliderInt("preview_lod", &lod_index, 0, lod_max) && has_model)
		{
			edit_model->get_model_instance()->set_lod_index(lod_index);
		}
		ImGui::EndDisabled();

		if (ImGui::MenuItem("Edit Vertex Color Mode", nullptr, is_edit_vertex_color, has_model))
		{
			is_edit_vertex_color = !is_edit_vertex_color;
			if (vertex_color_edit_model)
				vertex_color_edit_model->set_active(is_edit_vertex_color);
			if (is_edit_vertex_color)
				focus_right_panel_tool = right_panel_tools::vertex_color;
		}

		//	ライト調整ウィンドウの表示
		if (ImGui::MenuItem("Lighting Window", nullptr, &is_open_lighting_window, has_model) && is_open_lighting_window)
			focus_right_panel_tool = right_panel_tools::lighting;

		//	リターゲット編集ウィンドウの表示
		if (ImGui::MenuItem("Retarget Window", nullptr, &is_open_retarget_window, has_model) && is_open_retarget_window)
			focus_right_panel_tool = right_panel_tools::retarget;

		//	@tool	モデルのカリング(フラスタム/オクルージョン/メッシュレット)のON/OFF
		bool is_culling = has_model && edit_model->get_model_instance()->is_flag(model_instance::flags::culling);
		if (ImGui::MenuItem("Culling", nullptr, &is_culling, has_model))
		{
			edit_model->get_model_instance()->set_flag(model_instance::flags::culling, is_culling);
			if (vertex_color_edit_model)
				vertex_color_edit_model->get_model_instance()->set_flag(model_instance::flags::culling, is_culling);
		}
		ImGui::Separator();
		ImGui::EndMenu();
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////
//	頂点カラー編集系
bool edit_model_system::initialize_vertex_color_edit()
{
	//	頂点表示マテリアル
	if (pipeline_state_manager* instance = pipeline_state_manager::instance())
	{
		auto mat = std::make_shared<material_resource>();
		mat->set_domain(material_resource::domains::surface);
		mat->set_blend_mode(material_resource::blend_modes::translucent);
		mat->set_alpha_clip_threshold(-1.0f);
		mat->set_shading_model(material_resource::shading_models::unlit);
		mat->set_flag(material_resource::flags::wire, true);

		mat->set_shader_path("Assets/GameShader/edit_model_color.hlsl");
		mat->set_float("line_factor", 0.001f);
		mat->set_float3("line_color", { 0, 1, 0 });
		vertex_color_edit_material = mat;
	}

	//	マウス購読
	{
		core::signals::broadcaster& broadcaster = get_broadcaster();
		left_click_connections += broadcaster.subscribe(editor_camera_object::left_click_down_topic,
			[this](const editor_camera_object::mouse_position_data& data) { on_mouse_left_down_and_hold(data); });
		left_click_connections += broadcaster.subscribe(editor_camera_object::left_click_hold_topic,
			[this](const editor_camera_object::mouse_position_data& data) { on_mouse_left_down_and_hold(data); });
		left_click_connections += broadcaster.subscribe(editor_camera_object::left_click_release_topic,
			[this](const editor_camera_object::mouse_position_data&) { on_mouse_left_release(); });
	}
	return true;
}

bool edit_model_system::uninitialize_vertex_color_edit()
{
	//	左クリック登録解除
	left_click_connections.disconnect_all();
	return true;
}

void edit_model_system::update_vertex_color_edit()
{
	//	頂点編集時の座標表示
	if (brush_data.on)
	{
		QUEUE_DEBUG_PRIMITIVE_SPHERE(get_context(), brush_data.position, brush_data.radius, math::float4(1, 1, 1, 1), true);
	}
}

void edit_model_system::imgui_render_vertex_color_edit()
{
	if (ImGui::Button("Edit Vertex Color Mode"))
	{
		is_edit_vertex_color = !is_edit_vertex_color;
		if (vertex_color_edit_model)
			vertex_color_edit_model->set_active(is_edit_vertex_color);
	}
	ImGui::SliderFloat("radius", &brush_data.radius, 0.01f, 10.0f);
	ImGui::PushID("## vertex edit colors");
	ImGui::Checkbox("shading threshold offset", reinterpret_cast<bool*>(&brush_data.color_flags.x));
	ImGui::Checkbox("outline depth expansion factor", reinterpret_cast<bool*>(&brush_data.color_flags.y));
	ImGui::Checkbox("outline depth offet", reinterpret_cast<bool*>(&brush_data.color_flags.z));
	ImGui::Checkbox("outline scale factor", reinterpret_cast<bool*>(&brush_data.color_flags.w));
	ImGui::PopID();

	ImGui::SliderFloat("shading threshold offset", &brush_data.color.x, 0.0f, 1.0f);
	ImGui::SliderFloat("outline depth expansion factor", &brush_data.color.y, 0.0f, 1.0f);
	ImGui::SliderFloat("outline depth offet", &brush_data.color.z, 0.0f, 1.0f);
	ImGui::SliderFloat("outline scale factor", &brush_data.color.w, 0.0f, 1.0f);
}

void edit_model_system::on_mouse_left_down_and_hold(const editor_camera_object::mouse_position_data& data)
{
	if (!edit_model || !is_edit_vertex_color)
		return;

	if (!editor_camera)
		return;

	//	表示しているエディターカメラの視点からレイを作る
	const view_parameters& parameters = editor_camera->get_camera()->get_parameters();
	const scene_view picking_view = scene_view::from_parameters(parameters, math::vector3d::zero());
	const math::matrixf view(picking_view.get_view_matrix());
	const math::matrixf projection(picking_view.get_projection_matrix());
	const math::matrixf viewport = math::matrixf::viewport(0, data.viewport_size.x, 0, data.viewport_size.y, 0, 1);

	const math::float3 start_position = math::vector3f::calc_screen_to_world(data.position.x, data.position.y, 0, view, projection, viewport).to_float3();
	const math::float3 end_position = math::vector3f::calc_screen_to_world(data.position.x, data.position.y, 1, view, projection, viewport).to_float3();

	//	ヒット位置算出
	float vertex_hit_length = FLT_MAX;
	for (auto& instance_mesh : edit_model->get_model_instance()->get_meshes())
	{
		if (!instance_mesh.mesh || !instance_mesh.visible)
			continue;

		auto& mesh = *instance_mesh.mesh;
		auto positions = mesh.vertex_buffer_views.find(semantic("POSITION", 0));
		auto& indiceds = mesh.index_buffer_view;
		if (positions == mesh.vertex_buffer_views.end() || indiceds.count() == 0)
			continue;

		collision::triangles triangles = {};
		triangles.positions = reinterpret_cast<const math::float3*>(positions->second.row_data.data());
		triangles.indices = reinterpret_cast<const UINT*>(indiceds.row_data.data());
		triangles.index_start = indiceds.offset();
		triangles.index_count = indiceds.count();
		triangles.reverse_index = false;
		triangles.indices_stride_16 = indiceds.stride_in_bytes == 2;
		collision::intersect_data result;
		if (collision::ray_cast(start_position, end_position, triangles, &result))
		{
			if (result[0].length < vertex_hit_length)
			{
				brush_data.position = math::float3(result[0].point);
				vertex_hit_length = static_cast<float>(result[0].length);
			}
		}
	}

	//	ヒット位置周辺の頂点色を修正
	if (vertex_hit_length < FLT_MAX)
	{
		brush_data.on = true;
		for (auto& instance_mesh : edit_model->get_model_instance()->get_meshes())
		{
			if (!instance_mesh.mesh || !instance_mesh.visible)
				continue;

			auto& mesh = *const_cast<model_resource::mesh*>(instance_mesh.mesh);
			auto position_view = mesh.vertex_buffer_views.find(semantic("POSITION", 0));
			auto color_view = mesh.vertex_buffer_views.find(semantic("COLOR", 0));
			if (position_view == mesh.vertex_buffer_views.end() || color_view == mesh.vertex_buffer_views.end())
				continue;

			auto& position_buffer = position_view->second;
			auto& color_buffer = color_view->second;
			//	float4 以外の頂点色は書き換えられないので除外
			if (color_buffer.format != DXGI_FORMAT_R32G32B32A32_FLOAT || color_buffer.stride_in_bytes != sizeof(math::float4))
				continue;

			bool is_change = false;
			auto positions = reinterpret_cast<math::float3*>(position_buffer.row_data.data());
			auto colors = reinterpret_cast<math::float4*>(color_buffer.row_data.data());
			const size_t vertex_count = (std::min)(position_buffer.count(), color_buffer.count());
			for (size_t index = 0; index < vertex_count; ++index)
			{
				auto p = positions + index;
				math::float3 d;
				d.x = p->x - brush_data.position.x;
				d.y = p->y - brush_data.position.y;
				d.z = p->z - brush_data.position.z;
				if (d.x * d.x + d.y * d.y + d.z * d.z < brush_data.radius * brush_data.radius)
				{
					colors[index].x = math::lerp(colors[index].x, brush_data.color.x, static_cast<float>(brush_data.color_flags.x));
					colors[index].y = math::lerp(colors[index].y, brush_data.color.y, static_cast<float>(brush_data.color_flags.y));
					colors[index].z = math::lerp(colors[index].z, brush_data.color.z, static_cast<float>(brush_data.color_flags.z));
					colors[index].w = math::lerp(colors[index].w, brush_data.color.w, static_cast<float>(brush_data.color_flags.w));
					is_change = true;
				}
			}

			//	更新
			if (is_change && model_buffer_pool_manager::find_vertex_element(color_view->first) != common_pipeline_states::vertex_elements::max)
			{
				ID3D11Buffer* pool_buffer = model_buffer_pool_manager::instance()->get_vertex_buffer(color_view->first);
				render_data::instance()->get_upload_list().update_buffer(pool_buffer,
					static_cast<UINT>(color_buffer.offset_in_bytes), colors, static_cast<UINT>(color_buffer.size_in_bytes));
			}
		}
	}
}

void edit_model_system::on_mouse_left_release()
{
	brush_data.on = false;
}

void edit_model_system::on_model_release()
{
	selected_bones.clear();
	model_bone_names.clear();
	edit_model_meshes.clear();
	selected_node_index = model_resource::invalid_id;
	if (vertex_color_edit_model)
	{
		vertex_color_edit_model->set_active(false);
		get_context().get_objects().unregister_object(vertex_color_edit_model);
		vertex_color_edit_model = nullptr;
	}

	if (edit_model)
	{
		edit_model->set_active(false);
		get_context().get_objects().unregister_object(edit_model);
		edit_model = nullptr;
	}
}

void edit_model_system::on_model_setup()
{
	if (!edit_model)
		return;

	edit_model->set_active(true);
	get_context().get_objects().register_object(edit_model);

	//	表示するモデルには編集用の複製マテリアルを当てる
	{
		auto instance = edit_model->get_model_instance();
		const auto& resource_materials = instance->get_resource()->get_materials();
		auto& slots = instance->get_materials();
		for (size_t index = 0; index < slots.size() && index < resource_materials.size(); ++index)
			slots[index].set_resource(get_working_material(resource_materials[index]));
	}

	//	モデルのファイルパスを取得
	std::string file_path = std::string(edit_model->get_model_instance()->get_resource()->get_file_path());

	//	ボーン名前リストを生成
	{
		model_bone_names.emplace_back("[BLANK]");
		auto& node_list = edit_model->get_model_instance()->get_nodes();
		auto& mesh_list = edit_model->get_model_instance()->get_meshes();
		for (auto& mesh : mesh_list)
		{
			for (auto& bone : mesh.mesh->bones)
			{
				auto& node_name = node_list[bone.node_index].name;
				auto it = std::find_if(model_bone_names.begin(), model_bone_names.end(),
					[node_name](const std::string& r) {return node_name == r; });
				if (it == model_bone_names.end())
				{
					model_bone_names.emplace_back(node_name.data());
				}
			}
		}
	}

	//	ポイントモデルを生成表示
	{
		vertex_color_edit_model = std::make_shared<model_object>("point_model", edit_model->get_model_instance()->get_resource());
		for (UINT index = 0; index < vertex_color_edit_model->get_model_instance()->get_materials().size(); ++index)
		{
			vertex_color_edit_model->get_model_instance()->get_materials()[index] = material_instance(vertex_color_edit_material);
		}
		vertex_color_edit_model->set_display_inspector(false);
		vertex_color_edit_model->set_active(is_edit_vertex_color);
		get_context().get_objects().register_object(vertex_color_edit_model);
	}

	//	編集モデルのメッシュリストを収集
	{
		auto func = [&](std::shared_ptr<model_object>& model)
		{
			if (!model)
				return;

			for (auto& instance_mesh : model->get_model_instance()->get_meshes())
			{
				bool find = false;
				for (auto& mesh : edit_model_meshes)
				{
					if (mesh.node_index == instance_mesh.mesh->node_index)
					{
						mesh.meshes.push_back(&instance_mesh);
						for (auto& morph_index : instance_mesh.mesh->morph_indices)
						{
							auto it = std::find(mesh.morphs.begin(), mesh.morphs.end(), morph_index.first);
							if (it != mesh.morphs.end())
								continue;

							mesh.morphs.emplace_back(morph_index.first);
						}
						find = true;
						break;
					}
				}
				if (!find)
				{
					auto& mesh = edit_model_meshes.emplace_back();
					mesh.meshes.push_back(&instance_mesh);
					mesh.node_index = instance_mesh.mesh->node_index;
					mesh.visible = instance_mesh.visible;
					for (auto& morph_index : instance_mesh.mesh->morph_indices)
					{
						auto it = std::find(mesh.morphs.begin(), mesh.morphs.end(), morph_index.first);
						if (it != mesh.morphs.end())
							continue;

						mesh.morphs.emplace_back(morph_index.first);
					}
				}
			}
		};
		edit_model_meshes.reserve(edit_model->get_model_instance()->get_meshes().size());
		func(edit_model);
		func(vertex_color_edit_model);
	}

	//	リターゲット系の情報を生成
	if (!retarget_data.has_profile(file_path))
	{
		retarget_profile profile;
		profile.bone_map.clear();
		auto& node_list = edit_model->get_model_instance()->get_nodes();
		auto& mesh_list = edit_model->get_model_instance()->get_meshes();
		for (auto& mesh : mesh_list)
		{
			for (auto& bone : mesh.mesh->bones)
			{
				auto& bone_list = profile.bone_map;

				auto node_name = node_list[bone.node_index].name;
				if (bone_list.find(node_name) == bone_list.end())
				{
					retarget_profile::bone_data data;
					data.target_name = "";
					profile.bone_map.insert(std::make_pair(node_name, data));
				}
			}
		}
		std::vector<retarget_profile> vector;
		vector.push_back(profile);
		retarget_data.profiles.insert(std::make_pair(file_path, vector));
	}

	//	モデルが切り替わったのでリターゲットプロファイルの選択を先頭に戻す
	selected_retarget_data_index = 0;

	//	最初はモデル全体が映るようにする
	focus_camera_on_model();
}

void edit_model_system::focus_camera_on_model()
{
	if (!edit_model || !editor_camera)
		return;

	//	各メッシュの境界の角をノードの姿勢で動かして、モデル全体の範囲を求める
	auto instance = edit_model->get_model_instance();
	const auto& nodes = instance->get_nodes();
	math::float3 bounds_min = { +FLT_MAX, +FLT_MAX, +FLT_MAX };
	math::float3 bounds_max = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
	for (auto& instance_mesh : instance->get_meshes())
	{
		const auto& mesh = *instance_mesh.mesh;
		if (mesh.node_index >= nodes.size())
			continue;

		const math::matrixf transform(nodes[mesh.node_index].global_transform);
		for (int corner = 0; corner < 8; ++corner)
		{
			const math::float3 local(
				(corner & 1) ? mesh.bounds_max.x : mesh.bounds_min.x,
				(corner & 2) ? mesh.bounds_max.y : mesh.bounds_min.y,
				(corner & 4) ? mesh.bounds_max.z : mesh.bounds_min.z);
			const math::float3 point = math::vector3f::transform_coord(local, transform).to_float3();
			bounds_min = { std::min(bounds_min.x, point.x), std::min(bounds_min.y, point.y), std::min(bounds_min.z, point.z) };
			bounds_max = { std::max(bounds_max.x, point.x), std::max(bounds_max.y, point.y), std::max(bounds_max.z, point.z) };
		}
	}
	if (bounds_min.x > bounds_max.x)
		return;

	const math::float3 center = { (bounds_min.x + bounds_max.x) * 0.5f, (bounds_min.y + bounds_max.y) * 0.5f, (bounds_min.z + bounds_max.z) * 0.5f };
	const math::float3 extent = { bounds_max.x - bounds_min.x, bounds_max.y - bounds_min.y, bounds_max.z - bounds_min.z };
	const float radius = std::max(0.5f * std::sqrt(extent.x * extent.x + extent.y * extent.y + extent.z * extent.z), 1.0f);

	//	範囲を囲む球が縦横どちらの画角にも収まる距離
	const float fov_y = main_camera ? main_camera->get_camera()->get_parameters().fov_y : math::angle::to_radian(30.0f);
	const math::float4& viewport_rect = get_context().get_editor().get_viewport_rect();
	const float aspect = (viewport_rect.z > 0.0f && viewport_rect.w > 0.0f) ? viewport_rect.z / viewport_rect.w : 16.0f / 9.0f;
	const float fov_x = 2.0f * std::atan(std::tan(fov_y * 0.5f) * aspect);
	const float distance = radius / std::sin(std::min(fov_y, fov_x) * 0.5f);

	//	原点向きに見る
	const math::rotatorf rotation(0, math::constants<float>::pi, 0);
	const math::vector3d front(rotation.front() * distance);
	const math::vector3d position = math::vector3d(center) - front;
	editor_camera->set_rotation(rotation);
	editor_camera->set_position(position);

	if (main_camera)
	{
		main_camera->set_world_euler(math::rotatord(rotation));
		main_camera->set_world_translation(position);

		auto& parameters = main_camera->get_camera()->get_parameters();
		parameters.rotation = rotation;
		parameters.position = position;
	}
}

#endif	//	defined(USE_IMGUI)
