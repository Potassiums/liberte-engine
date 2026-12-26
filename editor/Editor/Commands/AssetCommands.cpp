#include "Editor/Commands/AssetCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Commands/SoundCommands.h"
#include "Editor/Session.h"
#include "Engine/Animation/Animation.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Schema.h"
#include "Engine/Render/PlaceModel.h"
#include "Engine/World/Prefab.h"

#include <algorithm>
#include <format>
#include <map>
#include <set>

namespace Engine::Editor
{

namespace
{

struct ListArguments
{
	std::string Name = "*";
	std::string Path = "*";
	std::string Kind;
	int Most = 500;
};
void Describe(StructBuilder<ListArguments>& type)
{
	type.Name("ListArguments");
	type.Field("Name", &ListArguments::Name, {.Note = "* stands for any text: Crate*"});
	type.Field("Path", &ListArguments::Path, {.Note = "Of the file, from the project's folder: Models/*"});
	type.Field("Kind", &ListArguments::Kind,
		{.Note = "Prefab, Model, Mesh, Material, Shader, Texture, Skeleton, Animation, Sound, ParticleEffect. Empty: "
				 "all"});
	type.Field("Most", &ListArguments::Most, {.Note = "At most so many are returned", .Min = 1});
}

struct ReadArguments
{
	std::vector<AssetId> Assets;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments").Field("Assets", &ReadArguments::Assets, {.IsRequired = true, .AssetKind = AnyAssetKind});
}

struct ImportArguments
{
	std::vector<std::string> Files;
	std::string Folder;
	bool Overwrite = false;
};
void Describe(StructBuilder<ImportArguments>& type)
{
	type.Name("ImportArguments");
	type.Field("Files", &ImportArguments::Files, {.Note = "Their whole paths", .IsRequired = true});
	type.Field("Folder", &ImportArguments::Folder,
		{.Note = "Where they go in the project: Models/Crate. Made if need be. Empty: the project's folder itself"});
	type.Field("Overwrite", &ImportArguments::Overwrite,
		{.Note = "True: other files of these names may be replaced. They keep their ids"});
}

struct CreateArguments
{
	std::string Path;
	AssetId From;
	Json Values = Json::MakeObject();
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field("Path", &CreateArguments::Path,
		{.Note = "From the project's folder. Its ending says what is made: Materials/Red.material or "
				 "Clips/Walk.animation",
			.IsRequired = true});
	type.Field("From", &CreateArguments::From,
		{.Note = "Begins as a copy of this one, which may be a part of a model's file. Null: with default values",
			.AssetKind = AnyAssetKind});
	type.Field("Values", &CreateArguments::Values,
		{.Note = "An object: the path of each field with its value, as in {\"Color\": [1, 0, 0, 1], \"Roughness\": "
				 "0.3}"});
}

struct SetArguments
{
	AssetId Asset;
	Json Values;
};
void Describe(StructBuilder<SetArguments>& type)
{
	type.Name("SetArguments");
	type.Field("Asset", &SetArguments::Asset, {.IsRequired = true, .AssetKind = AnyAssetKind});
	type.Field("Values", &SetArguments::Values,
		{.Note = "An object: the path of each field to change with its new value, as in {\"Roughness\": 0.3}",
			.IsRequired = true});
}

struct MoveArguments
{
	AssetId Asset;
	std::string Path;
};
void Describe(StructBuilder<MoveArguments>& type)
{
	type.Name("MoveArguments");
	type.Field("Asset", &MoveArguments::Asset, {.IsRequired = true, .AssetKind = AnyAssetKind});
	type.Field("Path", &MoveArguments::Path,
		{.Note = "The new one, with the file's name, from the project's folder", .IsRequired = true});
}

struct PlaceArguments
{
	AssetId Model;
	std::string Name;
	EntityId Parent;
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Scale{1.0f};
};
void Describe(StructBuilder<PlaceArguments>& type)
{
	type.Name("PlaceArguments");
	type.Field("Model", &PlaceArguments::Model, {.IsRequired = true, .AssetKind = "Model"});
	type.Field("Name", &PlaceArguments::Name, {.Note = "Empty: the model's"});
	type.Field("Parent", &PlaceArguments::Parent, {.Note = "Null: at the top"});
	type.Field("Position", &PlaceArguments::Position, {.Unit = "m"});
	type.Field("Rotation", &PlaceArguments::Rotation);
	type.Field("Scale", &PlaceArguments::Scale);
}

// ---------------------------------------------------------------------------------------------------------------------

Json DescribeAsset(const AssetEntry& entry)
{
	Json out = Json::MakeObject(
		{{"Asset", entry.Id.ToText()}, {"Kind", entry.Kind}, {"Name", entry.Name}, {"Path", TextOrNull(entry.Path)}});
	if (entry.Whole && !entry.Path.empty())
		out.Set("PartOf", entry.Whole.ToText());
	if (!entry.Provider.empty())
		out.Set("Provider", entry.Provider);
	if (!entry.Problem.empty())
		out.Set("Problem", entry.Problem);
	return out;
}

Json PartsOf(const AssetDatabase& assets, AssetId file)
{
	Json parts = Json::MakeArray();
	for (const AssetEntry* entry : assets.All())
		if (entry->Whole == file)
			parts.Append(
				Json::MakeObject({{"Asset", entry->Id.ToText()}, {"Kind", entry->Kind}, {"Name", entry->Name}}));
	return parts;
}

Json DescribeBox(const Bounds& box)
{
	if (box.IsEmpty())
		return {};
	return Json::MakeObject({{"Min", ToJson(box.Min)}, {"Max", ToJson(box.Max)}});
}

Result<const AssetEntry*> FindAsset(const AssetDatabase& assets, AssetId id)
{
	if (const AssetEntry* entry = assets.Find(id))
		return entry;
	return Error{std::format("there is no asset {}. Asset.List lists those there are", id.ToText())};
}

Result<const AssetEntry*> FindWholeFile(const AssetDatabase& assets, AssetId id)
{
	const Result<const AssetEntry*> entry = FindAsset(assets, id);
	if (entry && (*entry)->Path.empty())
		return Error{std::format("the {} '{}' belongs to the engine", (*entry)->Kind, (*entry)->Name)};
	if (entry && !(*entry)->Provider.empty())
		return Error{std::format("the {} '{}' lies outside of the project and comes from {}", (*entry)->Kind,
			(*entry)->Name, (*entry)->Provider)};
	if (entry && (*entry)->Whole)
		return Error{std::format("the {} '{}' is only a part of {}, which is {}", (*entry)->Kind, (*entry)->Name,
			(*entry)->Path, (*entry)->Whole.ToText())};
	return entry;
}

std::string NameExtensions(const AssetDatabase& assets, bool isCreating)
{
	std::vector<std::string> all;
	for (const AssetImporter& importer : assets.Importers())
		if (!isCreating || importer.Content)
			all.insert(all.end(), importer.Extensions.begin(), importer.Extensions.end());
	return JoinWords(all, "or");
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Json> ListAssets(const AssetDatabase& assets, const ListArguments& arguments)
{
	const std::vector<const AssetEntry*> all = assets.All();
	std::set<std::string> kinds;
	for (const AssetImporter& importer : assets.Importers())
		kinds.insert(importer.Kind);
	for (const AssetEntry* entry : all)
		kinds.insert(entry->Kind);
	if (!arguments.Kind.empty() && !kinds.contains(arguments.Kind))
	{
		const std::vector<std::string> known(kinds.begin(), kinds.end());
		return Error{std::format("there is no kind of assets '{}'. There are {}", arguments.Kind, JoinWords(known))};
	}
	Json list = Json::MakeArray();
	int count = 0;
	for (const AssetEntry* entry : all)
	{
		if ((!arguments.Kind.empty() && entry->Kind != arguments.Kind) ||
			!MatchesPattern(entry->Name, arguments.Name) || !MatchesPattern(entry->Path, arguments.Path))
			continue;
		if (++count <= arguments.Most)
			list.Append(DescribeAsset(*entry));
	}
	return Json::MakeObject({{"Assets", std::move(list)}, {"Count", count}});
}

// What somebody wants to know who cannot look at it.
Result<Json> ReadFacts(AssetDatabase& assets, const AssetEntry& entry)
{
	Json facts = Json::MakeObject();
	if (entry.Kind == Texture::s_AssetKind)
	{
		const Result<std::shared_ptr<const Texture>> texture = assets.Load<Texture>(entry.Id);
		if (!texture)
			return texture.GetError();
		const bool isHdr = (*texture)->IsHdr();
		facts.Set("Width", isHdr ? (*texture)->Light.Width : (*texture)->Picture.Width);
		facts.Set("Height", isHdr ? (*texture)->Light.Height : (*texture)->Picture.Height);
		facts.Set("IsHdr", isHdr);
	}
	else if (entry.Kind == Mesh::s_AssetKind)
	{
		const Result<std::shared_ptr<const Mesh>> mesh = assets.Load<Mesh>(entry.Id);
		if (!mesh)
			return mesh.GetError();
		Json materials = Json::MakeArray();
		for (const MeshPart& part : (*mesh)->Parts)
			materials.Append(part.Material ? Json(part.Material.ToText()) : Json());
		facts.Set("Vertices", static_cast<int64_t>((*mesh)->Positions.size()));
		facts.Set("Triangles", static_cast<int64_t>((*mesh)->Indices.size() / 3));
		facts.Set("Box", DescribeBox((*mesh)->Box));
		facts.Set("Materials", std::move(materials));
		facts.Set("Joints", static_cast<int64_t>((*mesh)->SkinJoints.size()));
	}
	else if (entry.Kind == Model::s_AssetKind)
	{
		const Result<std::shared_ptr<const Model>> model = assets.Load<Model>(entry.Id);
		if (!model)
			return model.GetError();
		Bounds box;
		std::vector<mat4> places;
		for (const ModelNode& node : (*model)->Nodes)
		{
			const mat4 parent = node.Parent < 0 ? mat4(1.0f) : places[static_cast<size_t>(node.Parent)];
			places.push_back(parent * ToMatrix(node.Place));
			if (!node.Mesh)
				continue;
			const Result<std::shared_ptr<const Mesh>> mesh = assets.Load<Mesh>(node.Mesh);
			if (!mesh)
				return mesh.GetError();
			box.Add(Transformed((*mesh)->Box, places.back()));
		}
		facts.Set("Entities", static_cast<int64_t>((*model)->Nodes.size() + 1));
		facts.Set("Box", DescribeBox(box));
		facts.Set("Skeleton", ToJson((*model)->Skeleton));
		Json animations = Json::MakeArray();
		for (const ModelAnimation& animation : (*model)->Animations)
			animations.Append(Json::MakeObject({{"Name", animation.Name}, {"Asset", animation.Clip.ToText()}}));
		facts.Set("Animations", std::move(animations));
	}
	else if (entry.Kind == Skeleton::s_AssetKind)
	{
		const Result<std::shared_ptr<const Skeleton>> skeleton = assets.Load<Skeleton>(entry.Id);
		if (!skeleton)
			return skeleton.GetError();
		Json joints = Json::MakeArray();
		for (const SkeletonJoint& joint : (*skeleton)->Joints)
			joints.Append(Json::MakeObject({{"Name", joint.Name},
				{"Parent",
					joint.Parent < 0 ? Json() : Json((*skeleton)->Joints[static_cast<size_t>(joint.Parent)].Name)}}));
		facts.Set("Joints", std::move(joints));
	}
	else if (entry.Kind == Animation::s_AssetKind)
	{
		const Result<std::shared_ptr<const Animation>> clip = assets.Load<Animation>(entry.Id);
		if (!clip)
			return clip.GetError();
		facts.Set("Seconds", (*clip)->Seconds);
		facts.Set("Joints", static_cast<int64_t>((*clip)->Tracks.size()));
		facts.Set("Events", static_cast<int64_t>((*clip)->Events.size()));
	}
	else if (entry.Kind == Sound::s_AssetKind)
	{
		const Result<std::shared_ptr<const Sound>> sound = assets.Load<Sound>(entry.Id);
		if (!sound)
			return sound.GetError();
		facts = DescribeSound(**sound);
	}
	return facts;
}

Result<Json> ReadAssets(AssetDatabase& assets, const ReadArguments& arguments)
{
	Json list = Json::MakeArray();
	for (const AssetId id : arguments.Assets)
	{
		const Result<const AssetEntry*> entry = FindAsset(assets, id);
		if (!entry)
			return entry.GetError();
		Json out = DescribeAsset(**entry);
		if (!(*entry)->Whole)
			out.Set("Parts", PartsOf(assets, id));
		std::string problem;
		if (assets.EditableTypeOf(id))
		{
			if (const Result<AnyValue> values = assets.ReadValues(id))
			{
				Json fields = ToJson(values->GetType(), values->Data());
				if ((*entry)->Kind == Animation::s_AssetKind)
					fields.Remove("Joints"); // Thousands of keys, which Animation.Read tells for those who want them.
				out.Set("Values", std::move(fields));
			}
			else
				problem = values.GetError().Describe();
		}
		else if ((*entry)->Kind == Material::s_AssetKind)
		{
			if (const Result<std::shared_ptr<const Material>> material = assets.Load<Material>(id))
				out.Set("Values", ToJson(**material));
			else
				problem = material.GetError().Describe();
		}
		if (const Result<Json> facts = ReadFacts(assets, **entry); !facts)
			problem = facts.GetError().Describe();
		else if (!facts->AsObject().empty())
			out.Set("Facts", *facts);
		if (!problem.empty())
			out.Set("Problem", problem);
		list.Append(std::move(out));
	}
	assets.CloseFiles();
	return Json::MakeObject({{"Assets", std::move(list)}});
}

Result<Json> ListKinds(const AssetDatabase& assets)
{
	Json kinds = Json::MakeArray();
	for (const AssetImporter& importer : assets.Importers())
	{
		Json extensions = Json::MakeArray();
		for (const std::string& extension : importer.Extensions)
			extensions.Append(extension);
		const Type* values = importer.Content ? importer.Content : importer.Settings;
		Json out = Json::MakeObject({{"Kind", importer.Kind}, {"Extensions", std::move(extensions)},
			{"CanBeCreated", importer.Content != nullptr}, {"Values", values ? MakeSchema(*values) : Json()}});
		if (!importer.Owner.empty())
			out.Set("Plugin", importer.Owner);
		kinds.Append(std::move(out));
	}
	return Json::MakeObject({{"Kinds", std::move(kinds)}});
}

// ---------------------------------------------------------------------------------------------------------------------

// Which file goes where, for the asset files and for those they do not work without.
struct Copies
{
	std::map<std::filesystem::path, std::filesystem::path> FromByTo;
	std::vector<std::filesystem::path> Assets; // Where the asset files go.
	std::vector<Error> Problems;               // That don't stop it.

	Result<void> Add(const std::filesystem::path& from, const std::filesystem::path& to)
	{
		const auto [there, isNew] = FromByTo.emplace(to, from);
		if (!isNew && there->second != from)
			return Error{std::format("{} and {} would both become the same file. Import them into different folders",
				PathToUtf8(there->second), PathToUtf8(from))};
		return {};
	}
};

Result<void> PlanImport(const Session& session, const std::string& name, const std::string& folder, Copies& copies)
{
	std::error_code code;
	const std::filesystem::path from = std::filesystem::weakly_canonical(PathFromUtf8(name), code);
	if (name.empty() || code || !std::filesystem::is_regular_file(from, code))
		return Error{"there is no such file", name};
	if (FindInside(session.ProjectFolder(), from))
		return Error{"is in the project already. Asset.Refresh finds what was put there", name};
	const AssetImporter* importer = session.Assets().ImporterFor(from);
	if (!importer)
		return Error{
			std::format("cannot be imported: it has to end in {}", NameExtensions(session.Assets(), false)), name};
	const Result<std::filesystem::path> to =
		session.Assets().PlaceOf(PathToUtf8(PathFromUtf8(folder) / from.filename()));
	if (!to)
		return to.GetError();
	if (const Result<void> good = copies.Add(from, *to); !good)
		return good;
	copies.Assets.push_back(*to);
	if (!importer->ListCompanions)
		return {};
	const Result<std::vector<std::string>> companions = importer->ListCompanions(from);
	if (!companions)
		return companions.GetError();
	for (const std::string& companion : *companions)
	{
		const std::filesystem::path source = (from.parent_path() / PathFromUtf8(companion)).lexically_normal();
		if (!std::filesystem::is_regular_file(source, code))
		{
			copies.Problems.push_back({std::format("needs {}, which is not there", companion), name});
			continue;
		}
		const Result<std::filesystem::path> target =
			FindInside(session.ProjectFolder(), (to->parent_path() / PathFromUtf8(companion)).lexically_normal());
		if (!target)
			return Error{std::format("uses {}, which would lie outside of the project. A Folder further down inside of "
									 "it leaves room for that",
							 companion),
				name};
		if (const Result<void> good = copies.Add(source, *target); !good)
			return good;
	}
	return {};
}

Result<Json> Import(Session& session, const ImportArguments& arguments)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	Copies copies;
	for (const std::string& file : arguments.Files)
		if (const Result<void> good = PlanImport(session, file, arguments.Folder, copies); !good)
			return good.GetError();

	// Nothing is written before it is certain that everything may be.
	std::error_code code;
	for (auto copy = copies.FromByTo.begin(); copy != copies.FromByTo.end();)
	{
		const auto& [to, from] = *copy;
		if (!std::filesystem::exists(to, code))
		{
			++copy;
			continue;
		}
		const Result<std::vector<std::byte>> before = ReadFile(to), now = ReadFile(from);
		if (before && now && *before == *now)
		{
			copy = copies.FromByTo.erase(copy);
			continue;
		}
		if (!arguments.Overwrite)
			return Error{"is there already and is another file. Overwrite: true replaces it", session.NameFile(to)};
		++copy;
	}
	AssetDatabase& assets = session.Assets();
	for (const auto& [to, from] : copies.FromByTo)
	{
		const Result<std::vector<std::byte>> bytes = ReadFile(from);
		const Result<void> good = bytes ? WriteFile(to, *bytes) : bytes.GetError();
		if (!good)
		{
			assets.Refresh(); // Some may be there by now.
			return good.GetError();
		}
	}
	assets.Refresh();
	Json list = Json::MakeArray();
	for (const std::filesystem::path& to : copies.Assets)
		if (const AssetEntry* entry = assets.FindFile(session.NameFile(to)))
		{
			Json out = DescribeAsset(*entry);
			out.Set("Parts", PartsOf(assets, entry->Id));
			list.Append(std::move(out));
		}
	return Json::MakeObject({{"Assets", std::move(list)}, {"Problems", ToAnswer(copies.Problems)}});
}

Result<Json> Create(Session& session, const CreateArguments& arguments)
{
	AssetDatabase& assets = session.Assets();
	const AssetImporter* importer = assets.ImporterFor(PathFromUtf8(arguments.Path));
	if (!importer || !importer->Content)
		return Error{std::format("'{}' has to end in {}: other kinds of files are not made here", arguments.Path,
			NameExtensions(assets, true))};
	if (importer->Kind == Prefab::s_AssetKind && arguments.Values != Json::MakeObject())
		return Error{"a prefab is made without Values. Prefab.Create makes one of an entity, and Scene.Open opens it"};
	const Type& type = *importer->Content;
	AnyValue content(type);
	if (arguments.From)
	{
		const Result<std::shared_ptr<const void>> from = assets.Load(arguments.From, importer->Kind);
		if (!from)
			return from.GetError();
		if (!importer->MakeContent)
			content = AnyValue(type, from->get());
		else if (assets.EditableTypeOf(arguments.From) == &type) // As it was made, not as it was loaded.
		{
			Result<AnyValue> made = assets.ReadValues(arguments.From);
			if (!made)
				return made.GetError();
			content = made.Take();
		}
		else
			importer->MakeContent(from->get(), content.Data());
	}
	else if (importer->StartContent)
		importer->StartContent(PathToUtf8(PathFromUtf8(arguments.Path).stem()), content.Data());
	if (const Result<void> good = SetFields(type, content.Data(), arguments.Values, importer->Kind); !good)
		return good.GetError();
	const Result<void> good = CheckAssets(
		type, content.Data(),
		[&](AssetId id, const std::string& kind) -> Result<void>
		{
			const Result<const AssetEntry*> found = assets.Expect(id, kind);
			return found ? Result<void>() : found.GetError();
		},
		importer->Kind);
	if (!good)
		return good.GetError();
	const Result<AssetId> made = assets.Create(arguments.Path, content);
	if (!made)
		return made.GetError();
	return Json::MakeObject({{"Asset", made->ToText()}});
}

Result<Json> Move(Session& session, const MoveArguments& arguments)
{
	const Result<const AssetEntry*> entry = FindWholeFile(session.Assets(), arguments.Asset);
	if (!entry)
		return entry.GetError();
	return EmptyOr(session.Assets().Move(arguments.Asset, arguments.Path));
}

Result<Json> Place(EditContext& edit, const PlaceArguments& arguments)
{
	const Result<std::shared_ptr<const Model>> model = edit.Assets().Load<Model>(arguments.Model);
	if (!model)
		return model.GetError();
	Entity below = Entity::None;
	if (arguments.Parent)
	{
		const Result<Entity> parent = edit.Find(arguments.Parent);
		if (!parent)
			return parent.GetError();
		below = *parent;
	}
	Error problem;
	const std::string name = arguments.Name.empty() ? edit.Assets().Find(arguments.Model)->Name : arguments.Name;
	const Entity whole = PlaceModel(
		**model, name,
		[&](const std::string& called, Entity parent)
		{
			const Result<Entity> made = edit.Create(called, parent == Entity::None ? below : parent);
			if (made)
				return *made;
			problem = made.GetError();
			return *edit.Create("Entity", parent == Entity::None ? below : parent);
		},
		[&](Entity entity, const auto& component) { edit.SetComponent(entity, component); });
	if (!problem.Message.empty())
		return problem;
	edit.SetComponent(whole, Transform{arguments.Position, arguments.Rotation, arguments.Scale});
	edit.Assets().CloseFiles();
	return Json::MakeObject({{"Entity", edit.Scene().IdOf(whole).ToText()}});
}

} // namespace

void AddAssetCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<ListArguments>({"Asset.List", "Assets there are",
										 "The project's models, materials, textures and animations, and the shapes "
										 "the engine brings (Path null). A model's file has meshes, materials, "
										 "textures, animations and their skeleton as its parts. Everything names an "
										 "asset by its id, which stays the same when the file is moved."},
		[&](const ListArguments& arguments) { return ListAssets(session.Assets(), arguments); });
	commands.AddQuery<ReadArguments>(
		{"Asset.Read", "Read assets",
			"Everything about assets: Values, which Asset.Set changes; the parts of a file; and Facts, such as the "
			"size of a picture in pixels, the box around a model in metres or the joints of a skeleton. Problem says "
			"why one cannot be read. Animation.Read tells the keys of an animation."},
		[&](const ReadArguments& arguments) { return ReadAssets(session.Assets(), arguments); });
	commands.AddQuery<NoArguments>(
		{"Asset.Kinds", "Kinds of assets",
			"Which files can be assets, which of them Asset.Create makes, and what can be set in each, as a JSON "
			"Schema."},
		[&](const NoArguments&) { return ListKinds(session.Assets()); });
	commands.AddAction<ImportArguments>(
		{"Asset.Import", "Import",
			"Copies files into the project, with those they do not work without: glTF 2.0 models (.gltf, .glb), "
			"pictures (.png, .jpg) and skies (.hdr). Returns them with their parts. Model.Place puts a model into the "
			"scene."},
		[&](const ImportArguments& arguments) { return Import(session, arguments); });
	commands.AddAction<NoArguments>(
		{"Asset.Refresh", "Look for changed files",
			"Finds what was added to the project's folder, changed, moved or deleted by other programs. Problems names "
			"what is wrong."},
		[&](const NoArguments&) -> Result<Json>
		{ return Json::MakeObject({{"Problems", ToAnswer(session.Assets().Refresh())}}); });
	commands.AddAction<CreateArguments>({"Asset.Create", "New asset",
											"Makes a file such as a material or an animation and returns its id as "
											"Asset. MeshRenderer.Materials puts a material on a mesh, Animator.Motions "
											"lets a character play an animation."},
		[&](const CreateArguments& arguments) { return Create(session, arguments); });
	commands.AddEdit<SetArguments>({"Asset.Set", "Change asset",
									   "Changes what is in a material, or how a picture is imported. The file is "
									   "written at once. Asset.Kinds says "
									   "what there is to set."},
		[](EditContext& edit, const SetArguments& arguments)
		{ return EmptyOr(edit.SetAsset(arguments.Asset, arguments.Values)); });
	commands.AddAction<MoveArguments>(
		{"Asset.Move", "Move or rename asset",
			"Moves a file inside the project or gives it another name. Whatever uses it goes on finding it."},
		[&](const MoveArguments& arguments) { return Move(session, arguments); });
	commands.AddEdit<PlaceArguments>(
		{"Model.Place", "Place model",
			"Puts a model into the scene: an entity with the model's name and below it one for each of its nodes, with "
			"their meshes, lights and cameras. One with a skeleton gets an Animator with a motion for each of its "
			"animations. Returns the first as Entity."},
		Place);
}

} // namespace Engine::Editor
