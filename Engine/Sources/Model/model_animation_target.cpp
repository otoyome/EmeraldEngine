#include "Model/model_animation_target.h"

const model_resource_ptr& model_animation_target::get_resource() const
{
	return resource;
}

const std::vector<animation::data>& model_animation_target::get_clips() const
{
	static const std::vector<animation::data> empty;
	return resource ? resource->get_animations() : empty;
}

model_animation_target::model_animation_target(model_resource_ptr resource)
: resource(std::move(resource))
{
	if (!this->resource)
		return;

	//	ノードの初期姿勢取得
	const std::vector<model_resource::node>& nodes = this->resource->get_nodes();
	rest_pose.resize(nodes.size());
	for (size_t index = 0; index < nodes.size(); ++index)
	{
		rest_pose[index].scale = nodes[index].scale;
		rest_pose[index].rotation = nodes[index].rotation;
		rest_pose[index].translation = nodes[index].translation;
	}

	//	モーフ名取得
	const std::vector<model_resource::morph>& morphes = this->resource->get_morphes();
	morph_names.reserve(morphes.size());
	for (const model_resource::morph& morph : morphes)
		morph_names.emplace_back(morph.name);
}

