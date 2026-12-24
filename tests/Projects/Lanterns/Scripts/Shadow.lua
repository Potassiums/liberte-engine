-- Comes after the player, the faster the more lanterns were taken.
local Shadow = {}
Shadow.Values = {
	{"Speed", 1.5, Min = 0, Max = 20, Unit = "m/s", Note = "In the beginning"},
	{"Faster", 0.15, Min = 0, Max = 5, Unit = "m/s", Note = "For each point"},
	{"Reach", 0.9, Min = 0.1, Max = 5, Unit = "m", Note = "So close it has the player"},
	{"Prey", Kind = "Entity"},
}

function Shadow:FixedUpdate(seconds)
	local rules = World.Find("Rules"):Script("Rules")
	if not self.Prey or rules.IsOver then
		return
	end
	local here = self.Entity.WorldPosition
	local there = self.Prey.WorldPosition:With{ y = here.y }
	if here:Distance(there) < self.Reach then
		rules:Lose()
		return
	end
	self.Entity.WorldPosition = here:Towards(there, (self.Speed + self.Faster * Shared.Score) * seconds)
	self.Entity:LookAt(there)
end

return Shadow
