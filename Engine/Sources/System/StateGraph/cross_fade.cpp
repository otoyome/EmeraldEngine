#include "System/StateGraph/cross_fade.h"

#include <algorithm>

float state_graph::cross_fade::get_ratio() const
{
	if (!active || duration_seconds <= 0.0f)
		return 1.0f;
	return (std::min)(elapsed_seconds / duration_seconds, 1.0f);
}

void state_graph::cross_fade::start(seconds duration)
{
	active = true;
	elapsed_seconds = 0.0f;
	duration_seconds = (std::max)(duration.value, 0.0f);
}

void state_graph::cross_fade::stop()
{
	active = false;
	elapsed_seconds = 0.0f;
	duration_seconds = 0.0f;
}

void state_graph::cross_fade::advance(float delta_seconds)
{
	if (active)
		elapsed_seconds += delta_seconds;
}
