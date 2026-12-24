-- Entities, the world, components and the lists in them.
local Check = require("Scripts/Check")
local That, Near = Check.That, Check.Near
local Things = {}
Things.Values = {
	{"Track", Kind = "Entity", Note = "With Splines"},
	{"Stairs", Kind = "Entity", Note = "With an EditableMesh"},
}

function Things:Create()
	self:Entities()
	self:Places()
	self:Components()
	self:Lists()
	self:Scripts()
	Check.Done("Things")
end

function Things:Entities()
	local entity = self.Entity
	That(entity.Name == "Things" and #entity.Id == 16 and entity:IsAlive(), "the entity itself")
	That(World.Find("Things") == entity and World.Find("Nobody") == nil, "World.Find")

	local box = World.Create("Box", { Transform = { Position = Vec3(1, 0, 0) } }, entity)
	That(box.Parent == entity and entity.Children[#entity.Children] == box, "Parent and Children")
	That(box:IsInside(entity) and entity:Find("Box") == box, "IsInside and Find")
	box.Name = "Crate"
	local copy = box:Copy()
	That(copy ~= box and copy.Name == "Crate" and #World.FindAll("Cra*") == 2, "Copy and World.FindAll")
	copy.Parent = nil
	local isRoot = false
	for _, root in ipairs(World.Roots()) do
		isRoot = isRoot or root == copy
	end
	That(isRoot, "World.Roots")
	copy:Destroy()
	box:Destroy()
	That(not copy:IsAlive(), "Destroy")
end

function Things:Places()
	local box = World.Create("Turned", { Transform = { Position = Vec3(0, 0, -3) } }, self.Entity)
	box.WorldPosition = Vec3(10, 2, 0)
	Near(box.WorldPosition, Vec3(10, 2, 0), "WorldPosition")
	box.WorldRotation = Rotation.Degrees(0, 90, 0)
	That(box.WorldRotation:Angle(Rotation.Degrees(0, 90, 0)) < 0.1, "WorldRotation")
	Near(box.Forward, Vec3(-1, 0, 0), "Forward")
	Near(box.Right, Vec3(0, 0, -1), "Right")
	Near(box.Up, Vec3(0, 1, 0), "Up")
	Near(box:ToWorld(Vec3(0, 0, -1)), Vec3(9, 2, 0), "ToWorld")
	Near(box:ToLocal(Vec3(9, 2, 0)), Vec3(0, 0, -1), "ToLocal")
	box:LookAt(Vec3(10, 2, 5))
	Near(box.Forward, Vec3(0, 0, 1), "LookAt")
	box:Destroy()
end

function Things:Components()
	local entity = self.Entity
	That(not entity:Has("PointLight") and entity.PointLight == nil, "Has")
	local lamp = entity:Add("PointLight", { Range = 3 })
	That(#World.With("PointLight") >= 2, "World.With")
	lamp.Intensity = 20
	lamp:Change{ Range = 5, ["Color.r"] = 0.5 }
	local all = lamp:ToTable()
	That(all.Range == 5 and all.Intensity == 20 and all.Color.r == 0.5, "Change and ToTable")
	That(entity:Remove("PointLight") and not entity:Remove("PointLight"), "Remove")
	That(self.Stairs.EditableMesh.Content ~= nil, "an EditableMesh")
end

function Things:Lists()
	local knots = self.Track.Splines.Lines[1].Knots
	local before = #knots
	knots:Add{ At = { X = 1, Y = 2, Z = 3 } }
	knots:Insert(1, { At = { X = 4, Y = 0, Z = 0 } })
	That(#knots == before + 2 and knots[1].At.X == 4 and knots[#knots].At.Z == 3, "Add and Insert")
	knots:Remove(1)
	knots:Remove()
	That(#knots == before and #knots:ToTable() == before, "Remove and ToTable")
	local materials = self.Stairs.MeshRenderer.Materials
	materials:Clear()
	That(#materials == 0, "Clear")
end

function Things:Scripts()
	local holder = World.Create("Holder")
	local going = holder:AddScript("Scripts/Going.lua", { Word = "hello" })
	That(going.Word == "hello" and holder:Script("Going") == going and holder:Script() == going, "AddScript and Script")
	That(going.HasBegun, "a script is created at once")
	holder:RemoveScript("Going")
	That(self.Entity:Script("Going") == nil, "a script that is not there")
end

return Things
