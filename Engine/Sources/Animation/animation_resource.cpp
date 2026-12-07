#include <algorithm>
#include <cmath>
#include <limits>

#include "Animation/animation_resource.h"
#include "Graphics/Core/graphics_utility.h"
#include "Graphics/Core/render_data.h"
#include "Texture/texture.h"

#include "cereal/cereal.hpp"
#include "cereal/archives/binary.hpp"
#include "cereal/archives/json.hpp"
#include "cereal/types/string.hpp"
#include "cereal/types/vector.hpp"
#include "cereal/types/unordered_map.hpp"

#include "Animation/animation_data_version.h"

namespace
{
	//	サンプリングレート
	constexpr float AnimationSamplingRate = system_units::convert_fps_to_sec(1.0f);

	//	正規化フレームVMD
	constexpr float NormalizedFrameForVMD = 30.0f;

	//	MMDは1.0 == 8cm(目測)、EMOは 1.0 == 10cm なのでスケールしておく
	constexpr float ScaleFactorForMMDtoEMO = 10.0f / 8.0f;

	//	回転補正
	constexpr math::float3 RotationFactorForMMDtoEMO = { 0.0f, math::constants<float>::pi, 0.0f };
}

template<class Archive>
void animation::node::serialize(Archive& archive, int version)
{
	archive(CEREAL_NVP(time),
		CEREAL_NVP(scale),
		CEREAL_NVP(rotation),
		CEREAL_NVP(translation));
}
template<class Archive>
void animation::node_data::serialize(Archive& archive, int version)
{
	archive(CEREAL_NVP(node_name), CEREAL_NVP(nodes));
}

template<class Archive>
void animation::camera_spherical::serialize(Archive& archive, int version)
{
	archive(CEREAL_NVP(time),
		CEREAL_NVP(distance),
		CEREAL_NVP(view_angle),
		CEREAL_NVP(is_parth),
		CEREAL_NVP(focus),
		CEREAL_NVP(rotation));
}

template<>
void animation::event::get_variable<int>(int& value) const
{
	if (type != variable_type::Int)
		return;

	value = std::atoi(variable.data());
}
template<>
void animation::event::get_variable<float>(float& value) const
{
	if (type != variable_type::Float)
		return;

	value = static_cast<float>(std::atof(variable.data()));
}
template<>
void animation::event::get_variable<std::string>(std::string& value) const
{
	if (type != variable_type::String)
		return;

	value = variable;
}

template<>
void animation::event::set_variable<int>(int& value)
{
	if (type != variable_type::Int)
		return;

	variable = std::to_string(value);
}
template<>
void animation::event::set_variable<float>(float& value)
{
	if (type != variable_type::Float)
		return;

	variable = std::to_string(value);
}
template<>
void animation::event::set_variable<std::string>(std::string& value)
{
	if (type != variable_type::String)
		return;

	variable = value;
}
template<class Archive>
void animation::event::serialize(Archive& archive, int version)
{
	archive(CEREAL_NVP(time),
		CEREAL_NVP(type),
		CEREAL_NVP(function_name),
		CEREAL_NVP(variable));
}

template<class Archive>
void animation::variable::serialize(Archive& archive, int version)
{
	archive(CEREAL_NVP(time), CEREAL_NVP(buffer));
}

template<class Archive>
void animation::morph::serialize(Archive& archive, int version)
{
	archive(CEREAL_NVP(time), CEREAL_NVP(weight));
}

template<class Archive>
void animation::morph_data::serialize(Archive& archive, int version)
{
	archive(CEREAL_NVP(morph_name), CEREAL_NVP(morphs));
}

float animation::interpolation::calculate_time(float rate) const
{
	if (datas.empty() || type == types::none)
		return rate;

	if (rate <= 0.0f)
		return datas.front().y;

	if (rate >= 1.0f)
		return datas.back().y;

	UINT data_index = 0;
	for (; data_index < datas.size() - 1; ++data_index)
	{
		if (datas[data_index].x <= rate && rate < datas[data_index + 1].x)
			break;
	}
	if (data_index >= datas.size() - 1)
		return datas.back().y;

	math::float2 s = datas[data_index + 0];
	math::float2 e = datas[data_index + 1];
	switch (type)
	{
		case types::smooth:		rate = math::smoothstep(s.x, e.x, rate); break;
		case types::linear:		rate = math::linearstep(s.x, e.x, rate); break;
		case types::discrete:	rate = (rate < (e.x - FLT_EPSILON)) ? 0.0f : 1.0f; break;
	}
	return math::lerp(s.y, e.y, rate);
}

