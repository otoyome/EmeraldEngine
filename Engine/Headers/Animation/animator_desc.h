#pragma once

#include <string>
#include <vector>

#include "System/StateGraph/desc.h"
#include "cereal/cereal.hpp"
#include "cereal/types/string.hpp"
#include "cereal/types/vector.hpp"

namespace animator
{
	//	アニメーター情報
	struct data
	{
		//	ステートの再生設定
		struct animation
		{
			std::string clip;	//	再生するアニメーション名
			bool loop = true;	//	ループ再生フラグ

			template<class Archive>
			void serialize(Archive& archive, int version)
			{
				archive(CEREAL_NVP(clip),
						CEREAL_NVP(loop));
			}
		};

		state_graph::data graph;			//	ステートグラフ
		std::vector<animation> animations;	//	ステートごとの再生設定

		template<class Archive>
		void serialize(Archive& archive, int version)
		{
			archive(CEREAL_NVP(graph),
					CEREAL_NVP(animations));
		}
	};

}	//	namespace animator

CEREAL_CLASS_VERSION(animator::data::animation, 1)
CEREAL_CLASS_VERSION(animator::data, 1)