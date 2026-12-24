-- Sounds: of an entity, by themselves, and in a place.
local Check = require("Scripts/Check")
local That, Near = Check.That, Check.Near
local Speaker = {}
Speaker.Values = {
	{"Bell", Kind = "Sound"},
}

function Speaker:Create()
	Sound.Prepare(self.Bell)
	self:Run(self.Try)
end

function Speaker:Try()
	local source = self.Entity.SoundSource
	source:Play()
	Wait(0.1)
	That(source.IsPlaying and source.Seconds > 0.05, "Play and Seconds of a SoundSource")

	local click = Sound.Play(self.Bell, { Group = "Effects", Volume = 0.5 })
	local shot = Sound.PlayAt(self.Bell, self.Entity.WorldPosition, { Loops = true, Near = 1, Far = 20 })
	shot:SetVolume(0.5, 0.1)
	shot:SetPitch(2)
	shot:Move(Vec3(1, 2, 3))
	Wait(0.2)
	That(click:IsPlaying() and click:Seconds() > 0.1, "IsPlaying and Seconds")
	click:Stop()
	shot:Stop(0.1)
	Wait(0.3)
	That(not click:IsPlaying() and not shot:IsPlaying(), "Stop")

	Sound.SetGroupVolume("Music", 0.25)
	Wait()
	Near(Sound.GroupVolume("Music"), 0.25, "GroupVolume")
	Check.Done("Speaker")
end

return Speaker
