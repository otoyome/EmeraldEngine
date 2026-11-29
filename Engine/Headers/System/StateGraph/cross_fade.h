#pragma once

#include "System/StateGraph/time_units.h"

namespace state_graph
{
	//	クロスフェード
	class cross_fade
	{
	public:
		//	フェード中か
		bool is_active() const { return active; }

		//	フェードが終わったか
		bool is_finished() const { return get_ratio() >= 1.0f; }

		//	進行レート
		float get_ratio() const;

		//	フェードイン側の重み
		float get_in_weight() const { return get_ratio(); }

		//	フェードアウト側の重み
		float get_out_weight(float start_weight) const { return start_weight * (1.0f - get_ratio()); }

	public:
		//	開始
		void start(seconds duration);

		//	停止
		void stop();

		//	時間を進める
		void advance(float delta_seconds);

	private:
		bool active = false;
		float elapsed_seconds = 0.0f;
		float duration_seconds = 0.0f;
	};

}	//	namespace state_graph
