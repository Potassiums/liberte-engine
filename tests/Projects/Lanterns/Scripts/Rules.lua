-- The rules of the game: lanterns appear, their light is collected, and it is over when the shadow has the player.
-- Shared holds what is to stay when the scene begins again.
local Rules = {}
Rules.Values = {
	{"Interval", 1.5, Min = 0.1, Max = 10, Unit = "s", Note = "How long it takes from one lantern to the next"},
	{"Most", 6, Min = 1, Max = 50, Whole = true, Note = "No more than this at the same time"},
	{"Field", Vec2(8, 5), Note = "How far from the middle they appear, to the side and ahead"},
	{"Lamp", Kind = "Material", Note = "What a lantern looks like"},
	{"LostSound", Kind = "Sound"},
}

function Rules:Create()
	Shared.Score = 0
	Shared.Round = (Shared.Round or 0) + 1
	Shared.Best = Shared.Best or 0
	self.IsOver = false
	self:MakeLantern()
	self:Every(self.Interval, self.MakeLantern)
end

function Rules:MakeLantern()
	if self.IsOver or #World.FindAll("Lantern") >= self.Most then
		return
	end
	local place = Vec3(math.random() * 2 - 1, 0, math.random() * 2 - 1) * Vec3(self.Field.x, 0, self.Field.y)
	local lantern = World.Create("Lantern", {
		Transform = { Position = place + Vec3(0, 0.8, 0), Scale = Vec3(0.5) },
		MeshRenderer = { Mesh = "Sphere", Materials = { self.Lamp }, CastsShadows = false },
		PointLight = { Color = Vec3(1, 0.6, 0.2), Intensity = 6, Range = 4 },
		Collider = { Shape = "Sphere", Radius = 1.2, IsTrigger = true },
	})
	lantern:AddScript("Scripts/Lantern.lua")
end

-- A lantern calls this when it is taken.
function Rules:Collect(points)
	Shared.Score = Shared.Score + points
	Shared.Best = math.max(Shared.Best, Shared.Score)
	Log.Info(string.format("Score %d, best %d", Shared.Score, Shared.Best))
end

-- The shadow calls this when it has the player. A little later everything begins again.
function Rules:Lose()
	if self.IsOver then
		return
	end
	self.IsOver = true
	Log.Info(string.format("Lost in round %d with %d points", Shared.Round, Shared.Score))
	if self.LostSound then
		Sound.Play(self.LostSound)
	end
	self:After(1.5, World.Reload)
end

return Rules
