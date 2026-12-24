-- A door that a motor opens, and that breaks off when it has to hold too much.
local Check = require("Scripts/Check")
local Door = {}

function Door:Create()
	self:Run(self.Try)
end

function Door:Try()
	local joint = self.Entity.Joint
	Wait(0.5)
	Check.That(joint.Force > 1 and joint.Torque >= 0 and not joint.IsBroken, "Force and Torque")
	joint.Target = 60
	WaitUntil(function() return joint.Travel > 50 end)
	joint.IsBroken = true
	Wait(0.1)
	Check.That(joint.IsBroken, "IsBroken can be set")
	joint.IsBroken = false
	Wait(0.1)
	joint.BreakForce = 1
	WaitUntil(function() return self.How end)
	Check.That(self.How.Force > 1 and joint.IsBroken, "OnJointBreak")
	Check.Done("Door")
end

function Door:OnJointBreak(how)
	self.How = how
end

return Door