template<class Archive>
void animation::interpolation::serialize(Archive& archive, int version)
{
	archive(CEREAL_NVP(type), CEREAL_NVP(datas));
}

template<class Archive>
void animation::data::serialize(Archive& archive, int version)
{
	switch (version)
	{
		case 1:
		{
			archive(CEREAL_NVP(name),
					CEREAL_NVP(end_time),
					CEREAL_NVP(root_motion_xz),
					CEREAL_NVP(root_motion_y),
					CEREAL_NVP(root_rotation),
					CEREAL_NVP(root_motion_node_name),
					CEREAL_NVP(time_curve),
					CEREAL_NVP(nodes),
					CEREAL_NVP(camera_sphericals),
					CEREAL_NVP(events),
					CEREAL_NVP(variables),
					CEREAL_NVP(morphs));
			break;
		}
		case 2:
		{
			archive(CEREAL_NVP(name),
					CEREAL_NVP(end_time),
					CEREAL_NVP(root_motion_xz),
					CEREAL_NVP(root_motion_y),
					CEREAL_NVP(root_rotation),
					CEREAL_NVP(root_motion_node_name),
					CEREAL_NVP(time_curve),
					CEREAL_NVP(nodes),
					CEREAL_NVP(camera_sphericals),
					CEREAL_NVP(events),
					CEREAL_NVP(variables));
			break;
		}
		case 3:
		{
			archive(CEREAL_NVP(name),
					CEREAL_NVP(end_time),
					CEREAL_NVP(time_curve),

					CEREAL_NVP(root_motion_xz),
					CEREAL_NVP(root_motion_y),
					CEREAL_NVP(root_rotation),
					CEREAL_NVP(root_motion_node_name),

					CEREAL_NVP(foot_ik),
					CEREAL_NVP(hand_ik),
					CEREAL_NVP(aim_ik),

					CEREAL_NVP(nodes),
					CEREAL_NVP(camera_sphericals),
					CEREAL_NVP(events),
					CEREAL_NVP(variables));
			break;
		}
	}
}

float animation::data::calculate_time(float time) const
{
	return time_curve.calculate_time(time / end_time) * end_time;
}

