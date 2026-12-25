-- In the prefab of a lantern. Its values name parts of the same copy.
local Check = require("Scripts/Check")
local Lantern = {}
Lantern.Values = {
	{"Bulb", Kind = "Entity"},
	{"Word", "of the prefab"},
}

function Lantern:Create()
	self.Shine = self.Bulb.PointLight.Intensity
	Shared.Lanterns = (Shared.Lanterns or 0) + 1
	Check.Done("Lantern")
end

function Lantern:Destroy()
	Shared.Lanterns = Shared.Lanterns - 1
end

return Lantern
