#pragma once
// What keys stop at while they are dragged: other keys, over or under which they come to stand, or which are as high.
#include "Editor/Animation/ClipDoc.h"

namespace Engine::Editor
{

class KeyMagnet
{
public:
	struct Pull
	{
		float By = 0; // So much further than they were dragged.
		KeyRef Key;   // The one that comes to stand with another, as it was before all this,
		KeyRef At;    // and that other one.
	};

	// `doc`: before they were dragged. `seen`: the curves whose keys count. `copies`: those that are dragged stay as
	// well, and count too.
	KeyMagnet(const ClipDoc& doc, const KeySet& dragged, std::span<const ChannelRef> seen, bool copies);

	// The nearest key of any other curve, unless a dragged one would come to lie on one of its own, which would be
	// lost.
	std::optional<Pull> AlongTime(float bySeconds, float reach) const;
	// The keys beside it on its own curve, and those of the others at the same time. `timeOf`: where the time of a key
	// goes. `reach`: in the curves' values.
	std::optional<Pull> AlongValues(
		const std::function<float(float seconds)>& timeOf, float byValue, float reach) const;
	// The keys that do not move and stand at this time.
	std::vector<KeyRef> StandingAt(float seconds) const;

private:
	bool IsThere(const KeyRef& key) const { return m_HasDragged || !m_Dragged.Has(key); }

	const ClipDoc& m_Doc;
	const KeySet& m_Dragged;
	std::span<const ChannelRef> m_Seen;
	bool m_HasDragged;
	std::vector<KeyRef> m_Others; // By time.
};

} // namespace Engine::Editor
