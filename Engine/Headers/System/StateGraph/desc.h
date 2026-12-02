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
#include "cereal/types/optional.hpp"
#include "cereal/types/variant.hpp"

namespace state_graph
{
	//	ステートグラフデータ
	struct desc
	{
		using id = std::uint32_t;
		static constexpr id invalid_id = static_cast<id>(-1);

		//	遷移先
		enum class target_kinds : std::uint8_t
		{
			none,		//	遷移先なし
			state,		//	ステートへ
			machine,	//	マシンステートへ (そのマシンの Entry から入る)
			exit,		//	所属マシンステートの Exit へ
		};

		//	比較方法
		enum class condition_modes : std::uint8_t
		{
			equal,
			not_equal,
			less,
			less_equal,
			greater,
			greater_equal,
		};

		//	ブレンドの種類
		enum class blend_types : std::uint8_t
		{
			dimension1,	//	1軸
			dimension2,	//	2軸
		};

		//	遷移先情報
		struct transition_target
		{
			target_kinds kind = target_kinds::none;
			id index = invalid_id;

			static constexpr transition_target to_state(id state) { return { target_kinds::state, state }; }
			static constexpr transition_target to_machine(id machine) { return { target_kinds::machine, machine }; }
			static constexpr transition_target to_exit() { return { target_kinds::exit, invalid_id }; }

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(kind),
						CEREAL_NVP(index));
			}
		};

		//	状態定数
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

		//	遷移情報
		struct transition
		{
			transition_target target;					//	遷移先情報
			std::optional<normalized_time> exit_time;	//	遷移元が終了したか
			seconds duration;							//	フェード時間
			normalized_time offset;						//	遷移先ステートの開始時間指定
			bool can_transition_to_self = false;		//	Any遷移で同一ステートに飛ばすか判定
			std::vector<condition> conditions;			//	遷移条件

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

		//	ステート
		struct state
		{
			std::string name;						//	ステート名
			std::string tag;						//	タグ
			float speed = 1.0f;						//	再生速度
			std::string speed_variable;				//	速度変数名
			std::vector<transition> transitions;	//	遷移リスト
			std::string enter_notify;				//	Enterで発行する通知
			std::string update_notify;				//	Updateで発行する通知
			std::string exit_notify;				//	Exitで発行する通知
			id blend_tree = invalid_id;				//	ブレンドツリーID
			std::int32_t editor_x = 0;				//	エディター用：X座標
			std::int32_t editor_y = 0;				//	エディター用：Y座標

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

		//	マシンステート
		struct machine
		{
			std::string name;								//	ステート名
			std::vector<id> states;							//	ステートIDリスト
			std::vector<id> machines;						//	マシンステートIDリスト
			transition_target default_target;				//	Entryからのデフォルト遷移
			std::vector<transition> entry_transitions;		//	Entryからの遷移
			std::vector<transition> exit_transitions;		//	管理マシンステートからの遷移
			std::vector<transition> any_state_transitions;	//	Anyステートからの遷移
			std::string enter_notify;						//	Enterで発行する通知
			std::string exit_notify;						//	Exitで発行する通知
			std::int32_t editor_x = 0;						//	エディター用：X座標
			std::int32_t editor_y = 0;						//	エディター用：Y座標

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

		//	レイヤー
		struct layer
		{
			std::string name;				//	レイヤー名
			id root_machine = invalid_id;	//	ルートマシンID

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(name),
						CEREAL_NVP(root_machine));
			}
		};

		//	ブレンドポイント
		struct blend_point
		{
			std::string name;						//	名前
			math::float2 position = { 0.0f, 0.0f };	//	ブレンド座標(1次元はxのみ)

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(name),
						CEREAL_NVP(position));
			}
		};

		//	ブレンドツリー情報
		struct blend_tree
		{
			blend_types type = blend_types::dimension1;	//	ブレンドタイプ
			std::string variable_x;						//	混ぜる割合を決める float 変数 (1 次元はこれのみ)
			std::string variable_y;						//	2次元のつ目の変数
			std::vector<blend_point> points;			//	ブレンドポイントリスト

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(type),
						CEREAL_NVP(variable_x),
						CEREAL_NVP(variable_y),
						CEREAL_NVP(points));
			}
		};

		std::vector<variable_definition> variables;	//	変数リスト
		std::vector<state> states;					//	ステートリスト
		std::vector<machine> machines;				//	マシンステートリスト
		std::vector<blend_tree> blend_trees;		//	ブレンドツリーリスト
		std::vector<layer> layers;					//	レイヤーリスト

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

CEREAL_CLASS_VERSION(state_graph::desc::transition_target, 1)
CEREAL_CLASS_VERSION(state_graph::desc::condition, 1)
CEREAL_CLASS_VERSION(state_graph::desc::transition, 1)
CEREAL_CLASS_VERSION(state_graph::desc::state, 1)
CEREAL_CLASS_VERSION(state_graph::desc::machine, 1)
CEREAL_CLASS_VERSION(state_graph::desc::blend_point, 1)
CEREAL_CLASS_VERSION(state_graph::desc::blend_tree, 1)
CEREAL_CLASS_VERSION(state_graph::desc::layer, 1)
CEREAL_CLASS_VERSION(state_graph::desc, 1)
