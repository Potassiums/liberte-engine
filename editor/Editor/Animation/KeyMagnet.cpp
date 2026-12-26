#include "Editor/Animation/KeyMagnet.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor
{

// Among more keys than these there is always one that is as high as another, and they would never move smoothly.
static constexpr size_t s_MostAlongValues = 64;

KeyMagnet::KeyMagnet(const ClipDoc& doc, const KeySet& dragged, std::span<const ChannelRef> seen, bool copies)
	: m_Doc(doc),
	  m_Dragged(dragged),
	  m_Seen(seen),
	  m_HasDragged(copies)
{
	for (const ChannelRef& channel : seen)
		for (const CurveKey& key : doc.CurveOf(channel))
			if (const KeyRef ref{channel.Joint, channel.Channel, key.Seconds}; IsThere(ref))
				m_Others.push_back(ref);
	std::ranges::sort(m_Others, {}, [](const KeyRef& key) { return std::tuple(key.Seconds, key.Joint, key.Channel); });
}

std::optional<KeyMagnet::Pull> KeyMagnet::AlongTime(float bySeconds, float reach) const
{
	std::optional<Pull> best;
	const auto wouldCover = [&](const KeyRef& key, float seconds)
	{
		const CurveKey* own = m_Doc.KeyAt(key.On(), seconds);
		return own && IsThere({key.Joint, key.Channel, own->Seconds});
	};
	for (const KeyRef& key : m_Dragged.All())
	{
		const float at = key.Seconds + bySeconds;
		const auto see = [&](const KeyRef& other)
		{
			if (std::abs(other.Seconds - at) > reach)
				return false;
			if (wouldCover(key, other.Seconds))
				return true;
			reach = std::abs(other.Seconds - at);
			best = Pull{other.Seconds - at, key, other};
			return false;
		};
		const auto from = std::ranges::lower_bound(m_Others, at, {}, &KeyRef::Seconds);
		for (auto after = from; after != m_Others.end() && see(*after); ++after)
			;
		for (auto before = from; before != m_Others.begin() && see(*std::prev(before)); --before)
			;
	}
	// Nor under the others that are dragged along with it.
	if (best && std::ranges::any_of(m_Dragged.All(),
					[&](const KeyRef& key) { return wouldCover(key, key.Seconds + bySeconds + best->By); }))
		return {};
	return best;
}

std::optional<KeyMagnet::Pull> KeyMagnet::AlongValues(
	const std::function<float(float seconds)>& timeOf, float byValue, float reach) const
{
	std::optional<Pull> best;
	if (m_Dragged.Count() > s_MostAlongValues)
		return best;
	for (const KeyRef& ref : m_Dragged.All())
	{
		const CurveKey* key = m_Doc.KeyOf(ref);
		if (!key)
			continue;
		const float at = timeOf(key->Seconds), high = key->Value + byValue;
		const auto see = [&](const ChannelRef& on, const CurveKey& other)
		{
			if (std::abs(other.Value - high) > reach)
				return;
			reach = std::abs(other.Value - high);
			best = Pull{other.Value - high, ref, {on.Joint, on.Channel, other.Seconds}};
		};
		for (const ChannelRef& channel : m_Seen)
		{
			const Curve& curve = m_Doc.CurveOf(channel);
			const auto isThere = [&](const CurveKey& one)
			{ return IsThere({channel.Joint, channel.Channel, one.Seconds}); };
			if (channel != ref.On())
			{
				if (const CurveKey* other = m_Doc.KeyAt(channel, at);
					other && PartOf(channel.Channel) == PartOf(ref.Channel) && isThere(*other))
					see(channel, *other);
				continue;
			}
			const auto from = std::ranges::lower_bound(curve, at, {}, &CurveKey::Seconds);
			if (const auto next = std::find_if(from, curve.end(), isThere); next != curve.end())
				see(channel, *next);
			if (const auto last = std::find_if(std::reverse_iterator(from), curve.rend(), isThere);
				last != curve.rend())
				see(channel, *last);
		}
	}
	return best;
}

std::vector<KeyRef> KeyMagnet::StandingAt(float seconds) const
{
	std::vector<KeyRef> out;
	for (auto key = std::ranges::upper_bound(m_Others, seconds - SameKeySeconds, {}, &KeyRef::Seconds);
		key != m_Others.end() && key->Seconds < seconds + SameKeySeconds; ++key)
		out.push_back(*key);
	return out;
}

} // namespace Engine::Editor
