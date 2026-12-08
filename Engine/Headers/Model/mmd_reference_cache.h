#pragma	once

#include <memory>
#include <string>
#include <unordered_map>
#include <filesystem>

#if defined(USE_IMGUI)
class pmx_model;

//	MMD参照モデルのキャッシュ
class mmd_reference_cache
{
	struct entry
	{
		std::shared_ptr<pmx_model> model;				//	IK・付与計算用モデル
		std::filesystem::file_time_type write_time;		//	読込時のファイル更新日時
	};

public:
	//	取得
	std::shared_ptr<pmx_model> acquire(const std::filesystem::path& path);
	//	指定モデルを破棄
	void release(const std::filesystem::path& path);
	//	全破棄
	void clear();

private:
	std::unordered_map<std::string, entry> entries;
};
#endif	//	defined(USE_IMGUI)
