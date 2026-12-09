#include "Animation/animation_clip.h"
#include "Core/logger.h"

#include <algorithm>
#include <cmath>

namespace
{
	//	時間カーブ対応表
	struct time_map
	{
		std::vector<float> playback_times;	//	再生時間
		std::vector<float> key_times;		//	カーブを通したキーの時間
		bool monotonic = true;				//	キーの時間が減らないか
	};

	//	時間カーブが有効か
	bool has_time_curve(const animation::data& source)
	{
		return source.end_time > 0.0f &&
			   source.time_curve.type != animation::interpolation::types::none &&
			   !source.time_curve.datas.empty();
	}

	//	使うキーの範囲が再生範囲(0～end_time)と違うか
	bool has_key_range(const animation::data& source)
	{
		return source.end_time > 0.0f &&
			   (source.get_key_start_time() != 0.0f || source.get_key_end_time() != source.end_time);
	}

	//	再生時間からキーの時間への付け替えが必要か
	bool has_time_remap(const animation::data& source)
	{
		return ::has_time_curve(source) || ::has_key_range(source);
	}

	//	カーブをかけた時間マップ生成
	time_map make_time_map(const animation::data& source, float sampling_rate)
	{
		//	キーの時間 = キー開始時間 + カーブ(再生時間 / end_time) * (キー終了時間 - キー開始時間)
		//	カーブが無ければ再生時間に比例させる
		const bool is_time_curve = ::has_time_curve(source);
		const float key_start_time = source.get_key_start_time();
		const float key_length = source.get_key_end_time() - key_start_time;

		time_map out;
		const size_t count = (std::max)(static_cast<size_t>(std::ceil(source.end_time / sampling_rate)), static_cast<size_t>(1));
		out.playback_times.reserve(count + 1);
		out.key_times.reserve(count + 1);
		for (size_t index = 0; index <= count; ++index)
		{
			const float playback_time = (std::min)(static_cast<float>(index) * sampling_rate, source.end_time);
			const float playback_rate = playback_time / source.end_time;
			const float key_rate = is_time_curve ? source.time_curve.calculate_time(playback_rate) : playback_rate;
			const float key_time = key_start_time + key_rate * key_length;
			if (!out.key_times.empty() && key_time < out.key_times.back())
				out.monotonic = false;
			out.playback_times.push_back(playback_time);
			out.key_times.push_back(key_time);
		}
		return out;
	}

	//	キーの時間 key_time を通過する再生時間を全て集める
	void collect_playback_times(const time_map& map, float key_time, std::vector<float>& out)
	{
		out.clear();
		for (size_t index = 0; index + 1 < map.key_times.size(); ++index)
		{
			const float k0 = map.key_times[index];
			const float k1 = map.key_times[index + 1];
			const float p0 = map.playback_times[index];
			const float p1 = map.playback_times[index + 1];
			if (k0 < k1 && k0 <= key_time && key_time < k1)
				out.push_back(p0 + (p1 - p0) * (key_time - k0) / (k1 - k0));
			else if (k1 < k0 && k1 < key_time && key_time <= k0)
				out.push_back(p0 + (p1 - p0) * (k0 - key_time) / (k0 - k1));
		}
		if (!map.key_times.empty() && map.key_times.back() == key_time)
			out.push_back(map.playback_times.back());
	}

	//	キーの時間 key_time に最初に到達する再生時間
	bool find_playback_time(const time_map& map, float key_time, float& out)
	{
		std::vector<float> times;
		collect_playback_times(map, key_time, times);
		if (times.empty())
			return false;
		out = times.front();
		return true;
	}

	//	キー列を再生時間で再サンプリング
	template<class Key>
	std::vector<Key> bake_track(const std::vector<Key>& keys, const time_map& map)
	{
		//	キーが 1 つ以下なら時間に依らないのでそのまま
		if (keys.size() <= 1)
			return keys;

		std::vector<Key> out;
		out.reserve(map.playback_times.size());
		for (size_t index = 0; index < map.playback_times.size(); ++index)
		{
			const float key_time = map.key_times[index];
			if (key_time < keys.front().time)
				continue;

			Key baked = keys.front();
			animation::sample_track(keys, key_time, baked);
			baked.time = map.playback_times[index];
			out.push_back(baked);
		}
		return out;
	}

