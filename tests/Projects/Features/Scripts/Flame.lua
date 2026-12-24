-- Pictures that follow each other.
local Check = require("Scripts/Check")
local Flame = {}

function Flame:Create()
	self:Run(self.Try)
end

function Flame:Try()
	local animator = self.Entity.SpriteAnimator
	animator:Play("Once")
	Wait(0.2)
	Check.That(animator.Seconds > 0.1 and not animator.HasEnded, "Seconds")
	WaitUntil(function() return animator.HasEnded end)
	Check.That(self.Entity.SpriteRenderer.Frame == 3, "the last frame stays")
	animator:Play("Burn")
	Check.Done("Flame")
end

return Flame
