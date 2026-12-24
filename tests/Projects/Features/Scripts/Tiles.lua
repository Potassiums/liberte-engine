-- A tile map that is read and changed.
local Check = require("Scripts/Check")
local Tiles = {}

function Tiles:Create()
	local map = self.Entity.TileMap
	Check.That(map:Get(0, 0) == 1 and map:Get(0, 50) == nil, "Get")
	map:Put(2, 5, 3)
	local x, y = map:CellAt(self.Entity:ToWorld(Vec3(2.5, 5.5, 0)))
	Check.That(x == 2 and y == 5 and map:Get(x, y) == 3, "Put and CellAt")
	map:Put(2, 5)
	Check.That(map:Get(2, 5) == nil, "Put of nothing")
	Check.Done("Tiles")
end

return Tiles
