#include "Animation/animator_resource.h"

#include "cereal/cereal.hpp"
#include "cereal/archives/binary.hpp"
#include "cereal/types/optional.hpp"
#include "cereal/types/string.hpp"
#include "cereal/types/variant.hpp"
#include "cereal/types/vector.hpp"

#include <filesystem>
#include <sstream>

#include "Resource/asset_file_header.h"
#include "Resource/data_compression.h"

animator_resource::animator_resource()
{
}

animator_resource::~animator_resource()
{
}

bool animator_resource::save_file(std::string_view file_path)
{
	std::ostringstream buffer_stream(std::ios::binary);
	{
		cereal::BinaryOutputArchive archive(buffer_stream);

		try
		{
			archive(CEREAL_NVP(data));
		}
		catch (...)
		{
			DEBUG_ERROR_CATEGORY(core::logger::categorys::system, "animator_resource serialize failed[%s]", std::string(file_path).c_str());
			return false;
		}
	}

	if (!resource::write_asset_file(*this, resource::asset_types::animator, file_path, buffer_stream.str()))
		return false;

	DEBUG_LOG_CATEGORY(core::logger::categorys::system, "animator_resource serialize successed[%s]", std::string(file_path).c_str());
	return true;
}

bool animator_resource::load_file(std::string_view file_path)
{
	resource::asset_file_header header;
	std::vector<char> body;
	if (!resource::read_asset_file(file_path, resource::asset_types::animator, header, body))
		return false;

	resource::memory_streambuf stream_buffer(body.data(), body.size());
	std::istream istream(&stream_buffer);
	cereal::BinaryInputArchive archive(istream);

	try
	{
		archive(CEREAL_NVP(data));
	}
	catch (...)
	{
		DEBUG_ERROR_CATEGORY(core::logger::categorys::system, "animator_resource deserialize failed[%s]", std::string(file_path).c_str());
		return false;
	}

	inherit_uuid(header.uuid);
	set_file_path(file_path);
	DEBUG_LOG_CATEGORY(core::logger::categorys::system, "animator_resource deserialize successed[%s]", std::string(file_path).c_str());
	return true;
}

namespace resource
{
	operation_state loader<animator_resource>::load(std::string_view file_path)
	{
		std::error_code error;
		if (!std::filesystem::exists(std::filesystem::path(std::string(file_path)), error))
		{
			set_error_message("file not found");
			return operation_state::not_found;
		}

		resource = std::make_shared<animator_resource>();
		if (!resource->load_file(file_path))
			return operation_state::deserialize_failed;

		return operation_state::success;
	}

	bool saver<animator_resource>::save(animator_resource& resource, std::string_view file_path)
	{
		return resource.save_file(file_path);
	}
}	//	namespace resource