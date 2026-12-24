-- A body that is pushed about, and what the physics are asked.
local Check = require("Scripts/Check")
local That, Near = Check.That, Check.Near
local Ball = {}

function Ball:Create()
	self.Touched = {}
	self:Run(self.Try)
end

function Ball:Try()
	local body = self.Entity.Body
	WaitUntil(function() return body.IsAsleep end)
	That(self.Touched.Floor, "OnTouch tells of the floor")
	That(self.Entity:Touches()[1].Other.Name == "Floor", "Touches")
	local here = self.Entity.WorldPosition
	That(Physics.CastRay(here, Vec3(0, -1, 0), 5, { Except = self.Entity }).Entity.Name == "Floor", "CastRay")
	local ball = { Shape = "Sphere", Radius = 0.2 }
	That(Physics.CastShape(ball, here + Vec3(0, 3, 0), Vec3(0, -1, 0), 5).Entity == self.Entity, "CastShape")
	local isThere = false
	for _, entity in ipairs(Physics.Overlap(ball, here)) do
		isThere = isThere or entity == self.Entity
	end
	That(isThere, "Overlap")

	body:Push(Vec3(0, 4, 0) * body.Mass)
	Wait(0.1)
	That(body.Velocity.y > 2 and not body.IsAsleep, "Push")
	That(self.Left.Floor, "OnTouchEnd tells of the floor")
	body:PushAt(Vec3(1, 0, 0), self.Entity.WorldPosition + Vec3(0, 0.25, 0))
	Wait()
	That(body.Velocity.x > 0.1 and body.AngularVelocity.z < 0, "PushAt")
	local before = body.Velocity.x
	body:Force(Vec3(-300, 0, 0))
	body:ForceAt(Vec3(-300, 0, 0), self.Entity.WorldPosition)
	Wait()
	That(body.Velocity.x < before - 1, "Force and ForceAt")
	body.AngularVelocity = Vec3()
	body:Turn(Vec3(0, 0.5, 0))
	Wait()
	That(body.AngularVelocity.y > 1, "Turn")
	Check.Done("Ball")
end

function Ball:OnTouch(touch)
	self.Touched[touch.Other.Name] = true
end

function Ball:OnTouchEnd(touch)
	self.Left = self.Left or {}
	self.Left[touch.Other.Name] = true
end

return Ball
