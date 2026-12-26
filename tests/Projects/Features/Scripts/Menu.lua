-- A menu that goes away when its button is clicked.
local Check = require("Scripts/Check")
local Menu = {}

function Menu:OnClick(button)
	Check.That(button.Name == "Go", "OnClick comes to the Canvas above the button")
	self.Entity.Canvas.IsShown = false
	Check.Done("Menu")
end

return Menu
