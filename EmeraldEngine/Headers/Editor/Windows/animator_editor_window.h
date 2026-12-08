#pragma once

#if defined(USE_IMGUI)
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "imgui.h"

#include "Editor/editor_items.h"
#include "Editor/Animator/animator_graph_edit.h"
#include "Animation/animator_resource.h"
#include "Animation/animator_instance.h"
#include "Model/model_resource.h"

//	アニメーター編集ウィンドウ
class animator_editor_window : public editor_items::ibase_editor
{
public:
	explicit animator_editor_window(std::string_view file_path);
	~animator_editor_window() override;

	std::string get_label() const override;
	void render_window(std::shared_ptr<editor_items::context>& context, bool& open) override;
	bool is_dirty() const override { return dirty; }
	bool save() override;
	void on_file_moved(std::string_view new_file_path) override;

public:
	//	アセットブラウザの開き先/新規作成に登録する
	static void register_asset_handlers(std::shared_ptr<editor_items::context> context);

private:
	using id = state_graph::data::id;
	using transition_ref = animator_graph_edit::transition_ref;
	static constexpr id invalid_id = state_graph::data::invalid_id;

	//	グラフ上のノードの種類
	enum class node_kinds : std::uint8_t
	{
		none,
		state,		//	ステート
		machine,	//	サブステートマシン
		entry,		//	Entry
		any_state,	//	Any State
		exit,		//	Exit
		up,			//	親マシンへ (サブマシンの中だけ)
	};

	//	ノードの参照
	struct node_ref
	{
		node_kinds kind = node_kinds::none;
		id index = invalid_id;

		bool is_valid() const { return kind != node_kinds::none; }
		bool operator==(const node_ref&) const = default;
	};

	//	描画するノード
	struct view_node
	{
		node_ref ref;
		ImVec2 position;			//	左上 (ワールド座標)
		ImVec2 size;				//	大きさ (ワールド座標)
		std::string label;			//	表示名 (UTF-8)
		bool is_default = false;	//	Entry のデフォルトか
	};

	//	描画する矢印 (同じ 2 ノード間の遷移をまとめる)
	struct view_edge
	{
		node_ref source;
		node_ref target;
		std::vector<transition_ref> transitions;
		bool is_default = false;	//	Entry のデフォルト遷移
	};

	//	選択の種類
	enum class selection_kinds : std::uint8_t
	{
		none,
		node,
		edge,
	};

	//	選択情報 (矢印は両端のノードで覚える)
	struct selection_info
	{
		selection_kinds kind = selection_kinds::none;
		node_ref node;
		node_ref edge_source;
		node_ref edge_target;
		bool edge_default = false;
	};

private:	//	読み込み/保存/元に戻す
	bool load();
	void revert();
	void notify_changed();
	void end_frame_changes();
	void undo();
	void redo();

private:	//	表示
	void imgui_render_toolbar(std::shared_ptr<editor_items::context>& context);
	void imgui_render_layers();
	void imgui_render_parameters();
	void imgui_render_inspector();

	void imgui_render_debug_target();
	void imgui_render_debug_parameters(animator::instance& debug);
	void draw_node_debug(ImDrawList* draw_list, const view_node& node, const state_graph::layer& layer) const;
	bool node_contains_state(const node_ref& ref, const state_graph::layer& layer, const state_graph::state_node* state) const;
	bool machine_contains_state(id machine_index, const state_graph::layer& layer, const state_graph::state_node* state) const;

	void imgui_render_state_inspector(id state_index);
	void imgui_render_machine_inspector(id machine_index);
	void imgui_render_entry_inspector(id machine_index);
	void imgui_render_any_state_inspector(id machine_index);
	void imgui_render_edge_inspector(const view_edge& edge);
	void imgui_render_transition_list(animator_graph_edit::owner_kinds owner, id owner_index);
	void imgui_render_blend_tree(id state_index);
	void draw_blend_tree_diagram(id tree_index);

