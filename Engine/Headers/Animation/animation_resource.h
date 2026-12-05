#pragma once

#define	NOMINMAX
#include <type_traits>

#include "Texture/texture.h"
#include "Material/material_resource.h"
#include "ModelFormat/pmx_model.h"
#include "collision/capsule.h"
#include "collision/box.h"
#include "Animation/animation_data.h"
#include "Animation/animation_clip.h"

//	アニメーションリソース
class animation_resource
{
public:
	static constexpr size_t invalid_id = -1;

public:
	inline std::string_view get_file_path() const {return file_path;}
	inline const std::vector<animation::data>& get_animation() const {return animations;}

	inline animation::clip_list_ptr get_clips() const { return clips.acquire(animations); }

	size_t get_index_from_name(std::string_view name) const;

public:
	animation_resource();
	~animation_resource();

	bool add_animation_data(const animation::data& data);

	bool serialize(std::string_view file_path);
	bool deserialize(std::string_view file_path);

public:
	//	カメラ用VMD変換
	bool convert_from_camera_vmd(std::string_view animation_name, const vmd_loader& loader);

private:
	std::string file_path;

	std::vector<animation::data> animations;
	animation::clip_cache clips;
};

