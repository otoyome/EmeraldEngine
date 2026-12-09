#pragma once

#include "Scenes/scene_system.h"

#include "Model/model_instance.h"

#include "Object/Graphics/model_object.h"
#include "Object/Graphics/camera_object.h"
#include "Object/Graphics/post_process_volume_object.h"

#if defined(USE_IMGUI)
#include "Animation/retarget_profile.h"
#include "Animation/ik_solver.h"
#include "Model/mmd_reference_cache.h"

#include "Editor/editor_items.h"

#include "Effect/effect_instance.h"

#include "Editor/editor_camera.h"
#include "Editor/editor_transaction.h"
#include "Editor/editor_edit_tracker.h"

class directional_light_object;
class sky_light_object;

class edit_model_system : public scene_system
{
	SCENE_SYSTEM_DECRLEAR(edit_model_system, scene_system)

	//	メッシュ情報リスト
	struct edit_model_mesh_data
	{
		size_t node_index;
		bool visible = true;
		std::vector<model_instance::mesh*> meshes;
		std::vector<std::string> morphs;
	};

	//	ブラシ情報
	struct brush_data
	{
		bool on = false;					//	処理
		math::float3 position;				//	座標
		float radius = 0.1f;				//	範囲
		math::float4 color{1, 1, 1, 0.5f};	//	色
		math::int4 color_flags{1, 1, 1, 1};	//	色適応フラグ
	};

public:
	edit_model_system();
	edit_model_system(const edit_model_system&) = delete;
	edit_model_system(edit_model_system&&) = delete;
	~edit_model_system() override;

protected:
	void on_begin() override { initialize_core(); }
	void on_end() override { uninitialize_core(); }
	void pre_update(float elapsed_time) override { update_core(elapsed_time); }
	bool has_panel(panel_regions region) const override;
	void imgui_render_panel(panel_regions region) override;
	void imgui_render() override;

	bool initialize_core();
	bool uninitialize_core();
	void update_core(float elapsed_time);

private:
	void load_model(const std::string& file_path);
	void save_model();
	void generate_lod();
	void generate_bounding_mesh_asset();
	void generate_cubic_sdf_asset();
	void limit_texture_resolution_asset();
	void generate_shadow_mesh_asset();
	void discard_lod();
	void discard_shadow_mesh();
	void optimize_mesh_asset();
	void generate_meshlet_asset();
	void strip_white_vertex_color_asset();

	void combine_meshes();
	void clear_combined_meshes();
private:	//	編集ウィンドウ纏め系
	bool initialize_edit_core();
	bool uninitialize_edit_core();
	void update_edit_core(float elapsed_time);
	void imgui_render_menu_bar();
	void imgui_render_node_list();
	void imgui_render_material_list();
	void imgui_render_material_detail();
	void imgui_render_lighting();
	void imgui_render_right_panel();

private:	//	頂点カラー編集系
	bool initialize_vertex_color_edit();
	bool uninitialize_vertex_color_edit();
	void update_vertex_color_edit();
	void imgui_render_vertex_color_edit();
	void on_mouse_left_down_and_hold(const editor_camera_object::mouse_position_data& data);
	void on_mouse_left_release();

private:	//	アニメーション編集系
	bool initialize_animation();
	bool uninitialize_animation();
	void update_animation();
	void imgui_render_animation();
	void imgui_render_animation_timeline();
	bool has_editable_animation() const;

	void imgui_render_morph();

	//	リターゲッティング系列
	void imgui_retarget_window();

	//	IK
	void imgui_render_ik();

private:
	void on_model_setup();
	void on_model_release();

	//	モデル全体が映る位置へエディターカメラを置く
	void focus_camera_on_model();

	//	編集用の複製マテリアルを取得(無ければ生成)
	material_resource_ptr get_working_material(const material_resource_ptr& original);

	//	元に戻す・やり直す
	void redo();
	void undo();

