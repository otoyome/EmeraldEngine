#include "Animation/animator_instance.h"
#include "Core/logger.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace animator
{
	//	イベントテーブル
	struct event_table
	{
		struct entry
		{
			std::uint64_t id = 0;
			event_handler handler;
			bool alive = true;
		};

		std::unordered_map<core::hash_key, std::vector<std::shared_ptr<entry>>> handlers;
		std::uint64_t next_id = 1;
	};

}	//	namespace animator

/////////////////////////////////////////////////////////////////////////////////////////////////////////
animator::event_listener::event_listener(std::weak_ptr<event_table> table, core::hash_key name, std::uint64_t id)
: table(std::move(table))
, name(name)
, id(id)
{
}

animator::event_listener::event_listener(event_listener&& other) noexcept
: table(std::move(other.table))
, name(other.name)
, id(other.id)
{
	other.table.reset();
	other.name = 0;
	other.id = 0;
}

animator::event_listener& animator::event_listener::operator=(event_listener&& other) noexcept
{
	if (this != &other)
	{
		remove();
		table = std::move(other.table);
		name = other.name;
		id = other.id;
		other.table.reset();
		other.name = 0;
		other.id = 0;
	}
	return *this;
}

animator::event_listener::~event_listener()
{
	remove();
}

void animator::event_listener::remove()
{
	//	テーブルから除外
	if (const std::shared_ptr<event_table> locked = table.lock())
	{
		const auto it = locked->handlers.find(name);
		if (it != locked->handlers.end())
		{
			auto& entries = it->second;
			for (auto entry = entries.begin(); entry != entries.end(); ++entry)
			{
				if ((*entry)->id != id)
					continue;
				(*entry)->alive = false;
				entries.erase(entry);
				break;
			}
		}
	}
	table.reset();
	name = 0;
	id = 0;
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////
animator::animation_state_node::animation_state_node(const instance& owner, size_t clip, bool loop)
: owner(owner)
, clip(clip)
, loop(loop)
{
}

float animator::animation_state_node::compute_clip_time(double normalized, float end_time) const
{
	if (end_time <= 0.0f)
		return 0.0f;

	const double rate = loop ? normalized - std::floor(normalized) : std::clamp(normalized, 0.0, 1.0);
	return static_cast<float>(rate * end_time);
}

state_graph::seconds animator::animation_state_node::compute_length_seconds(const state_graph::active_state& state) const
{
	//	ブレンドツリーがあれば、各クリップの長さの平均を撮る
	if (get_blend_tree())
		return state_graph::state_node::compute_length_seconds(state);

	const animation::clip* clip_data = owner.get_clip(clip);
	return { clip_data ? clip_data->end_time : 0.0f };
}

state_graph::seconds animator::animation_state_node::compute_child_length_seconds(std::string_view child_name) const
{
	const animation::clip* clip_data = owner.get_clip(owner.find_clip(child_name));
	return { clip_data ? clip_data->end_time : 0.0f };
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////
animator::instance::instance(animation::target_ptr target)
: target(std::move(target))
, event_handlers(std::make_shared<event_table>())
{
	if (!this->target)
		return;

	//	実行用アニメーションクリップ取得
	clips = this->target->get_clips();
	if (!clips)
		return;

	//	モーフ名の検索用参照テーブル構築
	const std::vector<std::string>& morph_names = this->target->get_morph_names();
	std::unordered_map<core::hash_key, size_t> morph_lookup;
	morph_lookup.reserve(morph_names.size());
	for (size_t index = 0; index < morph_names.size(); ++index)
		morph_lookup.emplace(core::generate_hash(morph_names[index]), index);

	morph_slots.resize(clips->size());
	clip_events.resize(clips->size());
	for (size_t index = 0; index < clips->size(); ++index)
	{
		const animation::clip& clip = (*clips)[index];

		//	クリップ名の検索表
		clip_lookup.emplace(core::generate_hash(clip.name), index);

		//	モーフトラックはクリップごとに持っているモーフが違うので、名前で出力先を決めておく
		const std::vector<animation::morph_data>& morph_tracks = clip.morphs;
		std::vector<size_t>& slots = morph_slots[index];
		slots.resize(morph_tracks.size(), animation::target::invalid_index);
		for (size_t track = 0; track < morph_tracks.size(); ++track)
		{
			const auto it = morph_lookup.find(core::generate_hash(morph_tracks[track].morph_name));
			if (it != morph_lookup.end())
				slots[track] = it->second;
		}

		//	イベントは正規化位置に直しておく
		std::vector<event_entry>& entries = clip_events[index];
		for (const animation::event& event : clip.events)
		{
			if (event.function_name.empty())
				continue;

			const double phase = clip.end_time > 0.0f ? static_cast<double>(event.time) / clip.end_time : 0.0;
			entries.push_back({ core::generate_hash(event.function_name), phase, &event });
		}
	}

	//	ルートモーションのノードを名前で引いておく
	const std::vector<std::string>& node_names = this->target->get_node_names();
	root_nodes.assign(clips->size(), animation::target::invalid_index);
	for (size_t index = 0; index < clips->size(); ++index)
	{
		const animation::clip& clip = (*clips)[index];
		if (!clip.root_motion_xz && !clip.root_motion_y && !clip.root_rotation)
			continue;
		const auto it = std::find(node_names.begin(), node_names.end(), clip.root_motion_node_name);
		if (it != node_names.end())
			root_nodes[index] = static_cast<size_t>(std::distance(node_names.begin(), it));
	}

	//	グローバル行列を求める
	const std::vector<size_t>& parent_indices = this->target->get_parent_indices();
	const std::vector<animation::node>& initial_pose = this->target->get_rest_pose();
	root_spaces.assign(clips->size(), root_space{});
	for (size_t index = 0; index < root_nodes.size(); ++index)
	{
		const size_t node_index = root_nodes[index];
		if (node_index >= parent_indices.size())
			continue;

		math::matrixf parent_transform;
		size_t parent = parent_indices[node_index];
		while (parent < initial_pose.size())
		{
			const animation::node& node = initial_pose[parent];
			parent_transform = parent_transform * math::matrixf::affine_transformation(node.scale, math::quaternionf(node.rotation), node.translation);
			parent = parent < parent_indices.size() ? parent_indices[parent] : animation::target::invalid_index;
		}
		root_spaces[index] = { parent_transform, parent_transform.inverted() };
	}
}

animator::instance::~instance()
{
}

bool animator::instance::build(animator_resource_ptr source)
{
	this->source = std::move(source);
	if (!this->source)
	{
		clear();
		return false;
	}
	return build(this->source->get_data());
}

bool animator::instance::build(const data& source)
{
	building_animations = &source.animations;
	const bool result = state_graph::graph::build(source.graph);
	building_animations = nullptr;
	return result;
}

bool animator::instance::evaluate(animation::pose& out) const
{
	const state_graph::layer* layer = get_layer(0);
	if (!target || !layer || layer->get_active_states().empty())
		return false;

	const std::vector<animation::node>& rest_pose = target->get_rest_pose();

	//	初期化
	animation::node zero;
	zero.scale = { 0.0f, 0.0f, 0.0f };
	zero.rotation = { 0.0f, 0.0f, 0.0f, 0.0f };
	zero.translation = { 0.0f, 0.0f, 0.0f };
	blend_pose.nodes.assign(rest_pose.size(), zero);
	blend_pose.morphs.assign(target->get_morph_names().size(), 0.0f);
	total_weight = 0.0f;
	root_translation_sum = { 0.0f, 0.0f, 0.0f };
	root_rotation_sum = { 0.0f, 0.0f, 0.0f, 0.0f };
	root_node_weight = 0.0f;
	root_node = animation::target::invalid_index;

	//	再生中のステート処理
	for (const state_graph::active_state& active : layer->get_active_states())
	{
		if (active.weight <= 0.0f)
			continue;

		//	ブレンド処理
		const animation_state_node& state = static_cast<const animation_state_node&>(*active.node);
		if (state.get_blend_tree())
		{
			//	ブレンドツリーの分クリップを処理して蓄積
			for (const state_graph::blend_weight& child : active.blend_weights)
				accumulate(find_clip(child.name), active.weight * child.weight, active.clock, state);
		}
		else
		{
			//	クリップ名から蓄積
			accumulate(state.get_clip(), active.weight, active.clock, state);
		}
	}
	if (total_weight <= 0.0f)
		return false;

	//	正規化
	const float inverse = 1.0f / total_weight;
	out.nodes.resize(rest_pose.size());
	for (size_t index = 0; index < out.nodes.size(); ++index)
	{
		const animation::node& sum = blend_pose.nodes[index];
		animation::node& result = out.nodes[index];
		result.scale = { sum.scale.x * inverse, sum.scale.y * inverse, sum.scale.z * inverse };
		result.translation = { sum.translation.x * inverse, sum.translation.y * inverse, sum.translation.z * inverse };

		const math::float4& q = sum.rotation;
		const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
		result.rotation = length > FLT_EPSILON ? math::float4(q.x / length, q.y / length, q.z / length, q.w / length) : rest_pose[index].rotation;
	}

	out.morphs.resize(blend_pose.morphs.size());
	for (size_t index = 0; index < out.morphs.size(); ++index)
		out.morphs[index] = blend_pose.morphs[index] * inverse;

	//	ルートモーションも姿勢と同じく正規化
	out.root = {};
	if (root_node != animation::target::invalid_index)
	{
		out.root.node = root_node;
		out.root.translation = { root_translation_sum.x * inverse, root_translation_sum.y * inverse, root_translation_sum.z * inverse };
		const math::float4& q = root_rotation_sum;
		const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
		out.root.rotation = length > FLT_EPSILON ? math::float4(q.x / length, q.y / length, q.z / length, q.w / length) : math::float4(0.0f, 0.0f, 0.0f, 1.0f);
	}

	return true;
}

size_t animator::instance::find_clip(std::string_view name) const
{
	const auto it = clip_lookup.find(core::generate_hash(name));
	return it != clip_lookup.end() ? it->second : animation::target::invalid_index;
}

animator::event_listener animator::instance::listen_event(std::string_view function_name, event_handler handler)
{
	if (function_name.empty() || !handler)
		return {};

	const core::hash_key key = core::generate_hash(function_name);
	std::shared_ptr<event_table::entry> entry = std::make_shared<event_table::entry>();
	entry->id = event_handlers->next_id++;
	entry->handler = std::move(handler);
	event_handlers->handlers[key].emplace_back(entry);
	return event_listener(event_handlers, key, entry->id);
}

const animation::clip* animator::instance::get_clip(size_t index) const
{
	if (!clips || index >= clips->size())
		return nullptr;

	return &(*clips)[index];
}

std::shared_ptr<state_graph::state_node> animator::instance::create_state_node(state_graph::data::id state_index, const state_graph::data::state& source)
{
	data::animation setting;
	if (building_animations && state_index < building_animations->size())
		setting = (*building_animations)[state_index];

	const size_t clip = setting.clip.empty() ? animation::target::invalid_index : find_clip(setting.clip);
	if (!setting.clip.empty() && clip == animation::target::invalid_index)
		DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "animator: clip not found[%s]", setting.clip.c_str());

	return std::make_shared<animation_state_node>(*this, clip, setting.loop);
}

void animator::instance::on_state_advanced(const state_graph::layer& source_layer, const state_graph::active_state& state)
{
	if (event_handlers->handlers.empty())
		return;

	const animation_state_node& source_state = static_cast<const animation_state_node&>(*state.node);

	//	ブレンドツリーは一番重いクリップのイベントだけ処理
	//	@remainder	この辺りもうすこし検証が必要
	size_t clip_index = source_state.get_clip();
	float clip_weight = 1.0f;
	if (source_state.get_blend_tree())
	{
		const state_graph::blend_weight* strongest = nullptr;
		for (const state_graph::blend_weight& child : state.blend_weights)
		{
			if (!strongest || child.weight > strongest->weight)
				strongest = &child;
		}
		if (!strongest || strongest->weight <= 0.0f)
			return;
		clip_index = find_clip(strongest->name);
		clip_weight = strongest->weight;
	}
	if (clip_index >= clip_events.size())
		return;

	//	通過イベントの処理
	for (const event_entry& entry : clip_events[clip_index])
	{
		if (!state.clock.has_passed(entry.phase, source_state.is_loop()))
			continue;

		const auto it = event_handlers->handlers.find(entry.name);
		if (it == event_handlers->handlers.end() || it->second.empty())
			continue;

		const std::vector<std::shared_ptr<event_table::entry>> receivers = it->second;
		const event_args args{ *this, source_layer, source_state, state, *entry.source, clip_index, clip_weight };
		for (const auto& receiver : receivers)
		{
			if (receiver->alive)
				receiver->handler(args);
		}
	}
}

void animator::instance::accumulate(size_t clip_index, float weight, const state_graph::state_clock& clock, const animation_state_node& state) const
{
	const animation::clip* clip = get_clip(clip_index);
	if (!clip || weight <= 0.0f)
		return;

	const float time = std::clamp(state.compute_clip_time(clock.get_normalized_time(), clip->end_time), 0.0f, (std::max)(clip->end_time, 0.0f));

	//	ノード
	const std::vector<animation::node>& rest_pose = target->get_rest_pose();
	sample_pose = rest_pose;
	clip->compute_animation(sample_pose, time);

	//	ルートモーション
	const size_t root_index = clip_index < root_nodes.size() ? root_nodes[clip_index] : animation::target::invalid_index;
	if (root_index < sample_pose.size())
		accumulate_root_motion(*clip, root_index, root_spaces[clip_index], weight, clock, state);

	const size_t count = (std::min)(rest_pose.size(), sample_pose.size());
	for (size_t index = 0; index < count; ++index)
	{
		const animation::node& sample = sample_pose[index];
		animation::node& sum = blend_pose.nodes[index];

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
	const std::vector<size_t>& slots = morph_slots[clip_index];
	if (!slots.empty())
	{
		sample_morphs.assign(clip->morphs.size(), animation::morph{});
		clip->compute_animation(sample_morphs, time);

		for (size_t track = 0; track < slots.size(); ++track)
		{
			if (slots[track] < blend_pose.morphs.size())
				blend_pose.morphs[slots[track]] += sample_morphs[track].weight * weight;
		}
	}

	total_weight += weight;
}

void animator::instance::accumulate_root_motion(const animation::clip& clip, size_t node_index, const root_space& space, float weight, const state_graph::state_clock& clock, const animation_state_node& state) const
{
	const std::vector<animation::node>& rest_pose = target->get_rest_pose();
	const auto sample = [&](float time)
	{
		animation::node out = rest_pose[node_index];
		clip.compute_animation(out, node_index, time);
		return out;
	};
	const auto sub = [](const math::float3& a, const math::float3& b) { return math::float3{ a.x - b.x, a.y - b.y, a.z - b.z }; };

	//	前回のクリップ内の時間と、ループで先頭に戻った回数
	const double previous_normalized = clock.get_previous_normalized_time();
	const double current_normalized = clock.get_normalized_time();
	const float previous_time = std::clamp(state.compute_clip_time(previous_normalized, clip.end_time), 0.0f, (std::max)(clip.end_time, 0.0f));
	const int loops = state.is_loop() ? static_cast<int>(std::floor(current_normalized) - std::floor(previous_normalized)) : 0;

	const animation::node begin = sample(0.0f);
	const animation::node previous = sample(previous_time);
	const animation::node current = sample_pose[node_index];

	//	差分
	math::float3 translation;
	math::quaternionf rotation;
	if (loops <= 0)
	{
		translation = sub(current.translation, previous.translation);
		rotation = math::quaternionf(current.rotation) * math::quaternionf(previous.rotation).inverted();
	}
	else
	{
		const animation::node end = sample(clip.end_time);
		const math::float3 lap = sub(end.translation, begin.translation);
		const math::float3 head = sub(end.translation, previous.translation);
		const math::float3 tail = sub(current.translation, begin.translation);
		const float laps = static_cast<float>(loops - 1);
		translation = math::float3{ head.x + lap.x * laps + tail.x, head.y + lap.y * laps + tail.y, head.z + lap.z * laps + tail.z };

		const math::quaternionf lap_rotation = math::quaternionf(end.rotation) * math::quaternionf(begin.rotation).inverted();
		rotation = math::quaternionf(end.rotation) * math::quaternionf(previous.rotation).inverted();
		for (int lap_index = 1; lap_index < loops; ++lap_index)
			rotation *= lap_rotation;
		rotation *= math::quaternionf(current.rotation) * math::quaternionf(begin.rotation).inverted();
	}

	//	親のグローバル空間に直してから使わない成分を消す
	math::vector3f global_translation = math::vector3f::transform_normal(math::vector3f(translation), space.parent);
	if (!clip.root_motion_xz)
	{
		global_translation.x = 0.0f;
		global_translation.z = 0.0f;
	}
	if (!clip.root_motion_y)
	{
		global_translation.y = 0.0f;
	}
	translation = global_translation.to_float3();
	const math::float4 rotation_value = clip.root_rotation ? rotation.to_float4() : math::float4(0.0f, 0.0f, 0.0f, 1.0f);

	//	姿勢から取り出した分もグローバル空間で消す
	animation::node& stripped = sample_pose[node_index];
	{
		math::vector3f global_position = math::vector3f::transform(math::vector3f(stripped.translation), space.parent).to_vector3();
		if (clip.root_motion_xz)
		{
			global_position.x = 0.0f;
			global_position.z = 0.0f;
		}
		if (clip.root_motion_y)
		{
			global_position.y = 0.0f;
		}
		stripped.translation = math::vector3f::transform(global_position, space.inverse_parent).to_vector3().to_float3();
	}
	if (clip.root_rotation)
	{
		stripped.rotation = begin.rotation;
	}

	//	重みを掛けて積む
	root_translation_sum.x += translation.x * weight;
	root_translation_sum.y += translation.y * weight;
	root_translation_sum.z += translation.z * weight;
	const float sign = rotation_value.w < 0.0f ? -weight : weight;	//	正にそろえる
	root_rotation_sum.x += rotation_value.x * sign;
	root_rotation_sum.y += rotation_value.y * sign;
	root_rotation_sum.z += rotation_value.z * sign;
	root_rotation_sum.w += rotation_value.w * sign;
	if (weight > root_node_weight)
	{
		root_node_weight = weight;
		root_node = node_index;
	}
}

#if defined(USE_IMGUI)
namespace
{
	std::mutex debug_mutex;								//	登録表の排他
	std::vector<animator::debug_entry> debug_entries;	//	登録表
}

void animator::register_debug_instance(const instance_ptr& target, std::string_view name)
{
	if (!target)
		return;
	std::scoped_lock lock(debug_mutex);
	debug_entries.push_back({ target, std::string(name) });
}

std::vector<animator::debug_entry> animator::collect_debug_instances(const animator_resource_ptr& source)
{
	std::scoped_lock lock(debug_mutex);
	std::erase_if(debug_entries, [](const debug_entry& entry) { return entry.target.expired(); });

	std::vector<debug_entry> out;
	for (const debug_entry& entry : debug_entries)
	{
		const instance_ptr locked = entry.target.lock();
		if (locked && locked->get_animator_resource() == source)
			out.push_back(entry);
	}
	return out;
}
#endif	//	defined(USE_IMGUI)
