-- What the player does. The test presses Space, D and W, moves the pointer, and lets go of Space.
local Check = require("Scripts/Check")
local Keys = {}

function Keys:Create()
	self:Run(self.Try)
end

function Keys:Try()
	WaitUntil(function() return Input.WasPressed("Jump") end)
	Check.That(Input.IsDown("Jump") and Input.Control("Space") == 1, "IsDown and Control")
	WaitUntil(function() return Input.Value("Gas") == 1 end)
	Check.Near(Input.Vector("Move"), Vec2(1, 0), "Vector")
	Check.Near(Input.Pointer(), Vec2(30, 40), "Pointer")
	WaitUntil(function() return Input.WasReleased("Jump") end)
	Check.Done("Keys")
end

return Keys
