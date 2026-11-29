#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <variant>
#include <vector>

#include "Core/hash.h"
#include "cereal/cereal.hpp"

namespace state_graph
{
	//	トリガー変数
	struct trigger
	{
		bool value = false;

		template<class Archive>
		void serialize(Archive& archive, int version)
		{
			archive(CEREAL_NVP(value));
		}
	};

	//	変数の値
	using variable_value = std::variant<std::monostate, int, float, bool, trigger, std::string>;

	//	変数の型
	enum class variable_types : std::uint8_t
	{
		none,
		int_value,
		float_value,
		bool_value,
		trigger_value,
		string_value,
	};

	//	型判定
	template<variable_types Type, class T>
	constexpr bool is_variable_type_v = std::is_same_v<std::variant_alternative_t<static_cast<size_t>(Type), variable_value>, T>;
	static_assert(is_variable_type_v<variable_types::none, std::monostate>);
	static_assert(is_variable_type_v<variable_types::int_value, int>);
	static_assert(is_variable_type_v<variable_types::float_value, float>);
	static_assert(is_variable_type_v<variable_types::bool_value, bool>);
	static_assert(is_variable_type_v<variable_types::trigger_value, trigger>);
	static_assert(is_variable_type_v<variable_types::string_value, std::string>);
	static_assert(std::variant_size_v<variable_value> == static_cast<size_t>(variable_types::string_value) + 1);

	//	型取得
	inline variable_types get_variable_type(const variable_value& value)
	{
		return static_cast<variable_types>(value.index());
	}

	//	変数定義
	struct variable_definition
	{
		std::string name;
		variable_value value;

		variable_types get_type() const { return get_variable_type(value); }

		template<class Archive>
		void serialize(Archive& archive, int version)
		{
			archive(CEREAL_NVP(name),
					CEREAL_NVP(value));
		}
	};

	//	変数コンテナ
	class variable_container
	{
	public:
		//	存在判定
		bool has(core::hash_key name) const { return values.contains(name); }
		bool has(std::string_view name) const { return has(core::generate_hash(name)); }

		//	型取得
		variable_types get_type(core::hash_key name) const;
		variable_types get_type(std::string_view name) const { return get_type(core::generate_hash(name)); }

		//	値設定
		template<class T>
		bool set(core::hash_key name, T&& value)
		{
			const auto it = values.find(name);
			if (it == values.end() || !std::holds_alternative<std::decay_t<T>>(it->second))
				return false;
			it->second = std::forward<T>(value);
			return true;
		}

		//	値取得
		template<class T>
		const T* get(core::hash_key name) const
		{
			const auto it = values.find(name);
			return it != values.end() ? std::get_if<T>(&it->second) : nullptr;
		}
		template<class T>
		const T* get(std::string_view name) const { return get<T>(core::generate_hash(name)); }

	public:
		//	セットアップ
		void setup(const std::vector<variable_definition>& definitions);

		//	変数追加
		bool add(std::string_view name, const variable_value& value);

		//	型が一致する場合に書き込む
		bool assign(core::hash_key name, const variable_value& value);
		bool assign(std::string_view name, const variable_value& value) { return assign(core::generate_hash(name), value); }

	public:
		//	指定のキーがトリガーされているか
		bool is_trigger(core::hash_key name) const;

		//	指定のキーのトリガーをリセット
		void reset_trigger(core::hash_key name);

		//	トリガーを全て下ろす
		void fold_triggers();

	private:
		std::unordered_map<core::hash_key, variable_value> values;	//	変数マップ
	};
}	//	namespace state_graph

CEREAL_CLASS_VERSION(state_graph::trigger, 1)
CEREAL_CLASS_VERSION(state_graph::variable_definition, 1)
