#include "System/StateGraph/state_clock.h"

#include <cfloat>
#include <cmath>

namespace
{
	static constexpr double empty_length_seconds = 1.0;
}

bool state_graph::state_clock::has_passed(double position, bool is_repeat) const
{
	const double local = position - std::floor(position);

	if (normalized > previous_normalized)
	{
		const double target = is_repeat ? std::ceil(previous_normalized - local) + local : position;
		return previous_normalized <= target && target < normalized;
	}

	//	‹tÄ¶
	if (normalized < previous_normalized)
	{
		const double target = is_repeat ? std::floor(previous_normalized - local) + local : position;
		return normalized < target && target <= previous_normalized;
	}

	return false;
}

void state_graph::state_clock::reset(normalized_time start_time)
{
	normalized = static_cast<double>(start_time.value);
	previous_normalized = normalized;
}

void state_graph::state_clock::advance(seconds delta_seconds, seconds length_seconds)
{
	const double length = length_seconds.value > FLT_EPSILON ? static_cast<double>(length_seconds.value) : empty_length_seconds;
	previous_normalized = normalized;
	normalized += static_cast<double>(delta_seconds.value) / length;
}
