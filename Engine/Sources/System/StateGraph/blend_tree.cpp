#include "System/StateGraph/blend_tree.h"

#include <algorithm>
#include <cfloat>

#include "Math/interpolation.h"

state_graph::blend_tree::blend_tree(data::blend_types type, std::string_view variable_x, std::string_view variable_y)
: type(type)
, variable_x(variable_x.empty() ? 0 : core::generate_hash(variable_x))
, variable_y(variable_y.empty() ? 0 : core::generate_hash(variable_y))
{
}

void state_graph::blend_tree::evaluate(const variable_container& variables, float weight, std::vector<blend_weight>& out) const
{
	if (points.empty() || weight <= 0.0f)
		return;

	const float* x = variables.get<float>(variable_x);
	const float* y = variables.get<float>(variable_y);

	//	各ポイントごとの影響度を算出
	std::vector<float> weights;
	compute_weights(x ? *x : 0.0f, y ? *y : 0.0f, weights);

	//	影響度のあるポイントのみ渡す
	for (size_t index = 0; index < points.size(); ++index)
	{
		const float point_weight = weights[index] * weight;
		if (point_weight <= 0.0f)
			continue;

		out.push_back({ points[index].name, point_weight });
	}
}

void state_graph::blend_tree::compute_weights(float x, float y, std::vector<float>& weights) const
{
	weights.assign(points.size(), 0.0f);
	if (points.empty())
		return;

	switch (type)
	{
		case data::blend_types::dimension1:
		{
			compute_weights_1d(x, weights);
			break;
		}
		case data::blend_types::dimension2:
		{
			compute_weights_2d(x, y, weights);
			break;
		}
	}
}

void state_graph::blend_tree::compute_weights_1d(float value, std::vector<float>& weights) const
{
	//	value を挟む 2 つのポイントを探す
	size_t lower = points.size();
	size_t upper = points.size();
	for (size_t index = 0; index < points.size(); ++index)
	{
		const float position = points[index].position.x;
		if (position <= value && (lower == points.size() || position > points[lower].position.x))
			lower = index;
		if (position >= value && (upper == points.size() || position < points[upper].position.x))
			upper = index;
	}

	//	範囲外なら端のポイントだけ
	if (lower == points.size())
	{
		weights[upper] = 1.0f;
		return;
	}
	if (upper == points.size() || lower == upper)
	{
		weights[lower] = 1.0f;
		return;
	}

	//	2 つのポイントの間を線形補間
	const float range = points[upper].position.x - points[lower].position.x;
	const float ratio = range > FLT_EPSILON ? (value - points[lower].position.x) / range : 0.0f;
	weights[lower] = 1.0f - ratio;
	weights[upper] = ratio;
}

void state_graph::blend_tree::compute_weights_2d(float x, float y, std::vector<float>& weights) const
{
	//	gradient_band補間にかけて全影響度を算出
	std::vector<math::float2> positions;
	positions.reserve(points.size());
	for (const point& source : points)
		positions.push_back(source.position);
	math::gradient_band(math::float2{ x, y }, positions, weights);
}
