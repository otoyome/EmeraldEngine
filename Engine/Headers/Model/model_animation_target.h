#pragma once

#include "Animation/animation_target.h"
#include "Model/model_resource.h"

//	モデル用のアニメーション対象
class model_animation_target : public animation::target
{
public:
	//	モデルリソース取得
	const model_resource_ptr& get_resource() const;

	//	アニメーションリスト取得
	const std::vector<animation::data>& get_clips() const override;

public:
	explicit model_animation_target(model_resource_ptr resource);

private:
	model_resource_ptr resource;	//	モデルリソース
};