	bool edit_transition(state_graph::data::transition& transition, bool any_state);
	bool edit_condition(state_graph::data::condition& condition);
	bool select_clip(const char* label, std::string& clip);
	bool select_float_variable(const char* label, std::string& variable);
	bool select_child_target(const char* label, id machine_index, state_graph::data::transition_target& target);

private:	//	キャンバス (animator_editor_window_canvas.cpp)
	void imgui_render_canvas();
	void imgui_render_breadcrumbs();
	void imgui_render_canvas_context_menu();
	void build_view();
	void validate_view();
	void frame_all(const ImVec2& canvas_size);

	void draw_grid(ImDrawList* draw_list, const ImVec2& origin, const ImVec2& size) const;
	void draw_node(ImDrawList* draw_list, const view_node& node, bool selected, bool hovered) const;
	void draw_edge(ImDrawList* draw_list, const view_edge& edge, bool selected, bool hovered) const;
	bool compute_edge_points(const view_edge& edge, ImVec2& out_start, ImVec2& out_end) const;

	node_ref hit_test_node(const ImVec2& screen_position) const;
	int hit_test_edge(const ImVec2& screen_position) const;

	ImVec2 world_to_screen(const ImVec2& world) const;
	ImVec2 screen_to_world(const ImVec2& screen) const;

	ImVec2 get_node_position(const node_ref& ref) const;
	void set_node_position(const node_ref& ref, const ImVec2& position);
	const view_node* find_view_node(const node_ref& ref) const;
	const view_edge* find_selected_edge() const;

	bool create_transition(const node_ref& source, const node_ref& target);
	void delete_selection();
	void select_edge(const node_ref& source, const node_ref& target, bool is_default);
	node_ref resolve_target(id machine_index, const state_graph::data::transition_target& target) const;

private:	//	補助
	id get_current_machine() const;
	id get_root_machine() const;
	std::string get_target_label(const state_graph::data::transition_target& target) const;
	std::string get_node_label(const node_ref& ref) const;
	void collect_clip_names();

private:
	std::string file_path;
	animator_resource_ptr target;
	animator::data editing;
	bool dirty = false;
	bool loaded = false;
	std::weak_ptr<animator::instance> debug_target;	//	表示する実行中のインスタンス

	//	ブレンドツリーの図
	id blend_preview_tree = invalid_id;						//	図を表示しているブレンドツリー
	ImVec2 blend_preview = { 0.0f, 0.0f };					//	試す位置 (パラメーターの値)
	ImVec4 blend_view_range = { -1.0f, -1.0f, 1.0f, 1.0f };	//	表示範囲 (最小X, 最小Y, 最大X, 最大Y)
	int blend_drag_point = -1;								//	ドラッグ中のポイント (-1: 無し / -2: 試す位置)
	std::string message;

	//	元に戻す/やり直し (変更前のデータを丸ごと積む)
	static constexpr size_t undo_max = 100;
	animator::data committed;
	std::vector<animator::data> undo_stack;
	std::vector<animator::data> redo_stack;
	bool changed_this_frame = false;
	ImGuiID coalesce_id = 0;

	//	クリップ一覧の取得元 (保存しない)
	model_resource_ptr clip_source_model;
	std::vector<std::string> clip_names;

	//	表示中の場所
	size_t current_layer = 0;
	std::vector<id> machine_path;	//	ルートマシンから表示中のマシンまで

	//	キャンバスの表示
	ImVec2 canvas_origin = { 0.0f, 0.0f };
	ImVec2 canvas_size = { 0.0f, 0.0f };
	ImVec2 scroll = { 0.0f, 0.0f };
	float zoom = 1.0f;
	bool request_frame_all = true;
	std::unordered_map<std::uint64_t, ImVec2> virtual_positions;	//	Entry/Any/Exit/Up の位置 (保存しない)

	//	毎フレーム組み立てる表示データ
	std::vector<view_node> nodes;
	std::vector<view_edge> edges;

	//	操作中の状態
	selection_info selection;
	node_ref drag_node;
	ImVec2 drag_offset = { 0.0f, 0.0f };
	bool making_transition = false;
	node_ref transition_source;
	node_ref context_node;
	ImVec2 context_world_position = { 0.0f, 0.0f };

	//	変数名の変更中 (確定するまでバッファに書く)
	int renaming_variable = -1;
	std::string rename_buffer;
};
#endif	//	defined(USE_IMGUI)
