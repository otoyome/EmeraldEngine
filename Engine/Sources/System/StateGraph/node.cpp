#include "System/StateGraph/node.h"
#include "System/StateGraph/layer.h"

namespace state_graph
{
	core::hash_key generate_path_hash(std::string_view full_path)
	{
		//	"." で区切った名前のハッシュを先頭から順に合成する
		size_t end = full_path.find('.');
		core::hash_key hash = core::generate_hash(full_path.substr(0, end));
		while (end != std::string_view::npos)
		{
			const size_t begin = end + 1;
			end = full_path.find('.', begin);
			hash = core::hash_combine(hash, core::generate_hash(full_path.substr(begin, end - begin)));
		}
		return hash;
	}

	/////////////////////////////////////////////////////////////////////////////////////////////////////////
	void node::set_notifies(std::string_view enter, std::string_view exit)
	{
		enter_notify = enter.empty() ? 0 : core::generate_hash(enter);
		exit_notify = exit.empty() ? 0 : core::generate_hash(exit);
	}

	/////////////////////////////////////////////////////////////////////////////////////////////////////////
	seconds state_node::compute_length_seconds(const active_state& state) const
	{
		//	長さを重みで平均する
		float length = 0.0f;
		for (const blend_weight& child : state.blend_weights)
			length += compute_child_length_seconds(child.name).value * child.weight;
		return { length };
	}

	/////////////////////////////////////////////////////////////////////////////////////////////////////////
	machine_node::machine_node()
	{
	}

	machine_node::~machine_node()
	{
		clear_children();
	}

	void machine_node::on_finalize()
	{
		clear_children();
	}

	bool machine_node::add_child(std::shared_ptr<state_graph::node> node)
	{
		if (!node)
			return false;

		node->parent = this;
		node->depth = get_depth() + 1;
		node->on_initialize();
		children.emplace_back(node);
		return true;
	}

	void machine_node::clear_children()
	{
		for (auto& child : children)
		{
			child->on_finalize();
			child->parent = nullptr;
		}
		children.clear();
	}

}	//	namespace state_graph
