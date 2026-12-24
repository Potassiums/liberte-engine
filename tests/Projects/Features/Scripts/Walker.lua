-- A figure that falls onto a platform, lets itself fall through it, and walks against a wall.
local Check = require("Scripts/Check")
local That = Check.That
local Walker = {}

function Walker:Create()
	self:Run(self.Try)
end

function Walker:FixedUpdate(seconds)
	if self.Way then
		local character = self.Entity.Character
		character.Velocity = self.Way:With{ y = character.Velocity.y }
	end
end

function Walker:Try()
	local character = self.Entity.Character
	WaitUntil(function() return character.IsOnGround end)
	That(character.Ground.Name == "Platform", "Ground")
	That(character.GroundNormal.y > 0.9 and character.GroundVelocity:Length() < 0.01, "GroundNormal, GroundVelocity")
	character.FallsThrough = true
	That(character.FallsThrough, "FallsThrough")
	WaitUntil(function() return character.Ground and character.Ground.Name == "Floor" end)
	character.FallsThrough = false
	That(not character.IsAtCeiling, "IsAtCeiling")
	self.Way = Vec3(-3, 0, 0)
	WaitUntil(function() return character.IsAtWall end)
	self.Way = nil
	Check.Done("Walker")
end

return Walker
