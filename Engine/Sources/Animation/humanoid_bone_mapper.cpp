#include "Animation/humanoid_bone_mapper.h"

#include <array>
#include <cctype>
#include <iterator>

#include "Animation/retarget_profile.h"
#include "Core/charset.h"

namespace
{
	using humanoid_bone = humanoid_bone_mapper::humanoid_bone;

	//	左右
	enum class side_type
	{
		none,
		left,
		right,
	};

	//	左右を含まない部位
	enum class part_type
	{
		hips, spine, chest, upper_chest, neck, head,
		shoulder, upper_arm, lower_arm, hand,
		upper_leg, lower_leg, foot, toes,
	};

	//	指の種類
	enum class finger_type
	{
		thumb,
		index,
		middle,
		ring,
		little,
	};

	constexpr size_t FingerCount = 5;		//	片手の指の数
	constexpr size_t FingerJointCount = 3;	//	1本の指の関節数

	struct alias
	{
		std::string_view name;
		part_type part;
	};

	struct finger_alias
	{
		std::string_view name;
		finger_type finger;
	};

	//	判定結果
	struct classify_result
	{
		humanoid_bone bone = humanoid_bone::invalid;
		bool is_thumb_proximal = false;		//	親指の Proximal(VRM0では根元、VRM1では中間)
		bool is_thumb_metacarpal = false;	//	親指の Metacarpal(VRM1の根元)
		bool is_leg = false;				//	「leg」のみの名前(Mixamoではすね、それ以外では太もも)
	};

	//	MMD標準ボーン名
	constexpr alias JapaneseAliases[] =
	{
		{ "下半身",		part_type::hips },
		{ "上半身",		part_type::spine },
		{ "上半身2",	part_type::chest },
		{ "上半身２",	part_type::chest },
		{ "上半身3",	part_type::upper_chest },
		{ "上半身３",	part_type::upper_chest },
		{ "首",			part_type::neck },
		{ "頭",			part_type::head },
		{ "肩",			part_type::shoulder },
		{ "腕",			part_type::upper_arm },
		{ "ひじ",		part_type::lower_arm },
		{ "肘",			part_type::lower_arm },
		{ "手首",		part_type::hand },
		{ "足",			part_type::upper_leg },
		{ "ひざ",		part_type::lower_leg },
		{ "膝",			part_type::lower_leg },
		{ "足首",		part_type::foot },
		{ "つま先",		part_type::toes },
	};

	//	MMD標準の指ボーン名
	constexpr finger_alias JapaneseFingerAliases[] =
	{
		{ "親指",	finger_type::thumb },
		{ "人指",	finger_type::index },
		{ "人差指",	finger_type::index },
		{ "中指",	finger_type::middle },
		{ "薬指",	finger_type::ring },
		{ "小指",	finger_type::little },
	};

	//	全角数字
	constexpr std::string_view FullWidthDigits[] =
	{
		"０", "１", "２", "３", "４", "５", "６", "７", "８", "９",
	};

	//	英語名
	constexpr alias EnglishAliases[] =
	{
		{ "hips",		part_type::hips },
		{ "hip",		part_type::hips },
		{ "pelvis",		part_type::hips },
		{ "spine",		part_type::spine },
		{ "spine1",		part_type::chest },
		{ "chest",		part_type::chest },
		{ "spine2",		part_type::upper_chest },
		{ "upperchest",	part_type::upper_chest },
		{ "neck",		part_type::neck },
		{ "head",		part_type::head },
		{ "shoulder",	part_type::shoulder },
		{ "clavicle",	part_type::shoulder },
		{ "collar",		part_type::shoulder },
		{ "collarbone",	part_type::shoulder },
		{ "upperarm",	part_type::upper_arm },
		{ "uparm",		part_type::upper_arm },
		{ "arm",		part_type::upper_arm },
		{ "lowerarm",	part_type::lower_arm },
		{ "forearm",	part_type::lower_arm },
		{ "lowarm",		part_type::lower_arm },
		{ "elbow",		part_type::lower_arm },
		{ "hand",		part_type::hand },
		{ "wrist",		part_type::hand },
		{ "upperleg",	part_type::upper_leg },
		{ "upleg",		part_type::upper_leg },
		{ "thigh",		part_type::upper_leg },
		{ "lowerleg",	part_type::lower_leg },
		{ "lowleg",		part_type::lower_leg },
		{ "calf",		part_type::lower_leg },
		{ "shin",		part_type::lower_leg },
		{ "knee",		part_type::lower_leg },
		{ "foot",		part_type::foot },
		{ "ankle",		part_type::foot },
		{ "toes",		part_type::toes },
		{ "toe",		part_type::toes },
		{ "toebase",	part_type::toes },
	};

