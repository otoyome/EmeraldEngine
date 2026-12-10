#include "Model/model_animation_target.h"

const model_resource_ptr& model_animation_target::get_resource() const
{
	return resource;
}

animation::clip_list_ptr model_animation_target::get_clips() const
{
	return resource ? resource->get_clips() : animation::clip_list_ptr();
}

model_animation_target::model_animation_target(model_resource_ptr resource)
: resource(std::move(resource))
{
	if (!this->resource)
		return;

	//	ノードの初期姿勢取得
	const std::vector<model_resource::node>& nodes = this->resource->get_nodes();
	node_names.resize(nodes.size());
	rest_pose.resize(nodes.size());
	parent_indices.resize(nodes.size());
	for (size_t index = 0; index < nodes.size(); ++index)
	{
		auto pose = rest_pose.data() + index;
		auto node = nodes.data() + index;
		pose->scale = node->scale;
		pose->rotation = node->rotation;
		pose->translation = node->translation;
		node_names[index] = node->name;
		parent_indices[index] = node->parent_index == model_resource::invalid_id ? invalid_index : node->parent_index;
	}

	//	モーフ名取得
	const std::vector<model_resource::morph>& morphes = this->resource->get_morphes();
	morph_names.reserve(morphes.size());
	for (const model_resource::morph& morph : morphes)
		morph_names.emplace_back(morph.name);
}

