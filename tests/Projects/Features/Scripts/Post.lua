-- A jointed post with an Animation Graph, and a lamp that hangs on its upper joint.
local Check = require("Scripts/Check")
local That = Check.That
local Post = {}
Post.Values = {
	{"Lamp", Kind = "Entity", Note = "Hangs on the upper joint"},
}

function Post:Create()
	self:Run(self.Try)
end

function Post:Try()
	local animator = self.Entity.Animator
	Wait()
	That(animator:State() == "Rest", "State")
	animator:Set("Speed", 1)
	WaitUntil(function() return self.Event end)
	That(self.Event.Name == "Turned" and self.Event.Motion == "Swing", "OnEvent")
	That(animator:State("Moves") == "Swing", "State of a machine by its name")
	Wait(0.25)
	That(animator:Progress("Swing") > 0.7 and animator:Progress("Rest") == nil, "Progress")
	That(math.abs(self.Lamp.WorldPosition.x - self.Entity.WorldPosition.x) > 0.1, "a JointAttachment follows")
	animator:Fire("Stop")
	WaitUntil(function() return animator:State() == "Rest" end)

	-- Without a graph its Motions count.
	animator.Graph = nil
	animator:Play("Swing")
	Wait(0.3)
	That(animator:Progress("Swing") > 0.2, "Play")
	Check.Done("Post")
end

function Post:OnEvent(event)
	self.Event = event
end

return Post
