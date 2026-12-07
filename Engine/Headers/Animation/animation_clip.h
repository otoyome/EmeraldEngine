#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "Animation/animation_data.h"

namespace animation
{
	//	実行用アニメーションクリップ
	struct clip
	{
		std::string name;
		float end_time = 0.0f;

		bool root_motion_xz = false;
		bool root_motion_y = false;
		bool root_rotation = false;
		std::string root_motion_node_name;

		bool foot_ik = false;
		bool hand_ik = false;
		bool aim_ik = false;

		std::vector<node_data> nodes;
		std::vector<morph_data> morphs;
		std::vector<camera_spherical> camera_sphericals;
		std::vector<event> events;
		std::unordered_map<std::string, std::vector<variable>> variables;

		explicit clip(const data& source, float sampling_rate = system_units::convert_fps_to_sec(1.0f));

		//	姿勢算出
		bool compute_animation(std::vector<animation::node>& outs, float time) const;
		bool compute_animation(animation::node& out, size_t node_index, float time) const;
		bool compute_animation(std::vector<animation::morph>& outs, float time) const;
		bool compute_animation(animation::camera_spherical& out, float time) const;
	};

	using clip_list = std::vector<clip>;
	using clip_list_ptr = std::shared_ptr<const clip_list>;

	//	実行用アニメーションクリップのキャッシュリスト
	class clip_cache
	{
	public:
		clip_cache() = default;

		clip_cache(const clip_cache&) {}
		clip_cache& operator=(const clip_cache&);

	public:
		clip_list_ptr acquire(const std::vector<data>& sources) const;

		void invalidate();

		void rebuild(const std::vector<data>& sources);

	private:
		mutable std::mutex mutex;
		mutable std::weak_ptr<clip_list> cached;
	};

	//	アニメーション情報からクリップリスト生成
	std::shared_ptr<clip_list> build_clips(const std::vector<data>& sources, float sampling_rate = system_units::convert_fps_to_sec(1.0f));

	//	アニメーションクリップサンプリング
	bool sample_track(const std::vector<animation::node>& keys, float time, animation::node& out);
	bool sample_track(const std::vector<animation::morph>& keys, float time, animation::morph& out);
	bool sample_track(const std::vector<animation::camera_spherical>& keys, float time, animation::camera_spherical& out);

}	//	namespace animation