bool animation::data::inner_compute_animation(animation::node& out, size_t node_index, float time) const
{
	const std::vector<animation::node>& keys = nodes[node_index].nodes;
	if (keys.empty())
		return false;

	//	timeより後ろにある最初のキー検索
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

bool animation::data::compute_animation(std::vector<animation::node>& outs, float time) const
{
	if (outs.size() < nodes.size())
		outs.resize(nodes.size());

	float current_time = calculate_time(time);
	auto outs_ptr = outs.data();
	for (size_t node_index = 0; node_index < nodes.size(); ++node_index)
	{
		auto& node = *(outs_ptr + node_index);
		if (!inner_compute_animation(node, node_index, current_time))
			continue;
	}
	return true;
}

bool animation::data::compute_animation(animation::node& out, size_t node_index, float time) const
{
	return inner_compute_animation(out, node_index, calculate_time(time));
}

bool animation::data::compute_animation(animation::camera_spherical& out, float time) const
{
	float current_time = calculate_time(time);

	size_t index = 0;
	auto data = camera_sphericals.data();
	for (; index < camera_sphericals.size() - 1; ++index)
	{
		auto& animation_1 = data[index + 0];
		auto& animation_2 = data[index + 1];
		float value = (current_time - animation_1.time) / (animation_2.time - animation_1.time);
		if (0.0f <= value && value < 1.0f)
		{
			out.distance = math::lerp(animation_1.distance, animation_2.distance, value);
			out.focus = math::lerp(math::vector3f(animation_1.focus), math::vector3f(animation_2.focus), value).to_float3();
			out.is_parth = math::lerp(animation_1.is_parth, animation_2.is_parth, value);

			const math::quaternionf quaternion1 = math::rotatorf(math::vector3f(animation_1.rotation)).to_quaternion();
			const math::quaternionf quaternion2 = math::rotatorf(math::vector3f(animation_2.rotation)).to_quaternion();
			out.rotation = math::rotatorf(math::slerp(quaternion1, quaternion2, value)).to_vector3().to_float3();
			out.view_angle = math::lerp(animation_1.view_angle, animation_2.view_angle, value);
			index = camera_sphericals.size();
			break;
		}
	}
	if (index != camera_sphericals.size() && camera_sphericals[index].time <= current_time)
	{
		out.distance = camera_sphericals[index].distance;
		out.focus = camera_sphericals[index].focus;
		out.is_parth = camera_sphericals[index].is_parth;
		out.rotation = camera_sphericals[index].rotation;
		out.view_angle = camera_sphericals[index].view_angle;
	}
	return true;
}

bool animation::data::inner_compute_animation(animation::morph& out, size_t morph_index, float time) const
{
	const std::vector<animation::morph>& keys = morphs[morph_index].morphs;
	if (keys.empty())
		return false;

	//	timeより後ろにある最初のキー検索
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

bool animation::data::compute_animation(std::vector<morph>& outs, float time) const
{
	if (outs.size() < morphs.size())
		outs.resize(morphs.size());

	float current_time = calculate_time(time);
	auto outs_ptr = outs.data();
	for (size_t morph_index = 0; morph_index < morphs.size(); ++morph_index)
	{
		auto& morph = *(outs_ptr + morph_index);
		if (!inner_compute_animation(morph, morph_index, current_time))
			continue;
	}
	return true;
}

bool animation::data::compute_animation(float time, std::string_view identifier, variable_function function) const
{
	auto it = variables.find(std::string(identifier));
	if (it == variables.end())
		return false;

	float current_time = calculate_time(time);
	size_t index = 0;
	auto data = it->second.data();
	for (; index < it->second.size() - 1; ++index)
	{
		auto& animation_1 = data[index + 0];
		auto& animation_2 = data[index + 1];
		float value = (current_time - animation_1.time) / (animation_2.time - animation_1.time);
		if (0.0f <= value && value < 1.0f)
		{
			function(value, identifier, animation_1, animation_2);
			index = variables.size();
			break;
		}
	}
	if (index != variables.size() && it->second[index].time <= current_time)
	{
		function(0.0f, identifier, it->second[index], it->second[index]);
	}
	return true;
}

bool animation::data::compute_animation(float time, variable_function function) const
{
	float current_time = calculate_time(time);

	//	登録されている物全ての処理を行う
	for (auto& it_variable : variables)
	{
		size_t index = 0;
		auto data = it_variable.second.data();
		for (; index < it_variable.second.size() - 1; ++index)
		{
			auto& animation_1 = data[index + 0];
			auto& animation_2 = data[index + 1];
			float value = (current_time - animation_1.time) / (animation_2.time - animation_1.time);
			if (0.0f <= value && value < 1.0f)
			{
				function(value, it_variable.first, animation_1, animation_2);
				index = variables.size();
				break;
			}
		}
		if (index != variables.size() && it_variable.second[index].time <= current_time)
		{
			function(0.0f, it_variable.first, it_variable.second[index], it_variable.second[index]);
		}
	}
	return true;
}

bool animation::data::call_events(math::float2 time_range, std::function<void(const event& event)> function) const
{
	float previous_time = calculate_time(time_range.x) * end_time;
	float current_time = calculate_time(time_range.y) * end_time;
	for (auto& event : events)
	{
		bool skip = !(previous_time <= event.time && event.time < current_time);
		if (current_time < previous_time)
		{
			skip = true;
			if ((previous_time <= event.time && event.time < end_time) ||
				(0.0f <= event.time && event.time < current_time))
			{
				skip = false;
			}
		}
		if (skip)
			continue;
		function(event);
	}
	return true;
}

namespace
{
	//	キー削減で残す時刻と一致とみなす誤差
	constexpr float keep_time_epsilon = 0.0001f;

	//	許容誤差で正規化
	float normalize_reduce_error(float error, float tolerance)
	{
		if (tolerance > 0.0f)
			return error / tolerance;
		return (error > 0.0f) ? (std::numeric_limits<float>::max)() : 0.0f;
	}

	//	誤差算出
	float compute_reduce_error(const animation::node& begin, const animation::node& end, const animation::node& target, const animation::reduce_tolerance& tolerance)
	{
		//	補間率算出
		const float duration = end.time - begin.time;
		const float value = (duration > 0.0f) ? (target.time - begin.time) / duration : 0.0f;

		//	姿勢算出
		const math::vector3f scale = math::lerp(math::vector3f(begin.scale), math::vector3f(end.scale), value);
		const math::quaternionf rotation = math::slerp(math::quaternionf(begin.rotation), math::quaternionf(end.rotation), value);
		const math::vector3f translation = math::lerp(math::vector3f(begin.translation), math::vector3f(end.translation), value);

		//	差分算出
		const float scale_error = (scale - math::vector3f(target.scale)).length();
		const float translation_error = (translation - math::vector3f(target.translation)).length();
		const float dot = std::fabs(rotation.dot(math::quaternionf(target.rotation)));
		const float rotation_error = math::angle::to_degree(2.0f * std::acos((std::min)(dot, 1.0f)));

		//	1 以下なら許容範囲内、1 を超えたら範囲外
		return std::max({ normalize_reduce_error(scale_error, tolerance.scale),
						  normalize_reduce_error(rotation_error, tolerance.rotation),
						  normalize_reduce_error(translation_error, tolerance.translation) });
	}
}

void animation::reduce_keys(std::vector<animation::node>& keys, const std::vector<float>& keep_times, const reduce_tolerance& tolerance)
{
	//	Ramer-Douglas-Peucker方式キー削減
	if (keys.size() <= 1)
		return;

	//	一応時間ソート
	std::stable_sort(keys.begin(), keys.end(),
		[](const animation::node& left, const animation::node& right) { return left.time < right.time; });

	//	keep_times に一致するキーは必ず残す
	std::vector<bool> forces(keys.size(), false);
	for (float keep_time : keep_times)
	{
		auto it = std::lower_bound(keys.begin(), keys.end(), keep_time - keep_time_epsilon,
			[](const animation::node& key, float time) { return key.time < time; });
		for (; it != keys.end() && it->time <= keep_time + keep_time_epsilon; ++it)
			forces[static_cast<size_t>(std::distance(keys.begin(), it))] = true;
	}

	//	両端も残す
	std::vector<bool> keeps = forces;
	keeps.front() = true;
	keeps.back() = true;

	//	残すキーで区切った区間ごとに、誤差が最大のキーを残して分割していく
	std::vector<std::pair<size_t, size_t>> segments;
	size_t segment_begin = 0;
	for (size_t index = 1; index < keys.size(); ++index)
	{
		if (!keeps[index])
			continue;
		segments.emplace_back(segment_begin, index);
		segment_begin = index;
	}
	while (!segments.empty())
	{
		const auto [begin_index, end_index] = segments.back();
		segments.pop_back();

		float max_error = 1.0f;
		size_t split_index = end_index;
		for (size_t index = begin_index + 1; index < end_index; ++index)
		{
			//	誤差が大きければ分割
			const float error = compute_reduce_error(keys[begin_index], keys[end_index], keys[index], tolerance);
			if (error > max_error)
			{
				max_error = error;
				split_index = index;
			}
		}
		if (split_index == end_index)
			continue;

		keeps[split_index] = true;
		segments.emplace_back(begin_index, split_index);
		segments.emplace_back(split_index, end_index);
	}

	std::vector<animation::node> reduced;
	for (size_t index = 0; index < keys.size(); ++index)
	{
		if (keeps[index])
			reduced.push_back(keys[index]);
	}

	//	動かないトラックは先頭キーのみにする
	if (reduced.size() == 2 && !forces.back() &&
		compute_reduce_error(reduced.front(), reduced.front(), reduced.back(), tolerance) <= 1.0f)
	{
		reduced.pop_back();
	}

	keys = std::move(reduced);
}

animation_resource::animation_resource()
: file_path()
, animations()
{
}

animation_resource::~animation_resource()
{
}

size_t animation_resource::get_index_from_name(std::string_view name) const
{
	size_t index = 0;
	for (auto& animation : animations)
	{
		if (animation.name == name)
		{
			return index;
		}
		++index;
	}
	return invalid_id;
}

bool animation_resource::add_animation_data(const animation::data& data)
{
	clips.invalidate();

	auto it = std::find_if(animations.begin(),
						animations.end(),
						[&](const animation::data& d)
						{
							return d.name == data.name;
						});
	if (it == animations.end())
	{
		animations.push_back(data);
		return true;
	}
	*it = data;	//	登録
	return true;
}

bool animation_resource::serialize(std::string_view file_path)
{
	std::ofstream ostream(file_path.data(), std::ios::binary);
	if(ostream.is_open())
	{
		cereal::BinaryOutputArchive archive(ostream);

		try
		{
			archive(CEREAL_NVP(animations));
		}
		catch (...)
		{
			DEBUG_ERROR_CATEGORY(core::logger::categorys::animation, "animation_resource serialize failed[%s]", file_path.data());
			return false;
		}

		DEBUG_LOG_CATEGORY(core::logger::categorys::animation, "animation_resource serialize successed[%s]", file_path.data());
		return true;
	}
	DEBUG_ERROR_CATEGORY(core::logger::categorys::animation, "animation_resource open failed[%s]", file_path.data());
	return false;
}

bool animation_resource::deserialize(std::string_view file_path)
{
	clips.invalidate();

	std::ifstream istream(file_path.data(), std::ios::binary);
	if(istream.is_open())
	{
		cereal::BinaryInputArchive archive(istream);

		try
		{
			archive(CEREAL_NVP(animations));
		}
		catch (...)
		{
			DEBUG_ERROR_CATEGORY(core::logger::categorys::animation, "animation_resource deserialize failed[%s]", file_path.data());
			return false;
		}

		this->file_path = file_path;
		DEBUG_LOG_CATEGORY(core::logger::categorys::animation, "animation_resource deserialize successed[%s]", file_path.data());
		return true;
	}
	DEBUG_ERROR_CATEGORY(core::logger::categorys::animation, "animation_resource open failed[%s]", file_path.data());
	return false;
}

bool animation_resource::convert_from_camera_vmd(std::string_view animation_name, const vmd_loader& loader)
{
	animation::data animation;
	animation.name = animation_name;
	animation.end_time = loader.get_end_frame() / NormalizedFrameForVMD;

	const math::matrixf rotation_matrix = math::matrixf::rotation_xyz(math::vector3f(RotationFactorForMMDtoEMO));

	auto calculate_camera_animation = [&](const vmd_loader& loader, float time)
		{
			animation::camera_spherical camera;
			camera.time = time;

			auto camera_animations = loader.get_camera();
			float frame = time * NormalizedFrameForVMD;
			size_t index = 0;
			for (; index < camera_animations.size() - 1; ++index)
			{
				auto& animation_1 = camera_animations[index + 0];
				auto& animation_2 = camera_animations[index + 1];
				float value = (frame - animation_1.frame) / (animation_2.frame - animation_1.frame);
				if (0.0f <= value && value < 1.0f)
				{
					camera.distance = math::lerp(animation_1.distance, animation_2.distance, value);
					camera.distance *= -ScaleFactorForMMDtoEMO;
					camera.focus = math::lerp(math::vector3f(animation_1.position), math::vector3f(animation_2.position), value).to_float3();
					camera.focus.x *= ScaleFactorForMMDtoEMO;
					camera.focus.y *= ScaleFactorForMMDtoEMO;
					camera.focus.z *= ScaleFactorForMMDtoEMO;
					camera.focus = math::vector3f::transform_coord(camera.focus, rotation_matrix).to_float3();

					camera.is_parth = math::lerp(animation_1.is_parth, animation_2.is_parth, value);
					camera.rotation = math::lerp(math::vector3f(animation_1.rotation), math::vector3f(animation_2.rotation), value).to_float3();

					math::matrixf rotation = math::matrixf::rotation_quaternion(math::rotatorf(math::vector3f(camera.rotation)).to_quaternion());
					rotation *= rotation_matrix;
					camera.rotation = math::rotatorf(rotation).to_vector3().to_float3();
					camera.rotation.x = -camera.rotation.x;
					camera.rotation.y = -camera.rotation.y;
					camera.rotation.z = -camera.rotation.z;

					camera.view_angle = math::angle::to_radian(static_cast<float>(math::lerp(animation_1.view_angle, animation_2.view_angle, value)));
					return camera;
				}
			}

			camera.distance = camera_animations[index].distance;
			camera.distance *= -ScaleFactorForMMDtoEMO;
			camera.focus = camera_animations[index].position;
			camera.focus.x *= ScaleFactorForMMDtoEMO;
			camera.focus.y *= ScaleFactorForMMDtoEMO;
			camera.focus.z *= ScaleFactorForMMDtoEMO;
			camera.focus = math::vector3f::transform_coord(camera.focus, rotation_matrix).to_float3();

			camera.is_parth = camera_animations[index].is_parth;
			camera.rotation = camera_animations[index].rotation;

			math::matrixf rotation = math::matrixf::rotation_quaternion(math::rotatorf(math::vector3f(camera.rotation)).to_quaternion());
			rotation *= rotation_matrix;
			camera.rotation = math::rotatorf(rotation).to_vector3().to_float3();
			camera.rotation.x = -camera.rotation.x;
			camera.rotation.y = -camera.rotation.y;
			camera.rotation.z = -camera.rotation.z;

			camera.view_angle = math::angle::to_radian(static_cast<float>(camera_animations[index].view_angle));
			return camera;
		};

	//	これデータ量増えるけど……まぁいいや
	float sampling_time = 0;
	for (sampling_time = 0; sampling_time <= animation.end_time; sampling_time += AnimationSamplingRate)
	{
		animation.camera_sphericals.emplace_back(calculate_camera_animation(loader, sampling_time));
	}
	animations.push_back(animation);
	return true;
}