#pragma once
// Compares a picture with the one that was looked at and accepted, in tests/References.
//
// The new picture is written to tests/Output/<build>, and the differences beside it when they are too many. To accept
// it, look at it, and then copy it to tests/References by hand: nothing here does that by itself.
#include "Engine/Core/Image.h"

#include <string>

namespace Tests
{

struct Tolerance
{
	int Channel = 6;      // Of 255: how far a pixel may be off without counting.
	double Share = 0.002; // How many pixels may be off by more.
};

// Empty: they agree. Else what is wrong, for the test's message.
std::string CheckAgainstReference(const std::string& name, const Engine::Image& image, Tolerance tolerance = {});

} // namespace Tests
