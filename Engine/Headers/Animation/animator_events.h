#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "Animation/animation_clip.h"
#include "Animation/animator_instance.h"

namespace animator
{
	struct event_table;

	//	アニメーションイベントの通知情報
	struct event_args
	{
		const animation::clip& clip;							//	発行クリップ
		size_t clip_index = animation::target::invalid_index;	//	発行クリップ番号
		float clip_weight = 1.0f;								//	クリップの重み
		const animation::event& event;							//	イベント本体
	};

	//	イベント関数
	using event_handler = std::function<void(const event_args&)>;

	//	イベントリスナー
	class event_listener
	{
	public:
		event_listener() = default;
		event_listener(std::weak_ptr<event_table> table, core::hash_key name, std::uint64_t id);
		event_listener(event_listener&& other) noexcept;
		event_listener& operator=(event_listener&& other) noexcept;
		~event_listener();

		event_listener(const event_listener&) = delete;
		event_listener& operator=(const event_listener&) = delete;

		//	登録解除
		void remove();

	private:
		std::weak_ptr<event_table> table;	//	オーナー
		core::hash_key name = 0;			//	イベント名ハッシュ
		std::uint64_t id = 0;				//	識別ID
	};

	//	イベントディスパッチャー
	class event_dispatcher
	{
	public:
		event_dispatcher();

		//	イベントリスナー登録
		[[nodiscard]] event_listener listen(std::string_view function_name, event_handler handler);

		//	イベントを呼び出す
		void dispatch(const animation::clip_list& clips, const std::vector<clip_play>& plays) const;

	private:
		//	前回から今回の間に、クリップ内のイベント時間を通過したか
		static bool has_passed(const clip_play& play, float event_time, float end_time);

	private:
		std::shared_ptr<event_table> table;	//	イベントハンドル
	};

}	//	namespace animator