#include "System/StateGraph/state_clock.h"

#include <cfloat>
#include <cmath>

namespace state_graph
{
	void state_clock::reset(normalized_time start_time)
	{
		normalized = static_cast<double>(start_time.value);
		previous_normalized = normalized;
		length_seconds = {};
	}

	void state_clock::advance(seconds delta_seconds, seconds length_seconds)
	{
		this->length_seconds = length_seconds;
		previous_normalized = normalized;
		normalized += static_cast<double>(delta_seconds.value) / get_cycle_seconds();
	}

	bool state_clock::has_passed(normalized_time time) const
	{
		const double target = static_cast<double>(time.value);
		return has_crossed(target < 1.0 ? (std::floor(normalized - target) + target) : target);
	}

	bool state_clock::has_passed(seconds time) const
	{
		return has_crossed(static_cast<double>(time.value) / get_cycle_seconds());
	}

	double state_clock::get_cycle_seconds() const
	{
		return length_seconds.value > FLT_EPSILON ? static_cast<double>(length_seconds.value) : 1.0;
	}

	bool state_clock::has_crossed(double target) const
	{
		return previous_normalized < target && target <= normalized;
	}

}	//	namespace state_graph
