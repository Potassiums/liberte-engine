#include "Editor/Commands/ParticleCommands.h"

#include "Editor/Commands/Answers.h"
#include "Engine/Core/Text.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Reflect/Schema.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

enum class ModuleList : uint8_t
{
	Start,
	Update,
};
void Describe(EnumBuilder<ModuleList>& type)
{
	type.Name("ModuleList");
	type.Value("Start", ModuleList::Start, "Once, when a particle begins");
	type.Value("Update", ModuleList::Update, "In every step");
}

struct ModulesArguments
{
	std::string Kind = "*";
};
void Describe(StructBuilder<ModulesArguments>& type)
{
	type.Name("ModulesArguments");
	type.Field("Kind", &ModulesArguments::Kind, {.Note = "* stands for any text: Size*"});
}

struct AddEmitterArguments
{
	AssetId Effect;
	EmitterStart From = EmitterStart::Fountain;
	std::string Name;
};
void Describe(StructBuilder<AddEmitterArguments>& type)
{
	type.Name("AddEmitterArguments");
	type.Field("Effect", &AddEmitterArguments::Effect, {.IsRequired = true, .AssetKind = ParticleEffect::s_AssetKind});
	type.Field("From", &AddEmitterArguments::From, {.Note = "One that works, to go on from", .IsRequired = true});
	type.Field("Name", &AddEmitterArguments::Name,
		{.Note = "Empty: that of what it is made from. One that is taken gets a number"});
}

struct AddModuleArguments
{
	AssetId Effect;
	std::string Emitter;
	ModuleList In = ModuleList::Update;
	ParticleModuleKind Kind = ParticleModuleKind::Force;
	Json Values = Json::MakeObject();
	int At = -1;
};
void Describe(StructBuilder<AddModuleArguments>& type)
{
	type.Name("AddModuleArguments");
	type.Field("Effect", &AddModuleArguments::Effect, {.IsRequired = true, .AssetKind = ParticleEffect::s_AssetKind});
	type.Field("Emitter", &AddModuleArguments::Emitter, {.Note = "Its Name", .IsRequired = true});
	type.Field("In", &AddModuleArguments::In, {.IsRequired = true});
	type.Field("Kind", &AddModuleArguments::Kind, {.IsRequired = true});
	type.Field("Values", &AddModuleArguments::Values,
		{.Note = "What is not to be as the module comes: {\"Strength\": {\"Value\": 4}, \"Swirls\": 2}"});
	type.Field("At", &AddModuleArguments::At, {.Note = "Its index in the list. -1: at the end", .Min = -1});
}

struct SetModuleArguments
{
	AssetId Effect;
	std::string Emitter;
	ModuleList In = ModuleList::Update;
	int Index = 0;
	Json Values = Json::MakeObject();
};
void Describe(StructBuilder<SetModuleArguments>& type)
{
	type.Name("SetModuleArguments");
	type.Field("Effect", &SetModuleArguments::Effect, {.IsRequired = true, .AssetKind = ParticleEffect::s_AssetKind});
	type.Field("Emitter", &SetModuleArguments::Emitter, {.Note = "Its Name", .IsRequired = true});
	type.Field("In", &SetModuleArguments::In, {.IsRequired = true});
	type.Field("Index", &SetModuleArguments::Index, {.Note = "In that list, from 0", .Min = 0, .IsRequired = true});
	type.Field("Values", &SetModuleArguments::Values,
		{.Note = "The paths of what is to change, with their new values: {\"Seconds.Kind\": \"Random\", "
				 "\"Seconds.Value\": 1, \"Seconds.Most\": 2}. The rest stays",
			.IsRequired = true});
}

// ---------------------------------------------------------------------------------------------------------------------

template <class E>
const EnumValue& EntryOf(E value)
{
	return *std::ranges::find(TypeOf<E>().Values, static_cast<int64_t>(value), &EnumValue::Value);
}

Result<Json> ListModules(const ModulesArguments& arguments)
{
	Json modules = Json::MakeArray();
	for (size_t i = 0; i < static_cast<size_t>(ParticleModuleKind::Count); i++)
	{
		const ParticleModuleInfo& info = InfoOf(static_cast<ParticleModuleKind>(i));
		const std::string& kind = EntryOf(info.Kind).Name;
		if (!MatchesPattern(kind, arguments.Kind))
			continue;
		Json in = Json::MakeArray();
		if (info.IsForStart)
			in.Append("Start");
		if (info.IsForUpdate)
			in.Append("Update");
		modules.Append(Json::MakeObject(
			{{"Kind", kind}, {"In", std::move(in)}, {"Note", info.Note}, {"Values", MakeSchema(*info.Values)}}));
	}
	return Json::MakeObject({{"Modules", std::move(modules)}});
}

