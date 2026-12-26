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
	Check.That(#Input.Devices() >= 2 and Input.AssignDevice(1, 1) ~= "", "Only assign pads")
	local name = Input.Profile(1)
	Check.That(#Input.Profiles(1) >= 1 and Input.SelectProfile(1, "Practice") == "", "Local profiles")
	local slot = { Action = "Jump", Binding = Input.Bindings("Jump", 1)[1].Id }
	Check.That(Input.CanRebind("Jump") and Input.ControlDisplayName("Space", 1) == "Space", "Control names")
	Check.That(Input.SetDeadZone("Move", Input.DeadZone("Move")) == "", "Dead zone")
	Check.That(Input.BeginRebind(slot) == "" and Input.RebindState().Status == "Listening", "Capture")
	Input.CancelRebind()
	Check.That(Input.ResolveConflict("Swap") ~= "", "No conflict")
	Check.That(Input.Bind(slot, "K") == "" and Input.ClearBinding(slot) == "", "Rebind and clear")
	Check.That(Input.ResetBindings(1, "Jump") == "" and Input.SelectProfile(1, name) == "", "Defaults")
	Check.That(type(Input.SaveBindings()) == "string", "Save reports if there is no user folder")
	Check.Done("Keys")
end

return Keys
