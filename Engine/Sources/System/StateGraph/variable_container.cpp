#include "System/StateGraph/variable_container.h"

namespace state_graph
{
	void variable_container::setup(const std::vector<variable_definition>& definitions)
	{
		values.clear();
		for (const variable_definition& definition : definitions)
			add(definition.name, definition.value);
	}

	bool variable_container::add(std::string_view name, const variable_value& value)
	{
		if (name.empty())
			return false;
		return values.emplace(core::generate_hash(name), value).second;
	}

	variable_types variable_container::get_type(core::hash_key name) const
	{
		const auto it = values.find(name);
		return it != values.end() ? get_variable_type(it->second) : variable_types::none;
	}

	bool variable_container::assign(core::hash_key name, const variable_value& value)
	{
		const auto it = values.find(name);
		if (it == values.end() || it->second.index() != value.index())
			return false;
		it->second = value;
		return true;
	}

	bool variable_container::is_trigger(core::hash_key name) const
	{
		const trigger* value = get<trigger>(name);
		return value && value->value;
	}

	void variable_container::reset_trigger(core::hash_key name)
	{
		set(name, trigger{ false });
	}

	void variable_container::fold_triggers()
	{
		for (auto& [key, value] : values)
		{
			if (trigger* flag = std::get_if<trigger>(&value))
				flag->value = false;
		}
	}
}	//	namespace state_graph