	//	英語の指の名前
	constexpr finger_alias EnglishFingerAliases[] =
	{
		{ "thumb",	finger_type::thumb },
		{ "index",	finger_type::index },
		{ "fore",	finger_type::index },
		{ "middle",	finger_type::middle },
		{ "ring",	finger_type::ring },
		{ "third",	finger_type::ring },
		{ "little",	finger_type::little },
		{ "pinky",	finger_type::little },
	};

	//	判定時に無視する接頭辞トークン(Mixamo / VRoid / Biped / Rigify)
	constexpr std::string_view IgnoreTokens[] =
	{
		"mixamorig", "j", "bip", "c", "bip01", "bip001", "def", "org",
	};

	constexpr std::string_view JapaneseLeft = "左";
	constexpr std::string_view JapaneseRight = "右";

	//	部位と左右からヒューマノイドボーンへ
	humanoid_bone to_humanoid_bone(part_type part, side_type side)
	{
		switch (part)
		{
		case part_type::hips:
		case part_type::spine:
		case part_type::chest:
		case part_type::upper_chest:
		case part_type::neck:
		case part_type::head:
			if (side != side_type::none)
				return humanoid_bone::invalid;
			break;
		default:
			break;
		}

		switch (part)
		{
		case part_type::hips:			return humanoid_bone::hips;
		case part_type::spine:			return humanoid_bone::spine;
		case part_type::chest:			return humanoid_bone::chest;
		case part_type::upper_chest:	return humanoid_bone::upper_chest;
		case part_type::neck:			return humanoid_bone::neck;
		case part_type::head:			return humanoid_bone::head;
		default:						break;
		}

		//	手足は左右が無ければ判定しない
		if (side == side_type::none)
			return humanoid_bone::invalid;

		const bool is_left = (side == side_type::left);
		switch (part)
		{
		case part_type::shoulder:	return is_left ? humanoid_bone::left_shoulder : humanoid_bone::right_shoulder;
		case part_type::upper_arm:	return is_left ? humanoid_bone::left_upper_arm : humanoid_bone::right_upper_arm;
		case part_type::lower_arm:	return is_left ? humanoid_bone::left_lower_arm : humanoid_bone::right_lower_arm;
		case part_type::hand:		return is_left ? humanoid_bone::left_hand : humanoid_bone::right_hand;
		case part_type::upper_leg:	return is_left ? humanoid_bone::left_upper_leg : humanoid_bone::right_upper_leg;
		case part_type::lower_leg:	return is_left ? humanoid_bone::left_lower_leg : humanoid_bone::right_lower_leg;
		case part_type::foot:		return is_left ? humanoid_bone::left_foot : humanoid_bone::right_foot;
		case part_type::toes:		return is_left ? humanoid_bone::left_toes : humanoid_bone::right_toes;
		default:					break;
		}
		return humanoid_bone::invalid;
	}

