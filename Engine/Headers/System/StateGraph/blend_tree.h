#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "Math/element.h"
#include "System/StateGraph/desc.h"
#include "System/StateGraph/variable_container.h"

namespace state_graph
{
	//	ブレンドウェイト
	struct blend_weight
	{
		std::string_view name;
		float weight = 0.0f;
	};

	//	ブレンドツリー
	class blend_tree
	{
	public:
		//	ブレンドポイント
		struct point
		{
			std::string name;						//	名前
			math::float2 position = { 0.0f, 0.0f };	//	座標
		};

	public:
		const std::vector<point>& get_points() const { return points; }

	public:
		blend_tree(data::blend_types type, std::string_view variable_x, std::string_view variable_y);

		//	各影響度算出
		void evaluate(const variable_container& variables, float weight, std::vector<blend_weight>& out) const;

		//	ブレンドポイント追加
		void add_point(const point& source) { points.emplace_back(source); }

	public:
		//	このブレンドツリーの影響度計算
		void compute_weights(float x, float y, std::vector<float>& weights) const;

	private:
		void compute_weights_1d(float value, std::vector<float>& weights) const;
		void compute_weights_2d(float x, float y, std::vector<float>& weights) const;

	private:
		data::blend_types type;			//	ブレンド軸数
		core::hash_key variable_x = 0;	//	X軸の変数名
		core::hash_key variable_y = 0;	//	Y軸の変数名
		std::vector<point> points;		//	ブレンドポイント
	};

}	//	namespace state_graph
