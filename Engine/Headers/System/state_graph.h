#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "System/StateGraph/layer.h"

namespace state_graph
{
	struct notify_table;

	//	発行タイミング
	enum class notify_kinds : std::uint8_t
	{
		enter,
		update,
		exit,
	};

	//	通知情報
	struct notify_args
	{
		graph& owner;					//	呼び出しオーナー
		layer& source_layer;			//	呼び出しレイヤー
		state_graph::node& source_node;	//	呼び出しノード
		notify_kinds kind;				//	発行タイミング
		float elapsed_time;				//	経過時間(update のときのみ有効)
		const active_state* state;		//	アクティブステート(ステートのときのみ有効)
	};
	using notify_handler = std::function<void(const notify_args&)>;

	//	通知リスナー
	class notify_listener
	{
	public:
		notify_listener() = default;
		notify_listener(std::weak_ptr<notify_table> table, core::hash_key notify, std::uint64_t id);
		notify_listener(notify_listener&& other) noexcept;
		notify_listener& operator=(notify_listener&& other) noexcept;
		~notify_listener();

		notify_listener(const notify_listener&) = delete;
		notify_listener& operator=(const notify_listener&) = delete;

		void remove();

	private:
		std::weak_ptr<notify_table> table;	//	オーナーの通知テーブル
		core::hash_key notify = 0;			//	通知名のハッシュキー
		std::uint64_t id = 0;				//	識別ID
	};

	//	ステートマシン
	class graph
	{
		friend class layer;

	public:
		//	レイヤー数取得
		size_t get_layer_count() const { return layers.size(); }

		//	レイヤー取得
		layer* get_layer(size_t index) { return index < layers.size() ? layers[index].get() : nullptr; }
		const layer* get_layer(size_t index) const { return index < layers.size() ? layers[index].get() : nullptr; }

		//	変数コンテナ取得
		variable_container& get_variables() { return variables; }
		const variable_container& get_variables() const { return variables; }

	public:
		graph();
		virtual ~graph();

		graph(const graph&) = delete;
		graph& operator=(const graph&) = delete;

		//	更新
		void update(float elapsed_time);

		//	レイヤー検索
		layer* find_layer(std::string_view name) const;

		//	イベントリスナー登録
		[[nodiscard]] notify_listener listen_notify(std::string_view notify, notify_handler handler);

	public:
		//	グラフ構築
		bool build(const data& source_data);

		//	クリア
		void clear();

	protected:
		//	各種生成関数
		virtual std::unique_ptr<layer> create_layer(const data::layer& source);
		virtual std::shared_ptr<state_node> create_state_node(data::id state_index, const data::state& source);
		virtual std::shared_ptr<machine_node> create_machine_node(data::id machine_index, const data::machine& source);

	protected:
		//	アクティブステートの時間を進めた時に呼び出される関数
		virtual void on_state_advanced(const layer& source_layer, const active_state& state) {}

	private:
		//	通知呼び出し
		void call_notify(core::hash_key notify, const notify_args& args) const;

	private:
		variable_container variables;					//	変数コンテナ
		std::vector<std::unique_ptr<layer>> layers;		//	レイヤーリスト
		std::vector<core::hash_key> consumed_triggers;	//	遷移が成立したトリガーリスト
		std::shared_ptr<notify_table> notifies;			//	通知テーブル
	};

}	//	namespace state_graph