	//	指と関節番号と左右からヒューマノイドボーンへ
	humanoid_bone to_finger_bone(finger_type finger, int joint, side_type side)
	{
		if (side == side_type::none || joint < 0 || joint >= static_cast<int>(FingerJointCount))
			return humanoid_bone::invalid;

		const size_t side_offset = (side == side_type::left) ? 0 : FingerCount * FingerJointCount;
		const size_t index = static_cast<size_t>(humanoid_bone::left_thumb_proximal) + side_offset
			+ static_cast<size_t>(finger) * FingerJointCount + static_cast<size_t>(joint);
		return static_cast<humanoid_bone>(index);
	}

	//	右手の指か
	bool is_right_finger(humanoid_bone bone)
	{
		return bone >= humanoid_bone::right_thumb_proximal && bone < humanoid_bone::count;
	}

	bool is_ascii(std::string_view text)
	{
		for (const char c : text)
		{
			if (static_cast<unsigned char>(c) >= 0x80)
				return false;
		}
		return true;
	}

	//	数字のみの文字列を数値に(数字以外を含めば false)
	bool parse_number(std::string_view text, int& value)
	{
		if (text.empty())
			return false;

		value = 0;
		for (const char c : text)
		{
			if (!std::isdigit(static_cast<unsigned char>(c)))
				return false;
			value = value * 10 + (c - '0');
		}
		return true;
	}

	//	半角・全角の数字1文字を数値に
	int parse_japanese_digit(std::string_view text)
	{
		if (text.size() == 1 && std::isdigit(static_cast<unsigned char>(text[0])))
			return text[0] - '0';

		for (size_t number = 0; number < std::size(FullWidthDigits); ++number)
		{
			if (text == FullWidthDigits[number])
				return static_cast<int>(number);
		}
		return -1;
	}

	//	日本語名の判定
	classify_result classify_japanese(std::string_view name)
	{
		side_type side = side_type::none;
		if (name.starts_with(JapaneseLeft))
		{
			side = side_type::left;
			name.remove_prefix(JapaneseLeft.size());
		}
		else if (name.starts_with(JapaneseRight))
		{
			side = side_type::right;
			name.remove_prefix(JapaneseRight.size());
		}

		classify_result result;
		for (auto& alias : JapaneseAliases)
		{
			if (alias.name == name)
			{
				result.bone = ::to_humanoid_bone(alias.part, side);
				return result;
			}
		}

		//	指(親指０～２、他は１～３)
		for (auto& alias : JapaneseFingerAliases)
		{
			if (!name.starts_with(alias.name))
				continue;

			const int number = ::parse_japanese_digit(name.substr(alias.name.size()));
			if (number < 0)
				continue;

			const int joint = (alias.finger == finger_type::thumb) ? number : number - 1;
			result.bone = ::to_finger_bone(alias.finger, joint, side);
			return result;
		}
		return result;
	}

	//	英数字以外とcamelCaseで分割し、小文字化する
	std::vector<std::string> tokenize(std::string_view name)
	{
		std::vector<std::string> tokens;
		std::string current;
		for (size_t index = 0; index < name.size(); ++index)
		{
			const unsigned char c = static_cast<unsigned char>(name[index]);
			if (!std::isalnum(c))
			{
				if (!current.empty())
					tokens.emplace_back(std::move(current));
				current.clear();
				continue;
			}
			//	小文字・数字の次が大文字なら区切る
			if (std::isupper(c) && !current.empty())
			{
				const unsigned char previous = static_cast<unsigned char>(name[index - 1]);
				if (std::islower(previous) || std::isdigit(previous))
				{
					tokens.emplace_back(std::move(current));
					current.clear();
				}
			}
			current.push_back(static_cast<char>(std::tolower(c)));
		}
		if (!current.empty())
			tokens.emplace_back(std::move(current));
		return tokens;
	}

