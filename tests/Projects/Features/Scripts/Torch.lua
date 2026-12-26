-- Particles: from the beginning, and with values of their own.
local Check = require("Scripts/Check")
local That = Check.That
local Torch = {}

function Torch:Create()
	self:Run(self.Try)
end

function Torch:Try()
	local source = self.Entity.ParticleSource
	Wait(0.3)
	That(source.IsPlaying and source.Seconds > 0.2, "Seconds of a ParticleSource")
	source:Play() -- With the next step.
	Wait()
	That(source.Seconds < 0.1, "Play begins again")
	source:Set("Rate", 40)
	source:Set("Wind", Vec3(0.6, 0, 0))
	source:Set("Tint", Color(0.4, 0.8, 1))
	That(not pcall(function() source:Set("Rte", 1) end), "a parameter that is not there")
	That(not pcall(function() source:Set("Rate", Vec3(1, 2, 3)) end), "a vector for a number")
	That(not pcall(function() source:Set("Tint", 1) end), "a number for a color")
	source.IsPlaying = false
	Wait(0.1)
	That(not source.IsPlaying, "IsPlaying")
	source:Play()
	Wait(0.1)
	That(source.IsPlaying, "Play")
	Check.Done("Torch")
end

return Torch
