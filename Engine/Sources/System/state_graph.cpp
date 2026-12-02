#include "System/state_graph.h"
#include "system/misc.h"

#include <unordered_map>

namespace state_graph
{
	//	通知テーブル
	struct notify_table
	{
		struct entry
		{
			std::uint64_t id = 0;
			notify_handler handler;
			bool alive = true;
		};

		std::unordered_map<core::hash_key, std::vector<std::shared_ptr<entry>>> handlers;
		std::uint64_t next_id = 1;
	};

	/////////////////////////////////////////////////////////////////////////////////////////////////////////
	notify_listener::notify_listener(std::weak_ptr<notify_table> table, core::hash_key notify, std::uint64_t id)
	: table(std::move(table))
	, notify(notify)
	, id(id)
	{
	}

	notify_listener::notify_listener(notify_listener&& other) noexcept
	: table(std::move(other.table))
	, notify(other.notify)
	, id(other.id)
	{
		other.table.reset();
		other.notify = 0;
		other.id = 0;
	}

	notify_listener& notify_listener::operator=(notify_listener&& other) noexcept
	{
		if (this != &other)
		{
			remove();
			table = std::move(other.table);
			notify = other.notify;
			id = other.id;
			other.table.reset();
			other.notify = 0;
			other.id = 0;
		}
		return *this;
	}

	notify_listener::~notify_listener()
	{
		remove();
	}

	void notify_listener::remove()
	{
		//	リスナーをテーブルから除外
		if (const std::shared_ptr<notify_table> locked = table.lock())
		{
			const auto it = locked->handlers.find(notify);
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
		notify = 0;
		id = 0;
	}

	/////////////////////////////////////////////////////////////////////////////////////////////////////////
	graph::graph()
	: notifies(std::make_shared<notify_table>())
	{
	}

	graph::~graph()
	{
		clear();
	}

	void graph::update(float elapsed_time)
	{
		//	ステート変更リクエスト反映
		for (auto& target : layers)
			target->apply_request();

		//	更新
		for (auto& target : layers)
			target->update(elapsed_time);

		//	全レイヤーの判定が終わってから、使われたトリガーを下ろす
		for (core::hash_key key : consumed_triggers)
			variables.reset_trigger(key);
		consumed_triggers.clear();
	}

	bool graph::build(const data& source_data)
	{
		clear();

		//	変数コンテナ構築
		variables.setup(source_data.variables);

		//	レイヤー更新
		bool result = true;
		for (const data::layer& source : source_data.layers)
		{
			std::unique_ptr<layer> created = create_layer(source);
			if (!created || !created->build(source_data, source.root_machine))
			{
				DEBUG_WARNING_CATEGORY(core::logger::categorys::system, "graph build failed: layer[%s]", source.name.c_str());
				result = false;
				continue;
			}
			layers.emplace_back(std::move(created));
		}
		return result;
	}

	void graph::clear()
	{
		layers.clear();
		consumed_triggers.clear();
	}

	layer* graph::find_layer(std::string_view name) const
	{
		for (const auto& target : layers)
		{
			if (target->get_name() == name)
				return target.get();
		}
		return nullptr;
	}

	notify_listener graph::listen_notify(std::string_view notify, notify_handler handler)
	{
		if (notify.empty() || !handler)
			return {};

		const core::hash_key key = core::generate_hash(notify);
		std::shared_ptr<notify_table::entry> entry = std::make_shared<notify_table::entry>();
		entry->id = notifies->next_id++;
		entry->handler = std::move(handler);
		notifies->handlers[key].emplace_back(entry);
		return notify_listener(notifies, key, entry->id);
	}

	std::unique_ptr<layer> graph::create_layer(const data::layer& source)
	{
		return std::make_unique<layer>(*this, source.name);
	}

	std::shared_ptr<state_node> graph::create_state_node(data::id state_index, const data::state& source)
	{
		return std::make_shared<state_node>();
	}

	std::shared_ptr<machine_node> graph::create_machine_node(data::id machine_index, const data::machine& source)
	{
		return std::make_shared<machine_node>();
	}

	void graph::call_notify(core::hash_key notify, const notify_args& args) const
	{
		const auto it = notifies->handlers.find(notify);
		if (it == notifies->handlers.end() || it->second.empty())
			return;

		//	受け手の中で接続・解除されても壊れないよう、控えてから呼ぶ
		const std::vector<std::shared_ptr<notify_table::entry>> receivers = it->second;
		for (const auto& receiver : receivers)
		{
			if (receiver->alive)
				receiver->handler(args);
		}
	}

}	//	namespace state_graph
