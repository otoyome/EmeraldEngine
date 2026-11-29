#pragma once

#include "System/StateGraph/time_units.h"

namespace state_graph
{
	//	ステートの再生時間
	class state_clock
	{
	public:
		//	正規化時間取得
		double get_normalized_time() const { return normalized; }

	public:
		//	開始位置を設定
		void reset(normalized_time start_time);

		//	時間を進める
		void advance(seconds delta_seconds, seconds length_seconds);

		//	advance後に time を通過したか?
		bool has_passed(normalized_time time) const;
		bool has_passed(seconds time) const;

	private:
		//	正規化に使う長さ
		double get_cycle_seconds() const;

		//	前回から今回までの間に target を通過したか
		bool has_crossed(double target) const;

	private:
		double normalized = 0.0;
		double previous_normalized = 0.0;
		seconds length_seconds;
	};

}	//	namespace state_graph
