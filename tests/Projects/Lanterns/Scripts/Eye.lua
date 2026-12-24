-- The camera: looks at something from above, and follows it softly.
local Eye = {}
Eye.Values = {
	{"At", Kind = "Entity", Note = "What it looks at"},
	{"From", Vec3(0, 11, 9), Note = "Where it stands, seen from there"},
	{"Seconds", 0.4, Min = 0.01, Max = 5, Unit = "s", Note = "How long it takes to come after"},
}

function Eye:Create()
	self.Entity.WorldPosition = self.At.WorldPosition + self.From
	self.Entity:LookAt(self.At.WorldPosition)
end

function Eye:Update(seconds)
	local to = self.At.WorldPosition:With{ y = 0 } + self.From
	self.Entity.WorldPosition = self.Entity.WorldPosition:Mix(to, math.min(1, seconds / self.Seconds))
end

return Eye
