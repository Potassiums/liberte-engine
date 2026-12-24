-- Goes on to the other scene when all scripts of this one are done, and ends the game there.
local Check = require("Scripts/Check")
local Course = {}
Course.Values = {
	{"Next", "", Note = "The scene to go to. Empty: this is the last one"},
}

function Course:Create()
	self:Run(self.Next ~= "" and self.Lead or self.Finish)
end

function Course:Lead()
	WaitUntil(function()
		for _, entity in ipairs(World.With("Scripts")) do
			for _, use in ipairs(entity.Scripts.List) do
				if use.Script.Name ~= "Course" and not (Shared.Done or {})[use.Script.Name] then
					return false
				end
			end
		end
		return true
	end)
	Shared.CameFrom = World.Scene()
	World.Load(self.Next)
end

function Course:Finish()
	Check.That(Shared.CameFrom == "Scenes/Main.scene" and World.Scene() == "Scenes/Other.scene", "World.Load")
	if not Shared.WasHere then
		Shared.WasHere = true
		World.Reload()
		return
	end
	Check.Done("Course")
	Game.Quit()
end

return Course