// Changes one emitter, and checks what came of the effect.
Result<void> ChangeEmitter(EditContext& edit, AssetId effect, const std::string& name,
	const std::function<Result<void>(ParticleEmitter& emitter)>& change)
{
	return edit.ChangeAsset(effect, ParticleEffect::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			auto& whole = *static_cast<ParticleEffect*>(content);
			const auto found = std::ranges::find(whole.Emitters, name, &ParticleEmitter::Name);
			if (found == whole.Emitters.end())
			{
				std::vector<std::string> known;
				for (const ParticleEmitter& emitter : whole.Emitters)
					known.push_back(emitter.Name);
				return Error{std::format("there is no emitter '{}'.{}{}", name, Suggest(name, known),
					known.empty() ? " The effect has none" : " There are " + JoinWords(known))};
			}
			if (const Result<void> good = change(*found); !good)
				return good;
			return CheckParticleEffect(whole);
		});
}

std::vector<ParticleModule>& ListIn(ParticleEmitter& emitter, ModuleList list)
{
	return list == ModuleList::Start ? emitter.Start : emitter.Update;
}

// Only what is not as the module comes is kept.
Result<void> SetValues(ParticleModule& module, const Json& values)
{
	const Type& type = *InfoOf(module.Kind).Values;
	const std::string& name = EntryOf(module.Kind).Name;
	AnyValue now(type);
	if (const Result<void> good = FromJson(type, now.Data(), module.Values, name); !good)
		return good;
	if (const Result<void> good = SetFields(type, now.Data(), values, name); !good)
		return good;
	module.Values = WithoutStandards(module.Kind, now.Data());
	return {};
}

Result<Json> AddEmitter(EditContext& edit, const AddEmitterArguments& arguments)
{
	std::string name;
	const Result<void> good = edit.ChangeAsset(arguments.Effect, ParticleEffect::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			auto& effect = *static_cast<ParticleEffect*>(content);
			ParticleEmitter emitter = MakeEmitter(arguments.From);
			name = effect.FreeEmitterName(arguments.Name.empty() ? emitter.Name : arguments.Name);
			emitter.Name = name;
			effect.Emitters.push_back(std::move(emitter));
			return CheckParticleEffect(effect);
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Emitter", name}});
}

Result<Json> AddModule(EditContext& edit, const AddModuleArguments& arguments)
{
	int index = arguments.At;
	const Result<void> good = ChangeEmitter(edit, arguments.Effect, arguments.Emitter,
		[&](ParticleEmitter& emitter) -> Result<void>
		{
			std::vector<ParticleModule>& list = ListIn(emitter, arguments.In);
			const int count = static_cast<int>(list.size());
			if (index > count)
				return Error{
					std::format("At can be {} at most: that is the end of {}", count, EntryOf(arguments.In).Name)};
			if (index < 0)
				index = count;
			ParticleModule module{.Kind = arguments.Kind};
			if (const Result<void> set = SetValues(module, arguments.Values); !set)
				return set;
			list.insert(list.begin() + index, std::move(module));
			return {};
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Index", index}});
}

Result<Json> SetModule(EditContext& edit, const SetModuleArguments& arguments)
{
	return EmptyOr(ChangeEmitter(edit, arguments.Effect, arguments.Emitter,
		[&](ParticleEmitter& emitter) -> Result<void>
		{
			std::vector<ParticleModule>& list = ListIn(emitter, arguments.In);
			if (static_cast<size_t>(arguments.Index) >= list.size())
				return Error{std::format("there is no module {} in {}, which has {}. They are counted from 0",
					arguments.Index, EntryOf(arguments.In).Name, list.size())};
			return SetValues(list[static_cast<size_t>(arguments.Index)], arguments.Values);
		}));
}

} // namespace

void AddParticleCommands(CommandRegistry& commands)
{
	commands.AddQuery<ModulesArguments>(
		{"Particles.Modules", "Kinds of modules",
			"What can be done to the particles of an effect: the Kinds of modules, whether they stand In the Start or "
			"the Update list of an emitter, and the Values they take. Of a number, vector or colour, Kind Constant "
			"takes Value; Random lies between Value and Most; Curve goes through Keys over the particle's life (in "
			"Start and for Rate: over the emitter's Duration); Parameter is one of the effect's Parameters."},
		ListModules);
	commands.AddEdit<AddEmitterArguments>(
		{"Particles.AddEmitter", "Add emitter",
			"Gives an effect another emitter that works, and returns its name as Emitter. Asset.Create with a Path "
			"that ends in .particles makes an effect, with a Fountain in it. Asset.Read shows all of it, and Asset.Set "
			"changes it by paths: {\"Emitters[0].Rate.Value\": 50, \"Emitters[0].Look.Blend\": \"Added\"}; an emitter "
			"or a module is taken away, moved or switched off by setting the list or its IsOn. A ParticleSource shows "
			"the effect in a scene."},
		AddEmitter);
	commands.AddEdit<AddModuleArguments>({"Particles.AddModule", "Add module",
											 "Puts a module into an emitter, and returns its Index. They work from the "
											 "first to the last. Particles.Modules says which there are."},
		AddModule);
	commands.AddEdit<SetModuleArguments>(
		{"Particles.SetModule", "Change module", "Changes values of a module of an emitter."}, SetModule);
}

} // namespace Engine::Editor
