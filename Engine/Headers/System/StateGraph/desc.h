#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "Math/math_serialize.h"
#include "System/StateGraph/time_units.h"
#include "System/StateGraph/variable_container.h"
#include "cereal/cereal.hpp"

namespace state_graph
{
	//	ステートグラフデータ
	struct desc
	{
		using id = std::uint32_t;
		static constexpr id invalid_id = static_cast<id>(-1);

		//	@tool	遷移先 ---------------------------------------------------------

		//	@tool	ステートへ
		struct state_target
		{
			id state = invalid_id;

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(state));
			}
		};

		//	@tool	サブステートマシンへ (そのマシンの Entry から入る)
		struct machine_target
		{
			id machine = invalid_id;

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(machine));
			}
		};

		//	@tool	所属しているステートマシンの Exit へ
		struct exit_target
		{
			template<class Archive>
			void serialize(Archive& archive, int version)
			{
			}
		};

		//	@tool	並び順の変更は禁止 (保存データの互換のため)
		using transition_target = std::variant<std::monostate, state_target, machine_target, exit_target>;

		//	@tool	transition_target の index と一致
		enum class target_kinds : std::uint8_t
		{
			none,
			state,
			machine,
			exit,
		};

		//	@tool	条件 -----------------------------------------------------------

		//	@tool	比較方法 (bool / string は equal / not_equal、trigger は値を見ない)
		enum class condition_modes : std::uint8_t
		{
			equal,
			not_equal,
			less,
			less_equal,
			greater,
			greater_equal,
		};

		struct condition
		{
			std::string variable;
			condition_modes mode = condition_modes::equal;
			variable_value value;

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(variable),
						CEREAL_NVP(mode),
						CEREAL_NVP(value));
			}
		};

		//	@tool	遷移 -----------------------------------------------------------

		//	@tool	ステートからの遷移
		struct transition
		{
			transition_target target;
			std::optional<exit_timing> exit_time;	//	@tool	終了待ち (なければ待たない。正規化時間で 1 未満ならループするステートで 1 周ごとに判定する)
			normalized_time duration;	//	@tool	遷移にかける時間 (遷移元ステートの長さに対する割合。0 なら即座に切り替える)
			normalized_time offset;					//	@tool	遷移先の開始位置
			bool can_transition_to_self = false;	//	@tool	AnyState からの遷移で使う
			std::vector<condition> conditions;

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(target),
						CEREAL_NVP(exit_time),
						CEREAL_NVP(duration),
						CEREAL_NVP(offset),
						CEREAL_NVP(can_transition_to_self),
						CEREAL_NVP(conditions));
			}
		};

		//	@tool	ステートとステートマシン -------------------------------------

		struct state
		{
			std::string name;
			std::string tag;
			float speed = 1.0f;
			std::string speed_variable;
			std::vector<transition> transitions;
			std::string enter_notify;		//	@tool	enter で発行する通知 (空なら発行しない)
			std::string update_notify;		//	@tool	update で発行する通知
			std::string exit_notify;		//	@tool	exit で発行する通知
			id blend_tree = invalid_id;		//	@tool	ブレンドツリー (invalid_id ならブレンドしない)
			std::int32_t editor_x = 0;
			std::int32_t editor_y = 0;

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(name),
						CEREAL_NVP(tag),
						CEREAL_NVP(speed),
						CEREAL_NVP(speed_variable),
						CEREAL_NVP(transitions),
						CEREAL_NVP(enter_notify),
						CEREAL_NVP(update_notify),
						CEREAL_NVP(exit_notify),
						CEREAL_NVP(blend_tree),
						CEREAL_NVP(editor_x),
						CEREAL_NVP(editor_y));
			}
		};

		struct machine
		{
			std::string name;
			std::vector<id> states;					//	@tool	直下のステート
			std::vector<id> machines;				//	@tool	直下のサブステートマシン
			transition_target default_target;		//	@tool	Entry から入ったときの既定の行き先 (entry_transitions がどれも成立しなかった場合)
			std::vector<transition> entry_transitions;	//	@tool	Entry からの遷移 (先頭から判定。使うのは行き先と条件のみ)
			std::vector<transition> exit_transitions;	//	@tool	直下のサブステートマシンが Exit に達した後の遷移 (行き先はこのマシンの範囲。どれも成立しなければこのマシンの Entry。使うのは行き先と条件のみ)
			std::vector<transition> any_state_transitions;
			std::string enter_notify;		//	@tool	enter で発行する通知 (空なら発行しない)
			std::string exit_notify;		//	@tool	exit で発行する通知
			std::int32_t editor_x = 0;
			std::int32_t editor_y = 0;

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(name),
						CEREAL_NVP(states),
						CEREAL_NVP(machines),
						CEREAL_NVP(default_target),
						CEREAL_NVP(entry_transitions),
						CEREAL_NVP(exit_transitions),
						CEREAL_NVP(any_state_transitions),
						CEREAL_NVP(enter_notify),
						CEREAL_NVP(exit_notify),
						CEREAL_NVP(editor_x),
						CEREAL_NVP(editor_y));
			}
		};

		//	@tool	レイヤー (同時に動くステートマシン。変数は全レイヤーで共有する)
		struct layer
		{
			std::string name;					//	@tool	フルパスの先頭
			id root_machine = invalid_id;		//	@tool	最上位のマシン

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(name),
						CEREAL_NVP(root_machine));
			}
		};

		//	@tool	ブレンドツリー -------------------------------------------------

		//	ブレンドの種類
		enum class blend_types : std::uint8_t
		{
			dimension1,	//	1軸
			dimension2,	//	2軸
		};

		//	@tool	ブレンドポイント (変数の値が position のとき、この点の重みが 1 になる)
		struct blend_point
		{
			std::string name;							//	@tool	名前 (利用側がモーションなどを引く)
			math::float2 position = { 0.0f, 0.0f };		//	@tool	座標 (1 次元は x のみ使う)

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(name),
						CEREAL_NVP(position));
			}
		};

		struct blend_tree
		{
			blend_types type = blend_types::dimension1;
			std::string variable_x;		//	@tool	混ぜる割合を決める float 変数 (1 次元はこれのみ)
			std::string variable_y;		//	@tool	2 次元の 2 つ目の変数
			std::vector<blend_point> points;

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(type),
						CEREAL_NVP(variable_x),
						CEREAL_NVP(variable_y),
						CEREAL_NVP(points));
			}
		};

		std::vector<variable_definition> variables;
		std::vector<state> states;
		std::vector<machine> machines;
		std::vector<blend_tree> blend_trees;
		std::vector<layer> layers;

		template<class Archive>
		void serialize(Archive& archive, int version)
		{
			archive(CEREAL_NVP(variables),
					CEREAL_NVP(states),
					CEREAL_NVP(machines),
					CEREAL_NVP(blend_trees),
					CEREAL_NVP(layers));
		}
	};
}	//	namespace state_graph

CEREAL_CLASS_VERSION(state_graph::desc::state_target, 1)
CEREAL_CLASS_VERSION(state_graph::desc::machine_target, 1)
CEREAL_CLASS_VERSION(state_graph::desc::exit_target, 1)
CEREAL_CLASS_VERSION(state_graph::desc::condition, 1)
CEREAL_CLASS_VERSION(state_graph::desc::transition, 1)
CEREAL_CLASS_VERSION(state_graph::desc::state, 1)
CEREAL_CLASS_VERSION(state_graph::desc::machine, 1)
CEREAL_CLASS_VERSION(state_graph::desc::blend_point, 1)
CEREAL_CLASS_VERSION(state_graph::desc::blend_tree, 1)
CEREAL_CLASS_VERSION(state_graph::desc::layer, 1)
CEREAL_CLASS_VERSION(state_graph::desc, 1)
