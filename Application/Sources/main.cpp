#include "Framework/application_desc.h"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "System/state_graph.h"

//	@tool	state_graph の簡易テスト (起動引数に --state-graph-test を付けると、テストだけ実行して終了する)
namespace state_graph_test
{
	using namespace state_graph;

	//	@tool	ログ出力 (Visual Studio の出力ウィンドウと標準出力の両方へ)
	void print(const std::string& text)
	{
		const std::string line = text + "\n";
		OutputDebugStringA(line.c_str());
		std::fputs(line.c_str(), stdout);
	}

	//	@tool	通知名を「 -> 」でつなげる
	std::string join(const std::vector<std::string>& names)
	{
		std::string result;
		for (const std::string& name : names)
			result += (result.empty() ? "" : " -> ") + name;
		return result.empty() ? "(なし)" : result;
	}

	//	@tool	トリガー条件付きの遷移を作る (duration は遷移元の長さに対する割合。長さが無いステートは 1 秒扱い)
	desc::transition make_transition(desc::transition_target target, std::string_view trigger_name, float duration = 0.0f)
	{
		desc::transition result;
		result.target = target;
		result.duration.value = duration;
		desc::condition& condition = result.conditions.emplace_back();
		condition.variable = trigger_name;
		condition.value = trigger{};
		return result;
	}

	//	@tool	ステートを作る (通知名は「enter.名前」「exit.名前」)
	desc::state make_state(std::string_view name)
	{
		desc::state result;
		result.name = name;
		result.enter_notify = "enter." + std::string(name);
		result.exit_notify = "exit." + std::string(name);
		return result;
	}

	//	@tool	テスト用のグラフ
	//	@tool	Root ─┬─ Idle
	//	@tool	      ├─ Move (マシン) ─┬─ Walk
	//	@tool	      │                 └─ Run
	//	@tool	      └─ Jump
	desc make_desc()
	{
		enum : desc::id { idle_state, walk_state, run_state, jump_state };
		enum : desc::id { root_machine, move_machine };

		desc result;

		//	@tool	変数 (全部トリガー)
		for (const char* name : { "go_move", "run", "stop", "land", "reset" })
			result.variables.push_back({ name, trigger{} });

		//	@tool	ステート
		result.states.resize(4);
		result.states[idle_state] = make_state("Idle");
		result.states[walk_state] = make_state("Walk");
		result.states[run_state] = make_state("Run");
		result.states[jump_state] = make_state("Jump");

		//	@tool	Idle → Move (マシンへ。Move の Entry を通る)
		result.states[idle_state].transitions.push_back(make_transition(desc::machine_target{ move_machine }, "go_move"));
		//	@tool	Walk → Run (0.5 秒のフェード)
		result.states[walk_state].transitions.push_back(make_transition(desc::state_target{ run_state }, "run", 0.5f));
		//	@tool	Run → Move の Exit
		result.states[run_state].transitions.push_back(make_transition(desc::exit_target{}, "stop"));
		//	@tool	Jump → Walk (Move の中のステートへ直接。Entry を通らない)
		result.states[jump_state].transitions.push_back(make_transition(desc::state_target{ walk_state }, "land"));

		//	@tool	マシン
		result.machines.resize(2);

		desc::machine& root = result.machines[root_machine];
		root.name = "Root";
		root.states = { idle_state, jump_state };
		root.machines = { move_machine };
		root.default_target = desc::state_target{ idle_state };
		//	@tool	Move が Exit に達した後の遷移 (条件なしで Jump へ)
		desc::transition& after_move = root.exit_transitions.emplace_back();
		after_move.target = desc::state_target{ jump_state };
		//	@tool	AnyState → Idle (どこからでも飛べる。Exit を通らない)
		root.any_state_transitions.push_back(make_transition(desc::state_target{ idle_state }, "reset"));

		desc::machine& move = result.machines[move_machine];
		move.name = "Move";
		move.states = { walk_state, run_state };
		move.default_target = desc::state_target{ walk_state };
		move.enter_notify = "enter.Move";
		move.exit_notify = "exit.Move";

		//	@tool	レイヤー
		result.layers.push_back({ "Base", root_machine });
		return result;
	}

	//	@tool	テスト実行 (全部成功で true)
	bool run()
	{
		graph test_graph;
		if (!test_graph.build(make_desc()))
		{
			print("build failed");
			return false;
		}

		//	@tool	enter / exit 通知を全部受けて、来た順に記録する
		std::vector<std::string> events;
		std::vector<notify_listener> listeners;
		for (const char* name : { "Idle", "Walk", "Run", "Jump", "Move" })
		{
			for (const char* kind : { "enter.", "exit." })
			{
				const std::string notify = std::string(kind) + name;
				listeners.push_back(test_graph.listen_notify(notify, [&events, notify](const notify_args&) { events.push_back(notify); }));
			}
		}

		//	@tool	トリガーを立てて 1 回更新し、来た通知が期待どおりか確認する
		int failed = 0;
		auto step = [&](std::string_view title, std::string_view trigger_name, float elapsed_time, const std::vector<std::string>& expected)
		{
			events.clear();
			if (!trigger_name.empty())
				test_graph.get_variables().assign(trigger_name, trigger{ true });
			test_graph.update(elapsed_time);

			const bool ok = events == expected;
			if (!ok)
				++failed;
			print(std::string(ok ? "[OK]   " : "[FAIL] ") + std::string(title));
			print("       actual   : " + join(events));
			if (!ok)
				print("       expected : " + join(expected));
		};

		print("---- state_graph test ----");
		step("開始 : Root の Entry から Idle", "", 0.016f, { "enter.Idle" });
		step("Idle -> Move (Entry を通る)", "go_move", 0.016f, { "exit.Idle", "enter.Move", "enter.Walk" });
		step("Walk -> Run (フェード開始。Walk はまだ exit しない)", "run", 0.016f, { "enter.Run" });
		step("フェード終了 (ここで Walk が exit)", "", 0.6f, { "exit.Walk" });
		step("Run -> Move の Exit -> Jump (Exit を通る)", "stop", 0.016f, { "exit.Run", "exit.Move", "enter.Jump" });
		step("Jump -> Walk (Entry を通らないので Move.enter は来ない)", "land", 0.016f, { "exit.Jump", "enter.Walk" });
		step("AnyState -> Idle (Exit を通らないので Move.exit は来ない)", "reset", 0.016f, { "exit.Walk", "enter.Idle" });
		print(failed == 0 ? "---- all passed ----" : "---- " + std::to_string(failed) + " failed ----");
		return failed == 0;
	}
}	//	namespace state_graph_test

int WINAPI WinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE prev_instance, _In_ LPSTR cmd_line, _In_ int cmd_show)
{
	//	@tool	--state-graph-test 指定時は state_graph のテストだけ実行して終了
	return state_graph_test::run() ? 0 : 1;

	application_desc desc;
	return run_application(instance, desc);
}
