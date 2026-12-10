#include "Animation/animator_events.h"

#include <unordered_map>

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
animator::event_dispatcher::event_dispatcher()
: table(std::make_shared<event_table>())
{
}

animator::event_listener animator::event_dispatcher::listen(std::string_view function_name, event_handler handler)
{
	if (function_name.empty() || !handler)
		return {};

	const core::hash_key key = core::generate_hash(function_name);
	std::shared_ptr<event_table::entry> entry = std::make_shared<event_table::entry>();
	entry->id = table->next_id++;
	entry->handler = std::move(handler);
	table->handlers[key].emplace_back(entry);
	return event_listener(table, key, entry->id);
}

bool animator::event_dispatcher::has_passed(const clip_play& play, float event_time, float end_time)
{
	const float previous = play.previous_time;
	const float current = play.current_time;

	//	@tool	1周以上回った
	if (play.loops >= 2)
		return true;

	//	@tool	先頭に戻った(前回→終端 + 先頭→今回)
	if (play.loops == 1)
		return previous <= event_time || event_time < current;

	//	@tool	順再生(ループしないクリップは終端で止まるので、終端に着いた時は終端のイベントも通過とする)
	if (current > previous)
		return (previous <= event_time && event_time < current) || (current >= end_time && event_time >= end_time);

	return false;
}

void animator::event_dispatcher::dispatch(const animation::clip_list& clips, const std::vector<clip_play>& plays) const
{
	if (table->handlers.empty())
		return;

	//	@tool	ステートごとに一番重いクリップを選ぶ
	//	@remainder	この辺りもうすこし検証が必要
	for (size_t index = 0; index < plays.size(); ++index)
	{
		const clip_play& play = plays[index];
		bool strongest = play.clip < clips.size();
		for (size_t other = 0; strongest && other < plays.size(); ++other)
		{
			if (other != index && plays[other].state == play.state && plays[other].weight > play.weight)
				strongest = false;
		}
		if (!strongest)
			continue;

		//	@tool	通過イベントの処理
		const animation::clip& clip = clips[play.clip];
		for (const animation::event& event : clip.events)
		{
			if (event.function_name.empty())
				continue;

			if (!has_passed(play, event.time, clip.end_time))
				continue;

			const auto it = table->handlers.find(core::generate_hash(event.function_name));
			if (it == table->handlers.end() || it->second.empty())
				continue;

			const std::vector<std::shared_ptr<event_table::entry>> receivers = it->second;
			const event_args args{ clip, play.clip, play.weight, event };
			for (const auto& receiver : receivers)
			{
				if (receiver->alive)
					receiver->handler(args);
			}
		}
	}
}