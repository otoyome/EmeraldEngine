#pragma	once

#include "Model/data_converter.h"

#if defined(USE_IMGUI)
namespace data_converter
{
	namespace retarget
	{
		//	出力先/元ノード番号リスト
		using node_pair_list = std::vector<std::pair<size_t, size_t>>;

		//	ノード対応表を作成
		node_pair_list compute_node_list(model_instance& source_model_instance, model_instance& dest_model_instance, const retarget_profile& retarget_profile);

		//	ローカル姿勢差分によるリターゲット
		bool normal_retarget(animation_resource& animation_resource,
							 model_instance& source_model_instance,
							 model_instance& dest_model_instance,
							 size_t source_animation_index,
							 const node_pair_list& retarget_node_indices,
							 const retarget_profile& profile);

		//	グローバル回転差分によるリターゲット
		bool global_retarget(animation_resource& animation_resource,
							 model_instance& source_model_instance,
							 model_instance& dest_model_instance,
							 size_t source_animation_index,
							 const node_pair_list& retarget_node_indices,
							 const retarget_profile& profile);
	}	//	namespace retarget
}	//	namespace data_converter
#endif	//	defined(USE_IMGUI)
