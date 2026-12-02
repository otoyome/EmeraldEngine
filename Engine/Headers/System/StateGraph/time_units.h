#pragma once

#include "cereal/cereal.hpp"

namespace state_graph
{
	//	ïbÉNÉâÉX
	struct seconds
	{
		float value = 0.0f;

		template<class Archive>
		void serialize(Archive& archive, int version)
		{
			archive(CEREAL_NVP(value));
		}
	};

	//	ê≥ãKâªéûä‘
	struct normalized_time
	{
		float value = 0.0f;

		template<class Archive>
		void serialize(Archive& archive, int version)
		{
			archive(CEREAL_NVP(value));
		}
	};

}	//	namespace state_graph

CEREAL_CLASS_VERSION(state_graph::seconds, 1)
CEREAL_CLASS_VERSION(state_graph::normalized_time, 1)
