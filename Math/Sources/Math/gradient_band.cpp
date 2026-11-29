#include "Math/gradient_band.h"

#include <algorithm>
#include <cassert>
#include <cfloat>

void math::gradient_band(const float2& sample, std::span<const float2> positions, std::span<float> weights)
{
	const size_t count = positions.size();
	assert(weights.size() >= count);
	if (count == 0)
		return;

	//	自分と他のポイントとサンプルから各影響度を求める
	float total = 0.0f;
	for (size_t i = 0; i < count; ++i)
	{
		const float px = sample.x - positions[i].x;
		const float py = sample.y - positions[i].y;

		float influence = 1.0f;
		for (size_t j = 0; j < count; ++j)
		{
			if (i == j)
				continue;

			const float dx = positions[j].x - positions[i].x;
			const float dy = positions[j].y - positions[i].y;
			const float length_squared = dx * dx + dy * dy;
			if (length_squared <= FLT_EPSILON)
				continue;

			//	一番近い物をサンプル
			influence = std::min(influence, 1.0f - (px * dx + py * dy) / length_squared);
		}

		weights[i] = std::max(influence, 0.0f);
		total += weights[i];
	}

	//	正規化
	if (total > FLT_EPSILON)
	{
		for (size_t i = 0; i < count; ++i)
			weights[i] /= total;
		return;
	}

	//	無い場合は一番近いポイントを探す
	size_t nearest = 0;
	float nearest_distance = FLT_MAX;
	for (size_t i = 0; i < count; ++i)
	{
		const float dx = sample.x - positions[i].x;
		const float dy = sample.y - positions[i].y;
		const float distance = dx * dx + dy * dy;
		if (distance < nearest_distance)
		{
			nearest_distance = distance;
			nearest = i;
		}
	}
	std::fill(weights.begin(), weights.begin() + count, 0.0f);
	weights[nearest] = 1.0f;
}
