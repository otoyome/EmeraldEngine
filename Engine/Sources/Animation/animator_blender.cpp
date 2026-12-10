#include "Animation/animator_blender.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <unordered_map>

animator::blender::blender(animation::target_ptr target)
: target(std::move(target))
{
	if (!this->target)
		return;

	clips = this->target->get_clips();
	if (!clips)
		return;

	//	モーフトラックはクリップごとに持っているモーフが違うので、名前で出力先を決めておく
	const std::vector<std::string>& morph_names = this->target->get_morph_names();
	std::unordered_map<core::hash_key, size_t> morph_lookup;
	morph_lookup.reserve(morph_names.size());
	for (size_t index = 0; index < morph_names.size(); ++index)
		morph_lookup.emplace(core::generate_hash(morph_names[index]), index);

	morph_slots.resize(clips->size());
	for (size_t index = 0; index < clips->size(); ++index)
	{
		const std::vector<animation::morph_data>& morph_tracks = (*clips)[index].morphs;
		std::vector<size_t>& slots = morph_slots[index];
		slots.resize(morph_tracks.size(), animation::target::invalid_index);
		for (size_t track = 0; track < morph_tracks.size(); ++track)
		{
			const auto it = morph_lookup.find(core::generate_hash(morph_tracks[track].morph_name));
			if (it != morph_lookup.end())
				slots[track] = it->second;
		}
	}
}

bool animator::blender::blend(const std::vector<clip_play>& plays, animation::pose& out)
{
	if (!target || !clips || plays.empty())
		return false;

	const std::vector<animation::node>& rest_pose = target->get_rest_pose();

	//	初期化
	animation::node zero;
	zero.scale = { 0.0f, 0.0f, 0.0f };
	zero.rotation = { 0.0f, 0.0f, 0.0f, 0.0f };
	zero.translation = { 0.0f, 0.0f, 0.0f };
	sum_pose.nodes.assign(rest_pose.size(), zero);
	sum_pose.morphs.assign(target->get_morph_names().size(), 0.0f);
	float total_weight = 0.0f;

	for (const clip_play& play : plays)
	{
		if (play.clip >= clips->size() || play.weight <= 0.0f)
			continue;
		const animation::clip& clip = (*clips)[play.clip];
		const float weight = play.weight;

		//	ノード
		sample_pose = rest_pose;
		clip.compute_animation(sample_pose, play.current_time);
		const size_t count = (std::min)(rest_pose.size(), sample_pose.size());
		for (size_t index = 0; index < count; ++index)
		{
			const animation::node& sample = sample_pose[index];
			animation::node& sum = sum_pose.nodes[index];
			sum.scale.x += sample.scale.x * weight;
			sum.scale.y += sample.scale.y * weight;
			sum.scale.z += sample.scale.z * weight;
			sum.translation.x += sample.translation.x * weight;
			sum.translation.y += sample.translation.y * weight;
			sum.translation.z += sample.translation.z * weight;

			//	q と -q は同じ回転なので、初期姿勢と同じ向きにそろえる
			const math::float4& reference = rest_pose[index].rotation;
			const float dot = sample.rotation.x * reference.x + sample.rotation.y * reference.y + sample.rotation.z * reference.z + sample.rotation.w * reference.w;
			const float signed_weight = dot < 0.0f ? -weight : weight;
			sum.rotation.x += sample.rotation.x * signed_weight;
			sum.rotation.y += sample.rotation.y * signed_weight;
			sum.rotation.z += sample.rotation.z * signed_weight;
			sum.rotation.w += sample.rotation.w * signed_weight;
		}

		//	モーフ
		const std::vector<size_t>& slots = morph_slots[play.clip];
		if (!slots.empty())
		{
			sample_morphs.assign(clip.morphs.size(), animation::morph{});
			clip.compute_animation(sample_morphs, play.current_time);
			for (size_t track = 0; track < slots.size(); ++track)
			{
				if (slots[track] < sum_pose.morphs.size())
					sum_pose.morphs[slots[track]] += sample_morphs[track].weight * weight;
			}
		}

		total_weight += weight;
	}
	if (total_weight <= 0.0f)
		return false;

	//	正規化
	const float inverse = 1.0f / total_weight;
	out.nodes.resize(rest_pose.size());
	for (size_t index = 0; index < out.nodes.size(); ++index)
	{
		const animation::node& sum = sum_pose.nodes[index];
		animation::node& result = out.nodes[index];
		result.scale = { sum.scale.x * inverse, sum.scale.y * inverse, sum.scale.z * inverse };
		result.translation = { sum.translation.x * inverse, sum.translation.y * inverse, sum.translation.z * inverse };

		const math::float4& q = sum.rotation;
		const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
		result.rotation = length > FLT_EPSILON ? math::float4(q.x / length, q.y / length, q.z / length, q.w / length) : rest_pose[index].rotation;
	}

	out.morphs.resize(sum_pose.morphs.size());
	for (size_t index = 0; index < out.morphs.size(); ++index)
		out.morphs[index] = sum_pose.morphs[index] * inverse;

	return true;
}