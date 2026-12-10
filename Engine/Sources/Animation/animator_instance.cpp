#include "Animation/animator_instance.h"
#include "Core/logger.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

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
animator::instance::instance(animation::clip_list_ptr clips)
: clips(std::move(clips))
{
	if (!this->clips)
		return;

	//	クリップ名の検索表
	for (size_t index = 0; index < this->clips->size(); ++index)
		clip_lookup.emplace(core::generate_hash((*this->clips)[index].name), index);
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

void animator::instance::collect_clip_plays(std::vector<clip_play>& out) const
{
	out.clear();
	const state_graph::layer* layer = get_layer(0);
	if (!layer)
		return;

	float total_weight = 0.0f;
	size_t state_index = 0;
	for (const state_graph::active_state& active : layer->get_active_states())
	{
		const size_t current_state = state_index++;
		if (active.weight <= 0.0f)
			continue;

		const animation_state_node& state = static_cast<const animation_state_node&>(*active.node);
		const auto add = [&](size_t clip_index, float weight)
		{
			const animation::clip* clip = get_clip(clip_index);
			if (!clip || weight <= 0.0f)
				return;

			const auto clip_time = [&](double normalized) { return std::clamp(state.compute_clip_time(normalized, clip->end_time), 0.0f, (std::max)(clip->end_time, 0.0f)); };
			const double previous_normalized = active.clock.get_previous_normalized_time();
			const double current_normalized = active.clock.get_normalized_time();

			clip_play& play = out.emplace_back();
			play.clip = clip_index;
			play.weight = weight;
			play.previous_time = clip_time(previous_normalized);
			play.current_time = clip_time(current_normalized);
			play.loops = state.is_loop() ? static_cast<int>(std::floor(current_normalized) - std::floor(previous_normalized)) : 0;
			play.state = current_state;
			total_weight += weight;
		};

		//	ブレンドツリーは子のクリップごとに分ける
		if (state.get_blend_tree())
		{
			for (const state_graph::blend_weight& child : active.blend_weights)
				add(find_clip(child.name), active.weight * child.weight);
		}
		else
		{
			add(state.get_clip(), active.weight);
		}
	}

	//	正規化
	if (total_weight <= 0.0f)
	{
		out.clear();
		return;
	}
	for (clip_play& play : out)
		play.weight /= total_weight;
}

size_t animator::instance::find_clip(std::string_view name) const
{
	const auto it = clip_lookup.find(core::generate_hash(name));
	return it != clip_lookup.end() ? it->second : animation::target::invalid_index;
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
