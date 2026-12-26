-- Timers, the game's own time, the log and the assets.
local Check = require("Scripts/Check")
local That, Near = Check.That, Check.Near
local Times = {}

function Times:Create()
	self.Beats = 0
	self.Beat = self:Every(0.1, function() self.Beats = self.Beats + 1 end)
	self.Never = self:After(0.2, function() self.WasCalled = true end)
	self.Never:Stop()
	self:After(0.45, self.Look)

	print("print", 1, true)
	Log.Info("a line")
	Log.Warning("a warning")
	Log.Error("a line in red, which stops nothing")

	local cube = Assets.Get("Cube", "Mesh")
	That(cube.Kind == "Mesh" and cube.Name == "Cube" and #cube.Id == 16, "an asset of the engine")
	That(Assets.Get("Scripts/Times.lua").Path == "Scripts/Times.lua", "an asset by its path")
	That(#Assets.All("Script") > 10 and #Assets.All() > #Assets.All("Script"), "Assets.All")
end

function Times:Update(seconds)
	self.Sum = (self.Sum or 0) + seconds
end

function Times:Look()
	That(self.Beats == 4 and self.Beat:IsWaiting(), "Every")
	That(not self.WasCalled and not self.Never:IsWaiting(), "Stop of a timer")
	Near(Game.Seconds(), Game.Step() * Game.StepSeconds(), "Game.Seconds, Step and StepSeconds")
	That(not Game.IsPaused(), "Game.IsPaused without a Pause Menu")
	Near(self.Sum + Game.StepSeconds(), Game.Seconds(), "what Update was told before this step")
	self.Beat:Stop()
	Check.Done("Times")
end

return Times
