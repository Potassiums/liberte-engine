-- A light that floats, and goes out when nobody comes for it.
local Lantern = {}
Lantern.Values = {
	{"Seconds", 9, Min = 1, Max = 60, Unit = "s", Note = "So long it burns"},
	{"Points", 1, Min = 0, Max = 100, Whole = true},
}

function Lantern:Create()
	self.Start = self.Entity.Transform.Position
	self.Light = self.Entity.PointLight.Intensity
	self.Age = 0
end

function Lantern:Update(seconds)
	self.Age = self.Age + seconds
	if self.Age > self.Seconds then
		self.Entity:Destroy()
		return
	end
	self.Entity.Transform.Position = self.Start + Vec3(0, math.sin(self.Age * 3) * 0.15, 0)
	-- In its last two seconds it gets weaker.
	self.Entity.PointLight.Intensity = self.Light * math.clamp((self.Seconds - self.Age) / 2, 0, 1)
end

function Lantern:OnTouch(touch)
	if not touch.Other or touch.Other.Name ~= "Player" or not self.Entity:IsAlive() then
		return
	end
	Sound.PlayAt("Sounds/Collect.wav", self.Entity.WorldPosition, { Pitch = 0.95 + math.random() * 0.1, Far = 40 })
	World.Find("Rules"):Script("Rules"):Collect(self.Points)
	self.Entity:Destroy()
end

return Lantern
