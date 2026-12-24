-- Walks where the player points, and jumps.
local Player = {}
Player.Values = {
	{"Speed", 5, Min = 0, Max = 20, Unit = "m/s"},
	{"Jump", 6, Min = 0, Max = 20, Unit = "m/s", Note = "How fast it goes up"},
	{"TurnSpeed", 720, Min = 0, Unit = "degrees/s"},
}

function Player:FixedUpdate(seconds)
	local character = self.Entity.Character
	local to = Input.Vector("Move")
	local walk = Vec3(to.x, 0, -to.y) * self.Speed
	local up = character.Velocity.y
	if Input.WasPressed("Jump") and character.IsOnGround then
		up = self.Jump
	end
	character.Velocity = walk:With{ y = up }
	if walk:Length() > 0.1 then
		local transform = self.Entity.Transform
		transform.Rotation = transform.Rotation:Towards(Rotation.Look(walk), self.TurnSpeed * seconds)
	end
end

return Player
