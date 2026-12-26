#pragma once
// Keys for the other side of a figure: what the left arm does, mirrored, for the right one.
#include "Editor/Animation/ClipDoc.h"

namespace Engine::Editor
{

// "LeftArm" for "RightArm", "Arm.L" for "Arm.R", and the other way round, written as it was. One without a side stays
// as it is. If it names several, all of them change: the left corner of the right eye is across from the right one of
// the left eye.
std::string NameOnOtherSide(std::string_view name);

// The same keys for the joints on the other side, mirrored across the plane X = 0 of the figure as it rests in the
// document. Those of a joint without a side, like the head, are mirrored and stay with it. Left out are the keys of a
// joint that is not in the document, or whose NameOnOtherSide is not.
// Where the axes of both joints lie as mirrored, up to their signs, keys keep their handles, and the curves are exact
// at every time. Otherwise X, Y and Z are worked out together: they are exact at the times of the keys, all three have
// one at each of these, so that there may be more than before, and their handles are automatic.
// Comes by joint, channel and time, as from ClipDoc::Copy.
std::vector<CopiedKey> Flipped(const ClipDoc& doc, std::vector<CopiedKey> keys);

} // namespace Engine::Editor
