#pragma once

#include <span>

#include "Math/element.h"

namespace math
{
	//	Gradient Band 補間
	//	sample		: 評価座標
	//	positions	: ポイントの座標
	//	weights		: ポイント毎の影響度を算出
	void gradient_band(const float2& sample, std::span<const float2> positions, std::span<float> weights);

}	//	namespace math