	//	英語の指の名前(thumb1 / IndexProximal 等)の判定
	classify_result classify_finger_alias(std::string_view key, side_type side)
	{
		classify_result result;
		for (auto& alias : EnglishFingerAliases)
		{
			if (!key.starts_with(alias.name))
				continue;

			const std::string_view suffix = key.substr(alias.name.size());
			const bool is_thumb = (alias.finger == finger_type::thumb);
			int joint = -1;
			int number = 0;
			if (::parse_number(suffix, number))
			{
				//	VRoid・Mixamo(1～3)、Rigify(01～03)
				joint = number - 1;
			}
			else if (suffix == "metacarpal")
			{
				joint = 0;
				result.is_thumb_metacarpal = is_thumb;
			}
			else if (suffix == "proximal")
			{
				joint = 0;
				result.is_thumb_proximal = is_thumb;
			}
			else if (suffix == "intermediate")
			{
				joint = 1;
			}
			else if (suffix == "distal")
			{
				joint = 2;
			}

			result.bone = ::to_finger_bone(alias.finger, joint, side);
			if (result.bone == humanoid_bone::invalid)
				return classify_result();
			return result;
		}
		return result;
	}

	//	英語の指の判定
	classify_result classify_ascii_finger(std::string_view key, side_type side)
	{
		classify_result result;

		//	3ds Max Biped(Finger0 / Finger01 / Finger12 等。1桁目が指、2桁目が関節)
		constexpr std::string_view BipedFinger = "finger";
		if (key.starts_with(BipedFinger))
		{
			const std::string_view digits = key.substr(BipedFinger.size());
			int number = 0;
			if (digits.size() > 2 || !::parse_number(digits, number))
				return result;

			const size_t finger = static_cast<size_t>(digits[0] - '0');
			if (finger >= FingerCount)
				return result;

			const int joint = (digits.size() == 1) ? 0 : (digits[1] - '0');
			result.bone = ::to_finger_bone(static_cast<finger_type>(finger), joint, side);
			return result;
		}

		//	Mixamo(HandThumb1)・Rigify(f_index.01)の接頭辞を除く
		constexpr std::string_view HandPrefix = "hand";
		constexpr std::string_view RigifyPrefix = "f";
		if (key.starts_with(HandPrefix))
		{
			key.remove_prefix(HandPrefix.size());
			return ::classify_finger_alias(key, side);
		}

		//	「fore1」(人差し指)のように f で始まる指名があるため、先にそのまま判定し、該当しなければ Rigify の接頭辞 f を除いて判定する
		result = ::classify_finger_alias(key, side);
		if (result.bone == humanoid_bone::invalid && key.starts_with(RigifyPrefix))
			result = ::classify_finger_alias(key.substr(RigifyPrefix.size()), side);
		return result;
	}

	//	英語名の判定
	classify_result classify_ascii(std::string_view name)
	{
		side_type side = side_type::none;
		std::string key;
		for (auto& token : ::tokenize(name))
		{
			if (token == "left" || token == "l")
			{
				side = side_type::left;
				continue;
			}
			if (token == "right" || token == "r")
			{
				side = side_type::right;
				continue;
			}
			bool is_ignore = false;
			for (auto& ignore : IgnoreTokens)
				is_ignore |= (token == ignore);
			if (is_ignore)
				continue;

			key += token;
		}

		//	「leg」は一旦太ももとし、auto_map で同じ側に UpLeg 等があればすねにする
		constexpr std::string_view Leg = "leg";
		if (key == Leg)
		{
			classify_result result;
			result.bone = ::to_humanoid_bone(part_type::upper_leg, side);
			result.is_leg = true;
			return result;
		}

		for (auto& alias : EnglishAliases)
		{
			if (alias.name == key)
			{
				classify_result result;
				result.bone = ::to_humanoid_bone(alias.part, side);
				return result;
			}
		}
		return ::classify_ascii_finger(key, side);
	}

	classify_result classify_core(std::string_view name)
	{
		const std::string shift_jis = core::convert_shift_jis(name);
		if (::is_ascii(shift_jis))
			return ::classify_ascii(shift_jis);
		return ::classify_japanese(shift_jis);
	}

