-- Copies of a prefab: two that are in the scene, and those that come while the game runs.
local Check = require("Scripts/Check")
local That, Near = Check.That, Check.Near
local Copies = {}
Copies.Values = {
	{"Lantern", Kind = "Prefab"},
}

function Copies:Create()
	self:Run(self.Try)
end

function Copies:Try()
	Wait()
	self:Look()
	self:Make()
	Check.Done("Copies")
end

function Copies:Look()
	local plain, other = World.Find("Lantern"), World.Find("Red lantern")
	That(plain:Script("Lantern").Word == "of the prefab", "a copy is as its prefab")
	That(other:Script("Lantern").Word == "of its own", "a value that is different")
	That(other:Script("Lantern").Bulb == other:Find("Bulb"), "a reference to a part of the same copy")
	That(other:Find("Bulb").PointLight.Color.g < plain:Find("Bulb").PointLight.Color.g, "a part that is different")
	That(other:Find("Bulb").PointLight.Intensity == plain:Find("Bulb").PointLight.Intensity, "and in nothing else")
end

function Copies:Make()
	local before = Shared.Lanterns
	local first = World.Spawn(self.Lantern, Vec3(-4, 0, 2), Rotation.Degrees(0, 90, 0), self.Entity)
	That(Shared.Lanterns == before + 1 and first:Script("Lantern").Shine > 0, "its scripts begin at once")
	That(first.Parent == self.Entity and first.Name == "Lantern", "Spawn with a parent")
	Near(first.WorldPosition, Vec3(-4, 0, 2), "Spawn at a place")
	Near(first.Forward, Vec3(-1, 0, 0), "Spawn turned")
	local second = World.Spawn("Prefabs/Lantern.prefab")
	Near(second.WorldPosition, Vec3(0, 0, 0), "Spawn without a place")
	That(second:Script("Lantern").Bulb.Parent == second, "each copy has its own parts")
	Wait()
	first:Destroy()
	second:Destroy()
	Wait()
	That(Shared.Lanterns == before, "copies go like anything else")
end

return Copies
