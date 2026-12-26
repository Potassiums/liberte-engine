-- What the player sees: a bar and a number that change, a name over the ball, and a menu whose button the test clicks.
local Check = require("Scripts/Check")
local That, Near = Check.That, Check.Near
local Screens = {}
Screens.Values = {
	{"Health", Kind = "Entity", Note = "The part of the bar that gets shorter"},
	{"Words", Kind = "Entity"},
	{"Tag", Kind = "Entity", Note = "Stays over the ball"},
	{"Menu", Kind = "Entity"},
	{"Go", Kind = "Entity", Note = "A button in the menu"},
}

function Screens:Create()
	self.Ball = World.Find("Ball")
	self:Run(self.Try)
end

function Screens:Update()
	local place = Interface.FromWorld(self.Ball.WorldPosition + Vec3(0, 0.9, 0), self.Entity)
	self.Tag.Box.IsShown = place ~= nil
	if place then
		self.Tag.Box.Position = place - Interface.SizeOf(self.Tag) * Vec2(0.5, 1)
	end
end

function Screens:Try()
	Wait()
	self:Look()
	self:Change()
	WaitUntil(function() return Shared.Done and Shared.Done.Keys and Shared.Done.Walker end)
	self:Choose()
	Check.Done("Screens")
end

function Screens:Look()
	local pixels, room = Interface.Pixels(), Interface.SizeOf(self.Entity)
	Near(room.y, 360, "the room of a Screen that is as high as it was made for")
	Near(Interface.FromPixels(pixels, self.Entity), room, "FromPixels at the lower right corner")
	local slot = self.Entity:Find("Slots"):Find("Slot")
	Near(Interface.SizeOf(slot), Vec2(44, 44), "SizeOf a Box")
	local middle = pixels * Vec2(0.5, 326 / 360)
	That(Interface.At(middle).Parent == slot.Parent, "At finds the slot in the middle")
	That(Interface.At(Vec2(-5, -5)) == nil, "At beside the picture")
end

function Screens:Change()
	self.Health.Picture.Part = 0.4
	for i = 1, 3 do
		self.Words.Label.Text = i .. " of 3"
		Wait(0.1)
	end
end

function Screens:Choose()
	local button = self.Go.Button
	That(not Interface.Choose(self.Go), "what is not shown cannot be chosen")
	self.Menu.Screen.IsShown = true
	Wait()
	That(Interface.IsPointerOver(), "a menu keeps clicks from the game")
	That(Interface.Choose(self.Go) and Interface.Chosen() == self.Go and button:IsChosen(), "Choose")
	Shared.WantsClick = self.Go
	WaitUntil(function() return button:WasClicked() end)
	That(not button:IsHeld() and not self.Menu.Screen.IsShown, "OnClick comes before what waits")
	Wait()
	That(Interface.Chosen() == nil, "and nothing is chosen any more")
end

return Screens
