-- Is given to an entity and taken away again by Things.lua.
local Check = require("Scripts/Check")
local Going = {}
Going.Values = {
	{"Word", "nothing"},
}

function Going:Create()
	self.HasBegun = true
end

function Going:Destroy()
	Check.That(self.Entity:IsAlive() and self.Word == "hello", "everything is still there in Destroy")
	Check.Done("Going")
end

return Going
