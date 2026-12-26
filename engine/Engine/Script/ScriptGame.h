#pragma once
// The inside of a ScriptWorld: what the functions that scripts call work with.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Audio/AudioWorld.h"
#include "Engine/Input/InputMap.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Script/ScriptClass.h"
#include "Engine/Script/ScriptConvert.h"
#include "Engine/Script/ScriptWorld.h"
#include "Engine/World/PrefabBook.h"
#include "Engine/World/World.h"

#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace Engine
{

class ScriptGame
{
public:
	ScriptGame(const ScriptParts& parts, double secondsPerStep, uint64_t step, ScriptOptions options);
	~ScriptGame();
	ScriptGame(const ScriptGame&) = delete;
	ScriptGame& operator=(const ScriptGame&) = delete;

	void StepBefore(uint64_t step);
	void StepAfter(uint64_t step);
	ScriptWorld::Answer Evaluate(const std::string& text, EntityId entity);
	static constexpr size_t MostProblems = 1000;
	const std::vector<ScriptProblem>& Problems() const { return m_Problems; }
	ScriptCounts Counts() const;

	// --- for the functions that scripts call ---
	const ScriptParts& Parts() const { return m_Parts; }
	World& Content() const { return m_Parts.Content; }
	AssetDatabase& Assets() const { return m_Parts.Assets; }
	const InputReader& Input() const { return m_Parts.Input; }
	InterfacePlay& Interface() { return m_Parts.Interface; }
	const PhysicsWorld& Physics() const { return m_Parts.Physics; }
	AudioWorld& Audio() const { return m_Parts.Audio; }
	uint64_t StepNumber() const { return m_Step; }
	double SecondsPerStep() const { return m_SecondsPerStep; }

	// Of the component or what is in it. Fails when it is gone.
	struct Place
	{
		const Type* ValueType = nullptr;
		void* Value = nullptr;
		const Field* Limits = nullptr;
	};
	Place Locate(const LuaPart& part) const;
	Json ToJson(const LuaPart& part) const;
	void PushPart(lua_State* L, Entity entity, const ComponentType& type) const;
	// After a script has written into it.
	void Changed(const LuaPart& part);

	bool IsGoing(Entity entity) const { return m_Going.contains(entity); }
	void Destroy(Entity entity); // At the end of this half of the step.
	// Fails when a script has made so many that it can only be a mistake.
	static constexpr size_t MostEntities = 250'000;
	void ExpectRoom(size_t entities) const;
	// What was just made gets its scripts at once.
	void Begin(Entity entity);
	Entity Copy(Entity entity, Entity parent);
	// A copy of a prefab, which is an ordinary entity from then on. `place` puts it where it goes, before its scripts
	// begin.
	Entity Spawn(AssetId prefab, Entity parent, const std::function<void(Entity made)>& place);

	// Puts the table of a script on the stack, or nil.
	void PushScript(lua_State* L, Entity entity, std::string_view name);
	void PushScripts(lua_State* L, Entity entity); // A list of them.
	void AddScript(lua_State* L, Entity entity, AssetId script, int values);
	void RemoveScript(Entity entity, std::string_view name);

	// `self` and `function` are places on the stack.
	LuaTimer AddTimer(lua_State* L, int self, double seconds, int function, bool repeats);
	void StopTimer(LuaTimer timer);
	bool IsWaiting(LuaTimer timer) const { return m_TimerSteps.contains(timer.Number); }
	void RunThread(lua_State* L, int self, int function);
	// Lets the thread wait, if it is one of RunThread. `until`: a function on the stack, or 0.
	void Wait(lua_State* L, double seconds, int until);

	// At the end of the step. An empty path: the scene that is played, from its beginning.
	void LoadScene(const std::string& path);
	const std::string& Scene() const { return m_Options.Scene; }

	// For an entity that a script makes. It comes from the seed, so that it is the same in every run.
	EntityId NewId();
	void Quit() { m_WantsToQuit = true; }
	bool WantsToQuit() const { return m_WantsToQuit; }

private:
	struct Class
	{
		AssetId File;
		uint32_t Version = 0;
		std::string Path;
		std::string Name; // Of the file, without .lua.
		bool IsGood = false;
		LuaReference Table;
		LuaReference Metatable; // Of those who use it.
		std::array<LuaReference, s_CallbackCount> Functions;
		std::vector<ScriptValueInfo> Values;
	};
	struct Instance
	{
		Entity Owner = Entity::None;
		Class* Of = nullptr;
		LuaReference Self;
		const void* Address = nullptr; // Of its table, by which it is found again.
		size_t Ordinal = 0;            // Among those of the entity with the same script.
		bool IsCreated = false;
		bool IsStopped = false;
		bool IsGone = false;
	};
	struct Timer
	{
		Instance* Owner = nullptr;
		LuaReference Function; // Of a thread that waits: what it waits for, if anything.
		LuaReference Thread;
		double At = 0;
		double Every = 0; // 0: once.
	};
	using TimerKey = std::pair<uint64_t, uint64_t>; // The step it is due, and its number.

	void RunBefore();
	void RunAfter();
	bool GoesOn(const Instance& instance) const; // While the game is paused only the scripts of the menu do.
	void BringNearer();                          // The timers of those.
	ScriptWorld::Answer Answer(const std::string& text, EntityId entity);
	// False: Lua gave up while this was running, or before. Then no script runs any more.
	bool Try(const std::function<void()>& work);

	Class& ClassOf(AssetId script);
	bool Fill(Class& script); // From what its file returns.
	void ReloadChanged();
	void Sync();
	void SyncEntity(Entity entity);
	std::unique_ptr<Instance> MakeInstance(Class& script, Entity owner, const ScriptUse& use, size_t ordinal);
	void CreateAll(); // Those that are new.
	void Remove(Instance& instance, bool isAlive);
	Instance* InstanceAt(lua_State* L, int index); // Null: that is no script's table.
	Instance& ExpectInstance(lua_State* L, int index);
	// Calls it if the script has it, with what `push` puts on the stack: it returns how many.
	template <class Push>
	void CallBack(Instance& instance, ScriptCallback callback, Push&& push);
	void CallBack(Instance& instance, ScriptCallback callback);
	void Stop(Instance& instance, ScriptError error, const std::string& function);
	void Tell(ScriptProblem problem);
	void SendTouches();
	void SendBreaks();
	void SendEvents();
	void SendClicks();
	void RunTimers();
	void Schedule(uint64_t number, Timer timer);
	void Continue(Instance& instance, LuaReference thread);
	void DestroyGoing();
	void DestroyNow(Entity entity);
	void Tidy(); // Lets go of instances that are gone, when none of them can be running.
	void ChangeScene();
	uint64_t DueAt(double seconds) const;

	ScriptParts m_Parts;
	double m_SecondsPerStep;
	ScriptOptions m_Options;
	uint64_t m_Step = 0;
	uint64_t m_Random = 0;
	std::unique_ptr<ScriptState> m_State;

	std::vector<std::unique_ptr<Class>> m_Classes;
	std::vector<std::unique_ptr<Instance>> m_Instances; // In the order in which they are called.
	std::unordered_map<Entity, std::vector<Instance*>> m_ByEntity;
	std::unordered_map<const void*, Instance*> m_ByAddress;
	std::vector<Instance*> m_New; // Whose Create is still to be called.
	bool m_HasGone = false;
	int m_Running = 0;

	std::map<TimerKey, Timer> m_Timers;
	std::unordered_map<uint64_t, uint64_t> m_TimerSteps;
	uint64_t m_LastTimer = 0;
	Instance* m_ThreadOwner = nullptr; // Of the thread that Continue is running,
	lua_State* m_Thread = nullptr;     // and that one,
	Timer m_Waiting;                   // and what it said it waits for.

	std::vector<Entity> m_Destroyed; // Asked for.
	std::unordered_set<Entity> m_Going;
	std::unordered_set<AssetId> m_Spawned; // Prefabs of which it has been told what is wrong with them.
	uint64_t m_SeenWorld = 0;
	uint64_t m_SeenAssets = 0;
	bool m_IsOld = true; // All entities have to be looked through.
	struct NextScene
	{
		std::unique_ptr<World> Content; // Null: it stays.
		std::string Path;
	};
	NextScene m_Next;
	std::vector<ScriptProblem> m_Problems;
	bool m_WantsToQuit = false;
	bool m_IsBroken = false;
};

} // namespace Engine
