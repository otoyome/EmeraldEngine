#pragma	once

#include <string>
#include <string_view>
#include <vector>

struct retarget_profile;

namespace humanoid_bone_mapper
{
	//	ヒューマノイドの部位
	enum class humanoid_bone
	{
		hips, spine, chest, upper_chest, neck, head,
		left_shoulder, left_upper_arm, left_lower_arm, left_hand,
		right_shoulder, right_upper_arm, right_lower_arm, right_hand,
		left_upper_leg, left_lower_leg, left_foot, left_toes,
		right_upper_leg, right_lower_leg, right_foot, right_toes,

		left_thumb_proximal, left_thumb_intermediate, left_thumb_distal,
		left_index_proximal, left_index_intermediate, left_index_distal,
		left_middle_proximal, left_middle_intermediate, left_middle_distal,
		left_ring_proximal, left_ring_intermediate, left_ring_distal,
		left_little_proximal, left_little_intermediate, left_little_distal,

		right_thumb_proximal, right_thumb_intermediate, right_thumb_distal,
		right_index_proximal, right_index_intermediate, right_index_distal,
		right_middle_proximal, right_middle_intermediate, right_middle_distal,
		right_ring_proximal, right_ring_intermediate, right_ring_distal,
		right_little_proximal, right_little_intermediate, right_little_distal,

		count,
		invalid = count,
	};

	//	ボーン名から部位を判定
	humanoid_bone classify(std::string_view name);

	//	ソースのボーン名リストから自動設定する
	size_t auto_map(retarget_profile& profile, const std::vector<std::string>& source_names, bool is_overwrite);
}
