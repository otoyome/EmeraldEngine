#include "Model/mmd_reference_cache.h"

#if defined(USE_IMGUI)
#include "Model/data_converter.h"
#include "ModelFormat/pmx_model.h"

namespace
{
	std::string make_key(const std::filesystem::path& path)
	{
		std::error_code error;
		auto canonical = std::filesystem::weakly_canonical(path, error);
		return (error ? path : canonical).generic_string();
	}
}

std::shared_ptr<pmx_model> mmd_reference_cache::acquire(const std::filesystem::path& path)
{
	std::error_code error;
	const auto write_time = std::filesystem::last_write_time(path, error);
	if (error)
		return nullptr;

	const std::string key = ::make_key(path);
	auto it = entries.find(key);
	if (it != entries.end() && it->second.write_time == write_time)
		return it->second.model;

	auto model = data_converter::mmd::load_pmx_model(path);
	if (!model)
	{
		entries.erase(key);
		return nullptr;
	}
	entries.insert_or_assign(key, entry{ model, write_time });
	return model;
}

void mmd_reference_cache::release(const std::filesystem::path& path)
{
	entries.erase(::make_key(path));
}

void mmd_reference_cache::clear()
{
	entries.clear();
}
#endif	//	defined(USE_IMGUI)
