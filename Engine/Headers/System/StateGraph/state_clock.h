#pragma once

#include "System/StateGraph/time_units.h"

namespace state_graph
{
	//	ステートの再生時間
	class state_clock
	{
	public:
		//	今回の正規化時間取得
		double get_normalized_time() const { return normalized; }

		//	前回の正規化時間取得
		double get_previous_normalized_time() const { return previous_normalized; }

		//	位置を通過したか？
		bool has_passed(double position, bool is_repeat = false) const;

	public:
		//	開始位置設定
		void reset(normalized_time start_time);

		//	時間を進める
		void advance(seconds delta_seconds, seconds length_seconds);

	private:
		double normalized = 0.0;
		double previous_normalized = 0.0;
	};

}	//	namespace state_graph