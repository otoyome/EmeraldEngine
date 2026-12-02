#pragma once

#include <memory>
#include <string_view>

#include "Animation/animator_desc.h"
#include "Resource/resource_base.h"
#include "Resource/resource_loader.h"
#include "Resource/resource_saver.h"

class animator_resource;

namespace resource
{
	template<>
	class loader<animator_resource>;

	template<>
	class saver<animator_resource>;
}	//	namespace resource

//	アニメーターリソース
class animator_resource : public resource::resource_base
{
	friend class resource::loader<animator_resource>;
	friend class resource::saver<animator_resource>;

public:
	static constexpr std::string_view extension = "eamt";

public:
	//	アニメーター用データ取得/設定
	const animator::data& get_data() const { return data; }
	void set_data(const animator::data& source) { data = source; }

#if defined(USE_IMGUI)
	animator::data& get_data_for_editor() { return data; }
#endif	//	defined(USE_IMGUI)

public:
	animator_resource();
	~animator_resource();

private:
	bool save_file(std::string_view file_path);
	bool load_file(std::string_view file_path);

private:
	animator::data data;
};

using animator_resource_ptr = std::shared_ptr<animator_resource>;

namespace resource
{
	template<>
	class loader<animator_resource> : public loader_base
	{
	public:
		operation_state load(std::string_view file_path) override;
		std::shared_ptr<void> get_resource() const override { return resource; }

	private:
		animator_resource_ptr resource;
	};

	template<>
	class saver<animator_resource>
	{
	public:
		bool save(animator_resource& resource, std::string_view file_path);
	};
}	//	namespace resource