	//	キーの時間を付け替える
	template<class Key>
	std::vector<Key> warp_keys(const std::vector<Key>& keys, const time_map& map)
	{
		std::vector<Key> out;
		out.reserve(keys.size());
		for (const Key& key : keys)
		{
			float playback_time = 0.0f;
			if (!find_playback_time(map, key.time, playback_time))
				continue;
			Key warped = key;
			warped.time = playback_time;
			out.push_back(warped);
		}
		std::stable_sort(out.begin(), out.end(), [](const Key& left, const Key& right) { return left.time < right.time; });
		return out;
	}
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////
bool animation::sample_track(const std::vector<animation::node>& keys, float time, animation::node& out)
{
	if (keys.empty())
		return false;

	const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](float value, const animation::node& key) { return value < key.time; });
	if (next == keys.begin())
		return true;

	const animation::node& previous = *(next - 1);
	if (next == keys.end())
	{
		out.scale = previous.scale;
		out.rotation = previous.rotation;
		out.translation = previous.translation;
		return true;
	}

	const float value = (time - previous.time) / (next->time - previous.time);
	out.scale = math::lerp(math::vector3f(previous.scale), math::vector3f(next->scale), value).to_float3();
	out.rotation = math::slerp(math::quaternionf(previous.rotation), math::quaternionf(next->rotation), value).to_float4();
	out.translation = math::lerp(math::vector3f(previous.translation), math::vector3f(next->translation), value).to_float3();
	return true;
}

bool animation::sample_track(const std::vector<animation::morph>& keys, float time, animation::morph& out)
{
	if (keys.empty())
		return false;

	const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](float value, const animation::morph& key) { return value < key.time; });
	if (next == keys.begin())
		return true;

	const animation::morph& previous = *(next - 1);
	if (next == keys.end())
	{
		out.weight = previous.weight;
		return true;
	}

	const float value = (time - previous.time) / (next->time - previous.time);
	out.weight = math::lerp(previous.weight, next->weight, value);
	return true;
}

