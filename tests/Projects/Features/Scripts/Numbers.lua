-- Vectors, rotations, colours, and what is added to Lua's math.
local Check = require("Scripts/Check")
local Numbers = {}

function Numbers:Create()
	local That, Near = Check.That, Check.Near

	That(Vec2(1) == Vec2(1, 1) and Vec3() == Vec3(0, 0, 0) and Vec4(1, 2, 3, 4).w == 4, "vectors are made")
	That(Color(1, 0.5, 0).g == 0.5 and Color(1, 0, 0, 0.5).a == 0.5, "colours are made")
	That((Vec3(1, 2, 3) + Vec3(1)) * 2 - Vec3(4, 6, 8) == Vec3() and -Vec2(1, 2) / 2 == Vec2(-0.5, -1), "calculating")
	That(Vec3(1, 2, 3):With{ y = 0 } == Vec3(1, 0, 3), "With")
	Near(Vec3(3, 4, 0):Length(), 5, "Length")
	Near(Vec3(0, 0, 9):Normalized(), Vec3(0, 0, 1), "Normalized")
	Near(Vec3(1, 0, 0):Distance(Vec3(4, 4, 0)), 5, "Distance")
	Near(Vec3(1, 2, 3):Dot(Vec3(2)), 12, "Dot")
	Near(Vec3(1, 0, 0):Cross(Vec3(0, 1, 0)), Vec3(0, 0, 1), "Cross")
	Near(Vec2(0, 0):Mix(Vec2(10, 20), 0.5), Vec2(5, 10), "Mix")
	Near(Vec2(0, 0):Towards(Vec2(10, 0), 3), Vec2(3, 0), "Towards")
	Near(Vec2(6, 8):Limited(5), Vec2(3, 4), "Limited")

	local left = Rotation.Degrees(0, 90, 0)
	Near(left * Vec3(0, 0, -1), Vec3(-1, 0, 0), "Rotation.Degrees")
	That(Rotation.Around(Vec3(0, 2, 0), 90):Angle(left) < 0.1, "Rotation.Around")
	That(Rotation.Look(Vec3(-5, 0, 0)):Angle(left) < 0.1, "Rotation.Look")
	Near(left:ToDegrees().y, 90, "ToDegrees")
	Near((left * left:Inverse()):ToDegrees(), Vec3(), "Inverse")
	Near(left:Angle(Rotation.Degrees(0, 30, 0)), 60, "Angle")
	Near(left:Mix(Rotation.Degrees(0, 0, 0), 0.5):ToDegrees().y, 45, "Mix of rotations")
	Near(left:Towards(Rotation.Degrees(0, 0, 0), 30):ToDegrees().y, 60, "Towards of rotations")

	Near(math.clamp(5, 0, 3), 3, "math.clamp")
	Near(math.mix(0, 10, 0.25), 2.5, "math.mix")
	Near(math.towards(0, -10, 4), -4, "math.towards")
	That(math.round(2.6) == 3 and math.sign(-0.5) == -1, "math.round and math.sign")
	Check.Done("Numbers")
end

return Numbers
