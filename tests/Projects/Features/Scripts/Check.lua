-- What the other scripts use to say whether the engine does what it should.
local Check = {}

-- Stops the script that calls it, at its line, if something is not as it should be.
function Check.That(isTrue, what)
	if not isTrue then
		error("not as it should be: " .. what, 2)
	end
end

-- Of numbers and vectors.
function Check.Near(is, should, what)
	local far = type(is) == "number" and math.abs(is - should) or is:Distance(should)
	if far > 0.01 then
		error(string.format("%s is %s and should be %s", what, is, should), 2)
	end
end

-- The script is through with all of it. The test looks for these.
function Check.Done(name)
	Shared.Done = Shared.Done or {}
	Shared.Done[name] = true
	Log.Info(name .. " is done")
end

return Check