bool animation::sample_track(const std::vector<animation::camera_spherical>& keys, float time, animation::camera_spherical& out)
{
	if (keys.empty())
		return false;

	const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](float value, const animation::camera_spherical& key) { return value < key.time; });
	if (next == keys.begin())
		return true;

	const animation::camera_spherical& previous = *(next - 1);
	if (next == keys.end())
	{
		out.distance = previous.distance;
		out.view_angle = previous.view_angle;
		out.is_parth = previous.is_parth;
		out.focus = previous.focus;
		out.rotation = previous.rotation;
		return true;
	}

	const float value = (time - previous.time) / (next->time - previous.time);
	out.distance = math::lerp(previous.distance, next->distance, value);
	out.view_angle = math::lerp(previous.view_angle, next->view_angle, value);
	out.is_parth = previous.is_parth;
	out.focus = math::lerp(math::vector3f(previous.focus), math::vector3f(next->focus), value).to_float3();

	const math::quaternionf rotation1 = math::rotatorf(math::vector3f(previous.rotation)).to_quaternion();
	const math::quaternionf rotation2 = math::rotatorf(math::vector3f(next->rotation)).to_quaternion();
	out.rotation = math::rotatorf(math::slerp(rotation1, rotation2, value)).to_vector3().to_float3();
	return true;
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////
animation::clip::clip(const data& source, float sampling_rate)
: name(source.name)
, end_time(source.end_time)
, root_motion_xz(source.root_motion_xz)
, root_motion_y(source.root_motion_y)
, root_rotation(source.root_rotation)
, root_motion_node_name(source.root_motion_node_name)
, foot_ik(source.foot_ik)
, hand_ik(source.hand_ik)
, aim_ik(source.aim_ik)
{
	//	時間カーブが無いか、キーの範囲が再生範囲と同じ場合ならそのまま使用
	if (!::has_time_remap(source))
	{
		nodes = source.nodes;
		morphs = source.morphs;
		camera_sphericals = source.camera_sphericals;
		events = source.events;
		variables = source.variables;
		std::stable_sort(events.begin(), events.end(), [](const event& left, const event& right) { return left.time < right.time; });
		return;
	}

	//	時間テーブル生成
	const time_map map = make_time_map(source, sampling_rate);

	//	ノード/モーフ再サンプリング
	nodes.reserve(source.nodes.size());
	for (const node_data& track : source.nodes)
	{
		node_data& baked = nodes.emplace_back();
		baked.node_name = track.node_name;
		baked.nodes = bake_track(track.nodes, map);
	}
	morphs.reserve(source.morphs.size());
	for (const morph_data& track : source.morphs)
	{
		morph_data& baked = morphs.emplace_back();
		baked.morph_name = track.morph_name;
		baked.morphs = bake_track(track.morphs, map);
	}

	//	イベントは通過時間ごとに作成
	std::vector<float> times;
	for (const event& source_event : source.events)
	{
		collect_playback_times(map, source_event.time, times);
		for (float playback_time : times)
		{
			event& baked = events.emplace_back(source_event);
			baked.time = playback_time;
		}
	}
	std::stable_sort(events.begin(), events.end(), [](const event& left, const event& right) { return left.time < right.time; });

	//	カメラ/変数はキーの時間の付け替えだけ行う
	if (!map.monotonic && (!source.camera_sphericals.empty() || !source.variables.empty()))
		DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "animation clip: camera/variable keys need a monotonic time curve[%s]", source.name.c_str());
	camera_sphericals = warp_keys(source.camera_sphericals, map);
	for (const auto& [identifier, keys] : source.variables)
		variables.emplace(identifier, warp_keys(keys, map));
}

bool animation::clip::compute_animation(std::vector<animation::node>& outs, float time) const
{
	if (outs.size() < nodes.size())
		outs.resize(nodes.size());

	for (size_t node_index = 0; node_index < nodes.size(); ++node_index)
		sample_track(nodes[node_index].nodes, time, outs[node_index]);
	return true;
}

bool animation::clip::compute_animation(animation::node& out, size_t node_index, float time) const
{
	if (node_index >= nodes.size())
		return false;
	return sample_track(nodes[node_index].nodes, time, out);
}

bool animation::clip::compute_animation(std::vector<animation::morph>& outs, float time) const
{
	if (outs.size() < morphs.size())
		outs.resize(morphs.size());

	for (size_t morph_index = 0; morph_index < morphs.size(); ++morph_index)
		sample_track(morphs[morph_index].morphs, time, outs[morph_index]);
	return true;
}

bool animation::clip::compute_animation(animation::camera_spherical& out, float time) const
{
	return sample_track(camera_sphericals, time, out);
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<animation::clip_list> animation::build_clips(const std::vector<data>& sources, float sampling_rate)
{
	std::shared_ptr<clip_list> clips = std::make_shared<clip_list>();
	clips->reserve(sources.size());
	for (const data& source : sources)
		clips->emplace_back(source, sampling_rate);
	return clips;
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////
animation::clip_cache& animation::clip_cache::operator=(const clip_cache&)
{
	invalidate();
	return *this;
}

animation::clip_list_ptr animation::clip_cache::acquire(const std::vector<data>& sources) const
{
	std::scoped_lock lock(mutex);
	std::shared_ptr<clip_list> clips = cached.lock();
	if (!clips)
	{
		//	クリップ生成
		clips = build_clips(sources);
		cached = clips;
	}
	return clips;
}

void animation::clip_cache::invalidate()
{
	std::scoped_lock lock(mutex);
	cached.reset();
}

void animation::clip_cache::rebuild(const std::vector<data>& sources)
{
	std::scoped_lock lock(mutex);
	std::shared_ptr<clip_list> clips = cached.lock();
	if (!clips)
		return;

	*clips = std::move(*build_clips(sources));
}
