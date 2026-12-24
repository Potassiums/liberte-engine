-- The test changes this file while the game is played.
local Check = require("Scripts/Check")
local Changed = {}

function Changed:Create()
	self.Kept = 5
end

function Changed:OnReload()
	Check.That(self.Kept == 5, "self is as it was")
	Check.Done("Changed")
end

return Changed