	//	マテリアルの差し替え(表示中のインスタンスも差し替える)
	bool set_material_slot(std::size_t index, const material_resource_ptr& material);

private:
	std::shared_ptr<camera_object> main_camera;
	std::shared_ptr<editor_camera_object> editor_camera;

private:	//	ライティング確認系
	std::shared_ptr<directional_light_object> directional_light;
	std::shared_ptr<sky_light_object> sky_light;

private:
	std::shared_ptr<model_object> edit_model;

	//	編集用の複製マテリアル
	struct material_copy
	{
		material_resource_ptr original;
		material_resource_ptr working;
	};
	std::vector<material_copy> material_copies;

	//	右に表示するマテリアルの番号
	std::size_t selected_material_index = 0;

	editor_transaction_history history;		//	元に戻す・やり直すの履歴
	editor_change_tracker change_tracker;	//	選んでいるマテリアルの変更の追跡

	//	LOD生成レベル
	int generate_lod_level = 4;

	//	メッシュ結合のグリッド分割数（軸ごと）。{1,1,1} で全結合
	math::int3 combine_grid_divisions = { 1, 1, 1 };

	//	結合前の meshes / nodes 退避
	std::vector<model_resource::mesh> combine_backup_meshes;
	std::vector<model_resource::node> combine_backup_nodes;
	bool has_combine_backup = false;

	//	当たり判定メッシュ生成情報
	struct bounding_mesh_option
	{
		bool reverse_flag = true;
		bool use_lod = false;
		int lod_level = 0;

		//	当たり判定用にメッシュを統合する
		math::int3 combine_grid_divisions = { 1, 1, 1 };
	};
	bounding_mesh_option bounding_mesh_option;

	//	cubic_sdf 生成情報
	struct cubic_sdf_option
	{
		int resolution = 32;
		float bounds_padding_rate = 0.1f;
	};
	cubic_sdf_option cubic_sdf_option;

	//	テクスチャの最大解像度
	int texture_max_resolution = 2048;

	std::shared_ptr<editor_items::context> items_context;

private:	//	ボーン表示系
	bool display_bone = false;
	std::vector<std::string> selected_bones;
	std::vector<std::string> model_bone_names;

private:
	std::vector<edit_model_mesh_data> edit_model_meshes;

private:	//	ノードリスト表示系
	//	ノードリスト表示用情報
	struct node_list_view
	{
		std::vector<std::vector<size_t>> children;	//	子ノード番号
		std::vector<size_t> mesh_data_indices;		//	edit_model_meshes の番号
		std::vector<bool> is_bone;					//	スキニングのボーンとして使われているか
		int open_request = 0;						//	1 : 全て開く、-1 : 全て閉じる、0 : 何もしない
	};
	void imgui_render_node_tree(const node_list_view& view, size_t node_index);
	void imgui_render_node_mesh_checkbox(const node_list_view& view, size_t node_index);
	void imgui_render_node_tags(const node_list_view& view, size_t node_index);
	void imgui_render_node_detail(const node_list_view& view);

	size_t selected_node_index = model_resource::invalid_id;	//	選択ノード
	std::string node_filter;									//	ノードフィルター

private:
	//	リターゲッティング情報
	retarget_profile_data retarget_data;
	std::size_t selected_retarget_data_index = 0;
	mmd_reference_cache reference_model_cache;
	bool is_open_retarget_window = false;
	bool is_auto_map_overwrite = false;

private:	//	右パネルのツール表示系
	//	右パネルにタブで出すツール
	enum class right_panel_tools
	{
		none,
		material,
		vertex_color,
		lighting,
		retarget,
	};
	bool is_open_lighting_window = false;	//	ライト調整を表示するか
	right_panel_tools focus_right_panel_tool = right_panel_tools::none;

private:	//	頂点カラー編集系
	bool is_edit_vertex_color = false;
	std::shared_ptr<model_object> vertex_color_edit_model;
	std::shared_ptr<material_resource> vertex_color_edit_material;

	brush_data brush_data;

	//	左クリック
	core::signals::connection_list left_click_connections;	//	通知購読リスト
};
#endif // defined(USE_IMGUI)
