#include "Engine/Assets/GltfFile.h"

#include <algorithm>
#include <array>

namespace Engine::Gltf
{

const std::vector<GltfFile::Node>& GltfFile::Tree()
{
	if (m_Tree)
		return *m_Tree;
	m_Tree.emplace();
	std::set<int64_t> seen;
	const auto read = [&](const Json& scene)
	{
		for (const Json& index : List(scene, "nodes"))
			ReadNodes(index, index.IsInteger() ? index.AsInteger() : -1, -1, seen);
	};
	const Json::Array& scenes = List(m_Document, "scenes");
	if (const Json* scene = Follow(m_Document, "scene", "scenes"))
		read(*scene);
	else if (!scenes.empty() && !m_Error)
		read(scenes[0]);
	if (!m_Error)
		FindJoints();
	if (!m_Error)
		return *m_Tree;
	// Whoever asks again gets the error again.
	static const std::vector<Node> s_Nothing;
	m_Tree.reset();
	return s_Nothing;
}

void GltfFile::ReadNodes(const Json& from, int64_t index, int parent, std::set<int64_t>& seen)
{
	const Json* json = At(from, index, "nodes");
	if (!json || m_Error)
		return;
	if (!seen.insert(index).second)
		return Fail(from, std::format("nodes[{}] is in the tree twice", index));
	// A file from a program goes a few dozen deep; one that goes on without end would use up the stack.
	int depth = 0;
	for (int at = parent; at >= 0; at = (*m_Tree)[static_cast<size_t>(at)].Parent)
		depth++;
	if (depth > 200)
		return Fail(from, "the tree of nodes is more than 200 deep");

	Node node{.Index = index, .Parent = parent, .Name = OneLine(Text(*json, "name")), .Place = ReadPlace(*json)};
	if (node.Name.empty())
		node.Name = std::format("Node {}", index);
	const int self = static_cast<int>(m_Tree->size());
	m_Tree->push_back(std::move(node));
	for (const Json& child : List(*json, "children"))
		ReadNodes(child, child.IsInteger() ? child.AsInteger() : -1, self, seen);
}

static mat4 ToMatrix(std::span<const float> numbers)
{
	mat4 out(1.0f);
	for (int i = 0; i < 16; i++)
		out[i / 4][i % 4] = numbers[static_cast<size_t>(i)];
	return out;
}

Placement GltfFile::ReadPlace(const Json& node)
{
	Placement place;
	if (const Json& matrix = Member(node, "matrix"); !matrix.IsNull())
	{
		std::array<float, 16> numbers{};
		bool isGood = matrix.IsArray() && matrix.AsArray().size() == 16;
		for (size_t i = 0; isGood && i < 16; i++)
		{
			const Json& number = matrix.AsArray()[i];
			isGood = number.IsNumber() && std::isfinite(static_cast<float>(number.AsReal()));
			numbers[i] = isGood ? static_cast<float>(number.AsReal()) : 0.0f;
		}
		if (!isGood)
			Fail(matrix, "\"matrix\" has to be a list of 16 numbers");
		return FromMatrix(ToMatrix(numbers));
	}
	place.Position = Vector<3>(node, "translation", vec3(0));
	place.Scale = Vector<3>(node, "scale", vec3(1));
	const vec4 turn = Vector<4>(node, "rotation", vec4(0, 0, 0, 1));
	const float length = glm::length(turn);
	if (length > 1e-6f)
		place.Rotation = quat(turn.w / length, turn.x / length, turn.y / length, turn.z / length);
	return place;
}

const GltfFile::Node* GltfFile::FindNode(int64_t index)
{
	const std::vector<Node>& tree = Tree();
	const auto found = std::ranges::find(tree, index, &Node::Index);
	return found == tree.end() ? nullptr : &*found;
}

bool GltfFile::HasSkeleton() const
{
	const auto isFilled = [&](const char* list)
	{
		const Json& elements = Member(m_Document, list);
		return elements.IsArray() && !elements.AsArray().empty();
	};
	return isFilled("skins") || isFilled("animations");
}

// The skeleton is made of the nodes that a skin or an animation names and of all above those.
void GltfFile::FindJoints()
{
	std::vector<Node>& tree = *m_Tree;
	const auto mark = [&](int64_t index)
	{
		const auto found = std::ranges::find(tree, index, &Node::Index);
		if (found == tree.end())
			return false;
		for (int at = static_cast<int>(found - tree.begin()); at >= 0; at = tree[static_cast<size_t>(at)].Parent)
			tree[static_cast<size_t>(at)].Joint = 0;
		return true;
	};
	for (const Json& skin : List(m_Document, "skins"))
		for (const Json& joint : List(skin, "joints"))
			if (!mark(joint.IsInteger() ? joint.AsInteger() : -1))
				Fail(joint, std::format("a skin names the node {}, which is not in the scene",
								WriteJson(joint, JsonStyle::Compact)));
	for (const Json& animation : List(m_Document, "animations"))
		for (const Json& channel : List(animation, "channels"))
			mark(Integer(Member(channel, "target"), "node", -1));
	std::set<std::string> taken;
	m_Joints.clear();
	for (Node& node : tree)
	{
		if (node.Joint < 0)
			continue;
		std::string name = node.Name;
		for (int number = 2; !taken.insert(name).second; number++)
			name = std::format("{} {}", node.Name, number);
		node.Joint = static_cast<int>(m_Joints.size());
		m_Joints.push_back(name);
	}
}

std::shared_ptr<const Model> GltfFile::ReadModel()
{
	auto model = std::make_shared<Model>();
	const std::vector<Node>& tree = Tree();
	// A mesh that is bound to joints goes where they go, wherever its own node is.
	const auto isLooseSkin = [&](const Json& json)
	{ return !Member(json, "skin").IsNull() && !Member(json, "mesh").IsNull() && List(json, "children").empty(); };
	const auto jsonOf = [&](const Node& node) -> const Json&
	{ return List(m_Document, "nodes")[static_cast<size_t>(node.Index)]; };
	// Of the joints only those become entities that carry something.
	std::vector<bool> isNeeded(tree.size());
	for (size_t i = 0; i < tree.size(); i++)
	{
		const Json& json = jsonOf(tree[i]);
		const bool isLoose = isLooseSkin(json);
		isNeeded[i] = tree[i].Joint < 0 || !Member(json, "mesh").IsNull() || !Member(json, "camera").IsNull() ||
					  !Extension(json, "KHR_lights_punctual").IsNull();
		if (const int parent = tree[i].Parent; tree[i].Joint < 0 && parent >= 0 && !isLoose)
			isNeeded[static_cast<size_t>(parent)] = true;
	}
	std::vector<mat4> places;
	std::vector<int> entities(tree.size(), -1);
	for (size_t i = 0; i < tree.size() && !m_Error; i++)
	{
		const Node& from = tree[i];
		const Json& json = jsonOf(from);
		const mat4 local = Engine::ToMatrix(from.Place);
		places.push_back(from.Parent < 0 ? local : places[static_cast<size_t>(from.Parent)] * local);
		if (!isNeeded[i])
			continue;
		ModelNode node{.Name = from.Name};
		if (from.Joint >= 0)
		{
			node.Joint = m_Joints[static_cast<size_t>(from.Joint)];
			node.Place = FromMatrix(places.back());
		}
		else if (!isLooseSkin(json))
		{
			node.Parent = from.Parent < 0 ? -1 : entities[static_cast<size_t>(from.Parent)];
			node.Place = from.Place;
		}
		if (Follow(json, "mesh", "meshes"))
			node.Mesh = IdOf("meshes", Mesh::s_AssetKind, Integer(json, "mesh", -1));
		ReadCamera(json, node);
		ReadLight(json, node);
		entities[i] = static_cast<int>(model->Nodes.size());
		model->Nodes.push_back(std::move(node));
	}
	if (HasSkeleton())
		model->Skeleton = SkeletonId();
	for (const std::string& name : m_Names.at("animations"))
		model->Animations.push_back({name, PartId(m_Id, Animation::s_AssetKind, name)});
	return model;
}

std::shared_ptr<const Skeleton> GltfFile::ReadSkeleton()
{
	auto skeleton = std::make_shared<Skeleton>();
	const std::vector<Node>& tree = Tree();
	for (const Node& node : tree)
		if (node.Joint >= 0)
			skeleton->Joints.push_back({m_Joints[static_cast<size_t>(node.Joint)],
				node.Parent < 0 ? -1 : tree[static_cast<size_t>(node.Parent)].Joint, node.Place});
	return skeleton;
}

// ---------------------------------------------------------------------------------------------------------------------

const Json* GltfFile::FindSkin(int64_t mesh, const std::string& name)
{
	const Json* skin = nullptr;
	int64_t first = -1;
	for (const Json& node : List(m_Document, "nodes"))
	{
		if (Integer(node, "mesh", -1) != mesh || Member(node, "skin").IsNull())
			continue;
		const int64_t index = Integer(node, "skin", -1);
		if (!skin)
		{
			skin = Follow(node, "skin", "skins");
			first = index;
		}
		else if (index != first)
		{
			Log::Warning("Assets", "{}: the mesh '{}' is used with several skins; it follows the first",
				PathToUtf8(m_Path.filename()), name);
			break;
		}
	}
	return skin;
}

void GltfFile::ReadSkinJoints(const Json& skin, Mesh& mesh)
{
	const Json::Array& joints = List(skin, "joints");
	Elements matrices;
	if (const int64_t accessor = Integer(skin, "inverseBindMatrices", -1); accessor >= 0)
	{
		matrices = ReadFloats(skin, accessor);
		if (!m_Error && (matrices.Components != 16 || matrices.Count < joints.size()))
			Fail(skin,
				std::format("\"inverseBindMatrices\" has to have a matrix for each of the {} joints", joints.size()));
	}
	if (joints.empty() || joints.size() > 65535)
		Fail(skin, std::format("a skin has {} joints; it has to have 1 to 65535", joints.size()));
	for (size_t i = 0; i < joints.size() && !m_Error; i++)
	{
		const Node* node = FindNode(joints[i].IsInteger() ? joints[i].AsInteger() : -1);
		if (!node)
			return;
		mesh.SkinJoints.push_back({m_Joints[static_cast<size_t>(node->Joint)],
			matrices.Count > 0 ? ToMatrix(std::span(matrices.Values).subspan(i * 16, 16)) : mat4(1.0f), {}});
	}
}

std::vector<VertexSkin> GltfFile::ReadWeights(const Json& attributes, size_t vertices, size_t joints)
{
	struct Influence
	{
		float Weight;
		uint16_t Joint;
	};
	std::vector<std::vector<Influence>> all(vertices);
	for (int set = 0;; set++)
	{
		const std::string jointsName = std::format("JOINTS_{}", set), weightsName = std::format("WEIGHTS_{}", set);
		if (Member(attributes, jointsName.c_str()).IsNull() || Member(attributes, weightsName.c_str()).IsNull())
			break;
		const std::vector<vec4> names = Attribute<vec4>(attributes, jointsName.c_str(), vertices, 4);
		const std::vector<vec4> weights = Attribute<vec4>(attributes, weightsName.c_str(), vertices, 4);
		if (m_Error)
			return {};
		for (size_t i = 0; i < vertices; i++)
			for (int part = 0; part < 4; part++)
			{
				if (!(weights[i][part] > 0))
					continue;
				const float joint = names[i][part];
				if (joint < 0 || joint >= static_cast<float>(joints))
				{
					Fail(attributes, std::format("a vertex follows joint {} of {}", joint, joints));
					return {};
				}
				all[i].push_back({weights[i][part], static_cast<uint16_t>(joint)});
			}
	}
	std::vector<VertexSkin> out(vertices);
	for (size_t i = 0; i < vertices; i++)
	{
		// The strongest four, and they share what the others had.
		std::vector<Influence>& of = all[i];
		std::ranges::stable_sort(of, std::ranges::greater(), &Influence::Weight);
		of.resize(std::min<size_t>(of.size(), 4));
		if (of.empty())
			of.push_back({1, 0});
		float sum = 0;
		for (const Influence& influence : of)
			sum += influence.Weight;
		int left = 65535;
		for (size_t part = of.size(); part-- > 0;) // The strongest last: it takes what rounding leaves.
		{
			const int weight = part == 0 ? left : static_cast<int>(std::lround(of[part].Weight / sum * 65535));
			out[i].Joints[part] = of[part].Joint;
			out[i].Weights[part] = static_cast<uint16_t>(weight);
			left -= weight;
		}
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

// `convert` makes a value out of four numbers, of which a vector has the first three.
template <class T, class Convert>
AnimationChannel<T> GltfFile::ReadChannel(const Json& sampler, Convert&& convert)
{
	constexpr int components = std::is_same_v<T, quat> ? 4 : 3;
	// Cubic pieces become straight ones of this length.
	constexpr float pieceSeconds = 1.0f / 60;
	AnimationChannel<T> out;
	const int64_t input = Integer(sampler, "input", -1), output = Integer(sampler, "output", -1);
	if (input < 0 || output < 0)
		Fail(sampler, "a sampler needs \"input\" and \"output\"");
	const std::string way = Text(sampler, "interpolation");
	if (!way.empty() && way != "LINEAR" && way != "STEP" && way != "CUBICSPLINE")
		Fail(sampler, std::format("\"interpolation\" has to be LINEAR, STEP or CUBICSPLINE, not {}", way));
	const Elements times = m_Error ? Elements() : ReadFloats(sampler, input);
	const Elements values = m_Error ? Elements() : ReadFloats(sampler, output);
	const size_t perKey = way == "CUBICSPLINE" ? 3 : 1, count = times.Count;
	if (!m_Error && (times.Components != 1 || values.Components != components || values.Count != count * perKey))
		Fail(sampler, std::format("a sampler has {} times and {} values of {} numbers; it has to have {} of {}", count,
						  values.Count, values.Components, count * perKey, components));
	for (size_t i = 0; i < count && !m_Error; i++)
		if (times.Values[i] < 0 || (i > 0 && !(times.Values[i] > times.Values[i - 1])))
			Fail(sampler, std::format("the times of a sampler have to grow, but {} s comes after {} s", times.Values[i],
							  i > 0 ? times.Values[i - 1] : 0.0f));
	if (m_Error)
		return out;
	const auto read = [&](size_t element)
	{
		vec4 numbers(0);
		for (int i = 0; i < components; i++)
			numbers[i] = values.Values[element * components + static_cast<size_t>(i)];
		return numbers;
	};
	const auto add = [&](float seconds, vec4 numbers)
	{
		out.Times.push_back(seconds);
		out.Values.push_back(convert(numbers));
	};
	for (size_t i = 0; i < count; i++)
	{
		const float seconds = times.Values[i];
		const vec4 value = read(i * perKey + perKey / 2);
		add(seconds, value);
		if (i + 1 == count)
			break;
		const float next = times.Values[i + 1], span = next - seconds;
		if (way == "STEP")
			add(next, value);
		if (perKey == 1)
			continue;
		// Hermite, with the slopes that stand after this value and before the next.
		const vec4 leaves = read(i * 3 + 2) * span, arrives = read((i + 1) * 3) * span, to = read((i + 1) * 3 + 1);
		const int pieces = std::max(static_cast<int>(std::ceil(span / pieceSeconds)), 1);
		for (int piece = 1; piece < pieces; piece++)
		{
			const float t = static_cast<float>(piece) / static_cast<float>(pieces), t2 = t * t, t3 = t2 * t;
			add(seconds + span * t, value * (2 * t3 - 3 * t2 + 1) + leaves * (t3 - 2 * t2 + t) +
										to * (3 * t2 - 2 * t3) + arrives * (t3 - t2));
		}
	}
	return out;
}

std::shared_ptr<const Animation> GltfFile::ReadAnimation(const Json& json, const std::string& name)
{
	auto animation = std::make_shared<Animation>();
	animation->Skeleton = SkeletonId();
	const Json::Array& samplers = List(json, "samplers");
	std::map<int, size_t> trackOf; // By joint.
	bool hasMorphs = false;
	for (const Json& channel : List(json, "channels"))
	{
		const Json& target = Member(channel, "target");
		const std::string path = Text(target, "path");
		const Node* node = FindNode(Integer(target, "node", -1));
		hasMorphs = hasMorphs || path == "weights";
		if (m_Error || !node || (path != "translation" && path != "rotation" && path != "scale"))
			continue;
		const int64_t index = Integer(channel, "sampler", -1);
		if (index < 0 || static_cast<size_t>(index) >= samplers.size())
		{
			Fail(channel, std::format("there is no sampler {}: the animation has {}", index, samplers.size()));
			break;
		}
		const Json& sampler = samplers[static_cast<size_t>(index)];
		const auto [place, isNew] = trackOf.try_emplace(node->Joint, animation->Tracks.size());
		if (isNew)
			animation->Tracks.push_back({.Joint = m_Joints[static_cast<size_t>(node->Joint)], .Rest = node->Place});
		AnimationTrack& track = animation->Tracks[place->second];
		const auto vector = [](vec4 v) { return vec3(v); };
		if (path == "translation")
			track.Position = ReadChannel<vec3>(sampler, vector);
		else if (path == "scale")
			track.Scale = ReadChannel<vec3>(sampler, vector);
		else
			track.Rotation = ReadChannel<quat>(sampler,
				[](vec4 v)
				{
					const float length = glm::length(v);
					return length > 1e-6f ? quat(v.w / length, v.x / length, v.y / length, v.z / length)
										  : quat(1, 0, 0, 0);
				});
	}
	if (hasMorphs)
		Log::Warning("Assets", "{}: the animation '{}' changes the shape of a mesh, which is not supported",
			PathToUtf8(m_Path.filename()), name);

	// Many programs begin at frame 1. A loop would wait there each time, so the clip begins with its first key.
	float begin = std::numeric_limits<float>::infinity(), end = 0;
	const auto each = [&](auto&& run)
	{
		for (AnimationTrack& track : animation->Tracks)
		{
			run(track.Position);
			run(track.Rotation);
			run(track.Scale);
		}
	};
	each(
		[&](const auto& channel)
		{
			if (channel.IsEmpty())
				return;
			begin = std::min(begin, channel.Times.front());
			end = std::max(end, channel.Times.back());
		});
	each(
		[&](auto& channel)
		{
			for (float& time : channel.Times)
				time -= begin;
			channel.Finish();
		});
	animation->Seconds = std::max(end - (std::isfinite(begin) ? begin : 0.0f), 0.0f);
	return animation;
}

// ---------------------------------------------------------------------------------------------------------------------

void GltfFile::ReadCamera(const Json& node, ModelNode& out)
{
	const Json* json = Follow(node, "camera", "cameras");
	if (!json)
		return;
	Camera camera;
	if (Text(*json, "type") == "orthographic")
	{
		const Json& values = Member(*json, "orthographic");
		camera.Kind = Projection::Orthographic;
		camera.Height = std::max(Real(values, "ymag", 5) * 2, 0.001f);
		camera.Near = std::max(Real(values, "znear", 0.1f), 0.001f);
	}
	else
	{
		const Json& values = Member(*json, "perspective");
		camera.FieldOfView = std::clamp(glm::degrees(Real(values, "yfov", 1)), 1.0f, 170.0f);
		camera.Near = std::max(Real(values, "znear", 0.1f), 0.001f);
	}
	out.Extra = camera;
}

void GltfFile::ReadLight(const Json& node, ModelNode& out)
{
	const Json& use = Extension(node, "KHR_lights_punctual");
	if (use.IsNull())
		return;
	const Json& lights = Extension(m_Document, "KHR_lights_punctual");
	const int64_t index = Integer(use, "light", -1);
	const Json::Array& all = List(lights, "lights");
	if (index < 0 || static_cast<size_t>(index) >= all.size())
		return Fail(use, std::format("there is no light {}: the file has {}", index, all.size()));
	const Json& json = all[static_cast<size_t>(index)];
	const std::string kind = Text(json, "type");
	const vec3 color = glm::max(Vector<3>(json, "color", vec3(1)), vec3(0));
	const float intensity = std::max(Real(json, "intensity", 1), 0.0f);
	// Without a range glTF's lights reach everywhere; ours end where hardly anything is left of them.
	const float brightest = intensity * std::max({color.x, color.y, color.z});
	const float range = std::max(Real(json, "range", std::clamp(std::sqrt(brightest / 0.005f), 0.01f, 1000.0f)), 0.01f);
	if (kind == "directional")
	{
		DirectionalLight light;
		light.Color = color;
		light.Intensity = intensity;
		out.Extra = light;
	}
	else if (kind == "point")
	{
		PointLight light;
		light.Color = color;
		light.Intensity = intensity;
		light.Range = range;
		out.Extra = light;
	}
	else if (kind == "spot")
	{
		const Json& cone = Member(json, "spot");
		SpotLight light;
		light.Color = color;
		light.Intensity = intensity;
		light.Range = range;
		light.OuterAngle = std::clamp(glm::degrees(Real(cone, "outerConeAngle", 0.7853982f)), 0.1f, 89.0f);
		light.InnerAngle = std::clamp(glm::degrees(Real(cone, "innerConeAngle", 0)), 0.0f, light.OuterAngle);
		out.Extra = light;
	}
	else
		Fail(json, std::format("a light has the type '{}'; it has to be directional, point or spot", kind));
}

} // namespace Engine::Gltf
