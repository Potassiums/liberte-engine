#include "Render/ReferenceImage.h"

#include "Engine/Core/File.h"

#include <cstdlib>
#include <format>

namespace Tests
{

std::string CheckAgainstReference(const std::string& name, const Engine::Image& image, Tolerance tolerance)
{
	const std::filesystem::path folder = Engine::PathFromUtf8(TESTS_FOLDER);
	const std::filesystem::path outputs = Engine::PathFromUtf8(OUTPUT_FOLDER);
	const std::filesystem::path output = outputs / (name + ".png");
	if (const auto saved = Engine::SavePng(output, image); !saved)
		return saved.GetError().Describe();
	const auto reference = Engine::LoadPng(folder / "References" / (name + ".png"));
	if (!reference)
		return "no reference to compare with: " + reference.GetError().Describe() + ". The new picture is " +
			   Engine::PathToUtf8(output);
	if (reference->Width != image.Width || reference->Height != image.Height)
		return std::format(
			"{} is {}x{}, its reference {}x{}", name, image.Width, image.Height, reference->Width, reference->Height);

	const Engine::ImageDifference difference = Engine::Compare(image, *reference, tolerance.Channel);
	if (difference.Share <= tolerance.Share)
		return "";
	Engine::Image marked(image.Width, image.Height);
	for (size_t i = 0; i < marked.Pixels.size(); ++i)
	{
		const int apart = std::abs(int(image.Pixels[i]) - int(reference->Pixels[i]));
		marked.Pixels[i] = i % 4 == 3 ? uint8_t(255) : uint8_t(std::min(255, apart * 8));
	}
	const std::filesystem::path beside = outputs / (name + ".difference.png");
	const auto saved = Engine::SavePng(beside, marked);
	return std::format("{}: {:.3f} % of the pixels differ, by {} at most. See {}", name, difference.Share * 100,
		difference.Greatest, saved ? Engine::PathToUtf8(beside) : saved.GetError().Describe());
}

} // namespace Tests