	void resolve_thumb_proximal(std::vector<classify_result>& results)
	{
		std::array<bool, 2> has_metacarpal{};
		for (auto& result : results)
		{
			if (result.is_thumb_metacarpal)
				has_metacarpal[::is_right_finger(result.bone) ? 1 : 0] = true;
		}
		for (auto& result : results)
		{
			if (result.is_thumb_proximal && has_metacarpal[::is_right_finger(result.bone) ? 1 : 0])
				result.bone = static_cast<humanoid_bone>(static_cast<size_t>(result.bone) + 1);
		}
	}

	void resolve_leg(std::vector<classify_result>& results)
	{
		bool has_left_upper_leg = false;
		bool has_right_upper_leg = false;
		for (auto& result : results)
		{
			if (result.is_leg)
				continue;
			has_left_upper_leg |= (result.bone == humanoid_bone::left_upper_leg);
			has_right_upper_leg |= (result.bone == humanoid_bone::right_upper_leg);
		}
		for (auto& result : results)
		{
			if (!result.is_leg)
				continue;
			if (result.bone == humanoid_bone::left_upper_leg && has_left_upper_leg)
				result.bone = humanoid_bone::left_lower_leg;
			else if (result.bone == humanoid_bone::right_upper_leg && has_right_upper_leg)
				result.bone = humanoid_bone::right_lower_leg;
		}
	}

	void resolve_ambiguous(std::vector<classify_result>& results)
	{
		::resolve_thumb_proximal(results);
		::resolve_leg(results);
	}
}

humanoid_bone_mapper::humanoid_bone humanoid_bone_mapper::classify(std::string_view name)
{
	return ::classify_core(name).bone;
}

size_t humanoid_bone_mapper::auto_map(retarget_profile& profile, const std::vector<std::string>& source_names, bool is_overwrite)
{
	constexpr size_t BoneCount = static_cast<size_t>(humanoid_bone::count);

	std::vector<classify_result> source_results;
	source_results.reserve(source_names.size());
	for (auto& source_name : source_names)
		source_results.emplace_back(::classify_core(source_name));
	::resolve_ambiguous(source_results);

	//	部位ごとのソースボーン名
	std::array<const std::string*, BoneCount> source_bones{};
	for (size_t index = 0; index < source_names.size(); ++index)
	{
		const humanoid_bone bone = source_results[index].bone;
		if (bone == humanoid_bone::invalid)
			continue;

		auto& source_bone = source_bones[static_cast<size_t>(bone)];
		if (!source_bone)
			source_bone = &source_names[index];
	}

	//	出力先側の判定
	std::vector<retarget_profile::bone_data*> dest_bones;
	std::vector<classify_result> dest_results;
	dest_bones.reserve(profile.bone_map.size());
	dest_results.reserve(profile.bone_map.size());
	for (auto& [dest_name, bone_data] : profile.bone_map)
	{
		dest_bones.emplace_back(&bone_data);
		dest_results.emplace_back(::classify_core(dest_name));
	}
	::resolve_ambiguous(dest_results);

	//	出力先へ設定
	std::array<bool, BoneCount> is_assigned{};
	size_t assigned_count = 0;
	for (size_t index = 0; index < dest_bones.size(); ++index)
	{
		const humanoid_bone bone = dest_results[index].bone;
		if (bone == humanoid_bone::invalid)
			continue;

		const size_t bone_index = static_cast<size_t>(bone);
		if (!source_bones[bone_index] || is_assigned[bone_index])
			continue;

		is_assigned[bone_index] = true;
		auto& bone_data = *dest_bones[index];
		if (!is_overwrite && !bone_data.target_name.empty())
			continue;

		bone_data.target_name = *source_bones[bone_index];
		++assigned_count;
	}
	return assigned_count;
}
