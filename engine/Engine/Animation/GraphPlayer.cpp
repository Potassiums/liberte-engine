#include "Engine/Animation/GraphPlayer.h"

#include "Engine/Animation/GraphNodes.h"
#include "Engine/Animation/MotionEvents.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace Engine
{

namespace
{

constexpr size_t s_MostStays = 4; // That fade into each other. The oldest ones become one that stands still.
constexpr float s_Endless = std::numeric_limits<float>::infinity();
constexpr float s_NoWeight = 1e-6f;
constexpr float s_NoTime = 1e-4f; // Steps are added up with a little that is lost.

float Smooth(float share)
{
	return share * share * (3 - 2 * share);
}

float RoundOf(float phase)
{
	return phase - std::floor(phase);
}

// How far a change of `length` seconds has come after some more of them.
float Onward(float faded, float seconds, float length)
{
	return length > 0 ? std::clamp(faded + seconds / length, 0.0f, 1.0f) : seconds < 0 ? 0.0f : 1.0f;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------

GraphProgram::GraphProgram(std::shared_ptr<const AnimationGraph> graph)
	: Source(std::move(graph))
{
	static std::atomic<uint64_t> s_Last = 0;
	Key = ++s_Last;
	const AnimationGraph& from = *Source;
	const auto placeOf = [](const auto& all, uint32_t id)
	{
		for (size_t i = 0; i < all.size(); i++)
			if (all[i].Id == id)
				return static_cast<int>(i);
		return -1;
	};
	const std::vector<FormulaName> names = FormulaNamesOf(from, false), withTime = FormulaNamesOf(from, true);
	for (const GraphNode& node : from.Nodes)
	{
		Node& made = Nodes.emplace_back();
		made.Kind = node.Kind;
		made.Points = node.Points;
		if (node.Kind == GraphNodeKind::Blend2D)
			made.Plane = BlendPlane(node.Points);
		made.Clip = node.Clip;
		for (const GraphSocket& socket : InputsOf(node))
		{
			const GraphWire* wire = socket.HasPin ? from.WireInto(node.Id, socket.Name) : nullptr;
			const int source = wire ? placeOf(from.Nodes, wire->From) : -1;
			if (socket.Sort == GraphSort::Pose)
				made.Poses.push_back(source);
			else if (socket.Sort == GraphSort::Vec3)
				made.Vectors.push_back({Engine::Vec3Of(node, socket.Name), source});
			else if (socket.Sort == GraphSort::Quat)
				made.Turns.push_back({Engine::QuatOf(node, socket.Name), source});
			else
				made.Numbers.push_back({Engine::NumberOf(node, socket.Name), source});
		}
		made.Loops = !Chose(node, "Once");
		made.IsSynced = !Chose(node, "Free");
		made.IsRandom = Chose(node, "AtRandom");
		made.Holds = Chose(node, "Hold");
		made.Joint = node.Joint;
		if (node.Kind == GraphNodeKind::LookAt)
		{
			made.Axis = AxisNamed(ChosenOf(node, 0));
			made.Up = AxisNamed(ChosenOf(node, 1));
		}
		if (node.Kind == GraphNodeKind::Parameter)
			for (size_t i = 0; i < from.Parameters.size(); i++)
				if (IsSameName(from.Parameters[i].Name, node.Parameter))
					made.Parameter = static_cast<int>(i);
		if (node.Kind == GraphNodeKind::Expression)
			if (Result<Formula> formula = Formula::Read(node.Code, names))
				made.Code = formula.Take();
		if (node.Kind == GraphNodeKind::StateMachine)
		{
			made.Machine = static_cast<int>(Machines.size());
			int first = placeOf(from.States, node.First);
			if (first < 0)
				for (size_t i = from.States.size(); i-- > 0;)
					if (from.States[i].Machine == node.Id)
						first = static_cast<int>(i);
			Machines.push_back({node.Id, first});
		}
	}

	for (const GraphState& state : from.States)
	{
		State& made = States.emplace_back();
		made.Id = state.Id;
		made.Name = state.Name;
		made.StartsAgain = state.StartsAgain;
		std::vector<const GraphTransition*> out;
		for (const bool isAny : {false, true})
			for (const GraphTransition& each : from.Transitions)
				if (!each.IsOff && each.Machine == state.Machine && each.From == (isAny ? 0 : state.Id) &&
					each.To != state.Id)
					out.push_back(&each);
		std::ranges::stable_sort(out, {}, &GraphTransition::Priority);
		for (const GraphTransition* each : out)
		{
			Change change{.Id = each->Id,
				.To = placeOf(from.States, each->To),
				.IsBeforeTheEnd = each->When == TransitionMoment::BeforeTheEnd,
				.IsSmooth = each->Curve == TransitionCurve::Smooth,
				.Seconds = each->Seconds};
			if (each->Wait == TransitionWait::Condition)
			{
				Result<Formula> formula = Formula::Read(each->Condition, withTime);
				if (!formula || formula->Gives() != FormulaSort::Switch)
					continue; // It never holds. ProblemsOf says why.
				change.Condition = formula.Take();
			}
			made.Changes.push_back(std::move(change));
		}
	}

	for (size_t g = 0; g <= from.States.size(); g++)
	{
		Graph& made = Graphs.emplace_back();
		const GraphNode* output = from.OutputOf(g == 0 ? 0 : from.States[g - 1].Id);
		made.Output = output ? placeOf(from.Nodes, output->Id) : -1;
		// Whoever takes a pose comes after it when the graph is walked from the Output, so the other way round.
		std::vector<bool> isSeen(Nodes.size());
		std::vector<std::pair<int, size_t>> path;
		if (made.Output >= 0)
			path.push_back({made.Output, 0});
		while (!path.empty())
		{
			const auto [node, next] = path.back();
			const std::vector<int>& poses = Nodes[static_cast<size_t>(node)].Poses;
			if (next == poses.size())
			{
				made.Order.push_back(node);
				path.pop_back();
				continue;
			}
			path.back().second++;
			if (const int pose = poses[next]; pose >= 0 && !isSeen[static_cast<size_t>(pose)])
			{
				isSeen[static_cast<size_t>(pose)] = true;
				path.push_back({pose, 0});
			}
		}
		for (const int number : made.Order) // Here those that go into a node come before it.
			if (Node& node = Nodes[static_cast<size_t>(number)]; !node.Poses.empty())
				node.Loops = std::ranges::any_of(
					node.Poses, [&](int pose) { return pose >= 0 && Nodes[static_cast<size_t>(pose)].Loops; });
			else
				node.Loops = node.Loops && node.Clip;
		std::ranges::reverse(made.Order);
	}
}

// ---------------------------------------------------------------------------------------------------------------------

float GraphPlayer::SecondsOf(AssetId clip) const
{
	const Animation* animation = clip ? (*m_FindClip)(clip) : nullptr;
	return animation ? animation->Seconds : 0;
}

float GraphPlayer::NumberOf(const GraphProgram::Number& number) const
{
	return number.From < 0 ? number.Fixed : m_Play->Nodes[static_cast<size_t>(number.From)].Value;
}

vec3 GraphPlayer::Vec3Of(const GraphProgram::Three& vector) const
{
	return vector.From < 0 ? vector.Fixed : m_Play->Nodes[static_cast<size_t>(vector.From)].Vec3;
}

quat GraphPlayer::QuatOf(const GraphProgram::Turn& turn) const
{
	return turn.From < 0 ? turn.Fixed : m_Play->Nodes[static_cast<size_t>(turn.From)].Quat;
}

int GraphPlayer::IndexOfState(uint32_t id) const
{
	const auto found = std::ranges::find(m_Program->States, id, &GraphProgram::State::Id);
	return found == m_Program->States.end() ? -1 : static_cast<int>(found - m_Program->States.begin());
}

// Where each pose of a blend counts how much. They add up to 1.
void GraphPlayer::FindShares(const GraphProgram::Node& node, std::vector<float>& shares) const
{
	const size_t count = node.Points.size();
	shares.assign(node.Poses.size(), 0);
	if (count == 0)
		return;
	const vec2 at(NumberOf(node.Numbers[0]), node.Kind == GraphNodeKind::Blend2D ? NumberOf(node.Numbers[1]) : 0);
	if (node.Kind == GraphNodeKind::Blend1D)
	{
		std::optional<size_t> below, above;
		for (size_t i = 0; i < count; i++)
		{
			const float x = node.Points[i].x;
			if (x <= at.x && (!below || x > node.Points[*below].x))
				below = i;
			if (x >= at.x && (!above || x < node.Points[*above].x))
				above = i;
		}
		if (!below || !above)
		{
			shares[below ? *below : above.value_or(0)] = 1;
			return;
		}
		const float low = node.Points[*below].x, high = node.Points[*above].x;
		const float share = high > low ? (at.x - low) / (high - low) : 0;
		shares[*below] += 1 - share;
		shares[*above] += share;
		return;
	}
	node.Plane.FindShares(at, shares);
}

float GraphPlayer::LengthOf(int node)
{
	if (node < 0)
		return 0;
	if (const float known = m_Scratch[static_cast<size_t>(node)].Length; known >= 0)
		return known;
	const GraphProgram::Node& from = m_Program->Nodes[static_cast<size_t>(node)];
	const auto isSo = [&](float length) { return m_Scratch[static_cast<size_t>(node)].Length = length; };
	switch (from.Kind)
	{
	case GraphNodeKind::Clip:
	{
		const float speed = std::abs(NumberOf(from.Numbers[0]));
		return isSo(speed > 0 ? SecondsOf(from.Clip) / speed : 0);
	}
	case GraphNodeKind::Speed:
	{
		const float speed = std::abs(NumberOf(from.Numbers[0]));
		return isSo(speed > 0 ? LengthOf(from.Poses[0]) / speed : 0);
	}
	case GraphNodeKind::LookAt:
	case GraphNodeKind::TwoBoneIK:
		return isSo(LengthOf(from.Poses[0]));
	case GraphNodeKind::Blend1D:
	case GraphNodeKind::Blend2D:
	{
		if (!from.IsSynced)
			return 0;
		std::vector<float> shares;
		FindShares(from, shares);
		float sum = 0, length = 0;
		for (size_t i = 0; i < shares.size(); i++)
			if (const float one = shares[i] > 0 ? LengthOf(from.Poses[i]) : 0; one > 0)
			{
				sum += shares[i];
				length += shares[i] * one;
			}
		return isSo(sum > 0 ? length / sum : 0);
	}
	default:
		return 0;
	}
}

float GraphPlayer::RemainingOf(int node, float rate)
{
	if (node < 0)
		return 0;
	const GraphProgram::Node& from = m_Program->Nodes[static_cast<size_t>(node)];
	const GraphNodePlay& play = m_Play->Nodes[static_cast<size_t>(node)];
	const auto over = [](float seconds, float speed) { return speed > 0 ? seconds / speed : s_Endless; };
	switch (from.Kind)
	{
	case GraphNodeKind::Output:
	case GraphNodeKind::OneShot:
	case GraphNodeKind::LookAt:
	case GraphNodeKind::TwoBoneIK:
		return RemainingOf(from.Poses[0], rate);
	case GraphNodeKind::Clip:
	{
		const float speed = NumberOf(from.Numbers[0]) * rate;
		if (play.HasEnded)
			return 0;
		return over(SecondsOf(from.Clip) * (speed < 0 ? play.Phase : 1 - play.Phase), std::abs(speed));
	}
	case GraphNodeKind::Speed:
		return RemainingOf(from.Poses[0], rate * NumberOf(from.Numbers[0]));
	case GraphNodeKind::Blend1D:
	case GraphNodeKind::Blend2D:
	{
		if (const float length = LengthOf(node); length > 0)
			return play.HasEnded ? 0 : over(length * (1 - play.Phase), std::abs(rate));
		const auto heaviest = std::ranges::max_element(play.Shares);
		return heaviest == play.Shares.end()
				   ? 0
				   : RemainingOf(from.Poses[static_cast<size_t>(heaviest - play.Shares.begin())], rate);
	}
	case GraphNodeKind::Switch:
		return RemainingOf(from.Poses[NumberOf(from.Numbers[0]) > 0.5f ? 1 : 0], rate);
	case GraphNodeKind::Sequence:
		if (!from.IsRandom && static_cast<size_t>(play.At) + 1 < from.Poses.size())
			return s_Endless; // The others come first.
		return RemainingOf(from.Poses[std::min(static_cast<size_t>(play.At), from.Poses.size() - 1)], rate);
	case GraphNodeKind::StateMachine:
	{
		const std::vector<GraphStay>& stays = m_Play->Machines[static_cast<size_t>(from.Machine)].Stays;
		const int state = stays.empty() ? -1 : IndexOfState(stays.back().State);
		return state < 0 ? 0 : RemainingOf(m_Program->Graphs[static_cast<size_t>(state) + 1].Output, rate);
	}
	default:
		return 0;
	}
}

void GraphPlayer::Forget(int node)
{
	m_Forgets++;
	if (node >= 0)
		ForgetBelow(static_cast<size_t>(node));
}

void GraphPlayer::ForgetBelow(size_t node)
{
	Scratch& scratch = m_Scratch[node];
	if (scratch.Forgotten == m_Forgets)
		return;
	scratch.Forgotten = m_Forgets;
	scratch.Before = 0;
	m_Play->Nodes[node].HasBegun = false;
	for (const int pose : m_Program->Nodes[node].Poses)
		if (pose >= 0)
			ForgetBelow(static_cast<size_t>(pose));
}

void GraphPlayer::ForgetState(size_t state)
{
	for (const int node : m_Program->Graphs[state + 1].Order)
	{
		m_Scratch[static_cast<size_t>(node)].Before = 0;
		m_Play->Nodes[static_cast<size_t>(node)].HasBegun = false;
	}
}

// ---------------------------------------------------------------------------------------------------------------------

void GraphPlayer::Give(int node, std::span<const GraphShare> into, float share, float rate, bool leads, const Drive& by)
{
	float weight = 0;
	for (const GraphShare& each : into)
		weight += each.Weight * share;
	if (weight <= s_NoWeight)
		return;
	if (node < 0)
	{
		for (const GraphShare& each : into)
			m_Play->Clips.push_back({{}, 0, each.Weight * share, each.Aim});
		return;
	}
	Scratch& scratch = m_Scratch[static_cast<size_t>(node)];
	for (const GraphShare& each : into)
		if (const auto known = std::ranges::find(scratch.Into, each.Aim, &GraphShare::Aim); known != scratch.Into.end())
			known->Weight += each.Weight * share;
		else
			scratch.Into.push_back({each.Aim, each.Weight * share});
	scratch.Weight += weight;
	scratch.Rate += weight * rate;
	scratch.Leads |= leads;
	if (!scratch.By.IsOn)
		scratch.By = by;
}

void GraphPlayer::RunGraph(size_t graph, const Way& way, const std::string& name)
{
	const GraphProgram::Graph& from = m_Program->Graphs[graph];
	Give(from.Output, way.Into, way.Share, way.Rate, way.Leads);
	for (const int number : from.Order)
	{
		const auto at = static_cast<size_t>(number);
		const Scratch& scratch = m_Scratch[at];
		if (scratch.Weight <= 0)
			continue;
		const GraphProgram::Node& node = m_Program->Nodes[at];
		GraphNodePlay& play = m_Play->Nodes[at];
		const float rate = scratch.Rate / scratch.Weight;
		const bool goesOn = way.GoesOn && play.HasBegun, begins = scratch.Before <= 0 && !goesOn;
		play.HasBegun = true;
		play.Weight = scratch.Weight;
		switch (node.Kind)
		{
		case GraphNodeKind::Output:
			Give(node.Poses[0], scratch.Into, 1, rate, scratch.Leads);
			break;
		case GraphNodeKind::Speed:
			Give(node.Poses[0], scratch.Into, 1, rate * NumberOf(node.Numbers[0]), scratch.Leads, scratch.By);
			break;
		case GraphNodeKind::LookAt:
		case GraphNodeKind::TwoBoneIK:
			RunAim(at, rate);
			break;
		case GraphNodeKind::Clip:
			RunClip(at, rate, begins, name);
			break;
		case GraphNodeKind::Blend1D:
		case GraphNodeKind::Blend2D:
			RunBlend(at, rate, begins);
			break;
		case GraphNodeKind::Switch:
			RunSwitch(at, rate, begins);
			break;
		case GraphNodeKind::OneShot:
			RunOneShot(at, rate, begins);
			break;
		case GraphNodeKind::Sequence:
			RunSequence(at, rate, begins);
			break;
		case GraphNodeKind::StateMachine:
			RunMachine(at, rate, begins, goesOn && scratch.Before <= 0);
			break;
		default:
			break;
		}
	}
}

void GraphPlayer::RunClip(size_t at, float rate, bool begins, const std::string& name)
{
	const GraphProgram::Node& node = m_Program->Nodes[at];
	GraphNodePlay& play = m_Play->Nodes[at];
	const Scratch& scratch = m_Scratch[at];
	const Animation* clip = node.Clip ? (*m_FindClip)(node.Clip) : nullptr;
	const float length = clip ? clip->Seconds : 0, own = NumberOf(node.Numbers[0]), speed = own * rate,
				offset = node.Numbers[1].Fixed;
	if (begins)
		play.Phase = !node.Loops && offset == 0 && speed < 0 ? 1 : node.Loops ? RoundOf(offset) : offset;
	float from = play.Phase, to = length > 0 ? from + m_Seconds * speed / length : from;
	if (scratch.By.IsOn)
	{
		const float shift = std::floor(scratch.By.From + offset);
		from = scratch.By.From + offset - shift;
		to = scratch.By.To + offset - shift;
		if (own < 0)
		{
			from = 1 - from;
			to = 1 - to;
		}
	}
	if (scratch.Leads && m_Teller && clip && m_Seconds > 0)
		TellEvents(*m_Teller, name.empty() ? node.ClipName : name, *clip, from, node.Loops ? to : std::min(to, 1.0f),
			node.Loops, m_Step);
	play.Phase = node.Loops ? RoundOf(to) : std::clamp(to, 0.0f, 1.0f);
	play.HasEnded = to >= 1 || (to < from && to <= 0);
	for (const GraphShare& each : scratch.Into)
		m_Play->Clips.push_back({clip ? node.Clip : AssetId(), play.Phase * length, each.Weight, each.Aim});
}

void GraphPlayer::RunAim(size_t at, float rate)
{
	const GraphProgram::Node& node = m_Program->Nodes[at];
	const Scratch& scratch = m_Scratch[at];
	const auto weight = [&](size_t number) { return std::clamp(NumberOf(node.Numbers[number]), 0.0f, 1.0f); };
	const bool isLimb = node.Kind == GraphNodeKind::TwoBoneIK;
	const float strength = weight(0), turnStrength = isLimb ? weight(1) : 0;
	if (strength <= 0 && turnStrength <= 0) // Nothing is turned, so nothing has to be mixed for it either.
		return Give(node.Poses[0], scratch.Into, 1, rate, scratch.Leads, scratch.By);
	const GraphShare inside{static_cast<int>(m_Play->Aims.size()), scratch.Weight};
	m_Play->Aims.push_back({.Node = m_Play->Nodes[at].Node,
		.Target = Vec3Of(node.Vectors[0]),
		.Strength = strength,
		.Turn = isLimb ? QuatOf(node.Turns[0]) : quat(1, 0, 0, 0),
		.Pole = isLimb ? Vec3Of(node.Vectors[1]) : vec3(0),
		.TurnStrength = turnStrength,
		.Into = scratch.Into});
	Give(node.Poses[0], {&inside, 1}, 1, rate, scratch.Leads, scratch.By);
}

void GraphPlayer::RunBlend(size_t at, float rate, bool begins)
{
	const GraphProgram::Node& node = m_Program->Nodes[at];
	GraphNodePlay& play = m_Play->Nodes[at];
	const Scratch& scratch = m_Scratch[at];
	FindShares(node, play.Shares);
	const size_t heaviest = static_cast<size_t>(std::ranges::max_element(play.Shares) - play.Shares.begin());
	Drive drive;
	if (node.IsSynced)
	{
		const float length = LengthOf(static_cast<int>(at));
		if (begins)
			play.Phase = 0;
		drive = scratch.By.IsOn
					? scratch.By
					: Drive{true, play.Phase, play.Phase + (length > 0 ? m_Seconds * std::abs(rate) / length : 0)};
		if (!node.Loops)
			drive.To = std::min(drive.To, 1.0f);
		play.Phase = node.Loops ? RoundOf(drive.To) : drive.To;
		play.HasEnded = drive.To >= 1;
	}
	for (size_t i = 0; i < node.Poses.size(); i++)
		if (play.Shares[i] > 0)
			Give(node.Poses[i], scratch.Into, play.Shares[i], rate, scratch.Leads && i == heaviest,
				node.IsSynced && LengthOf(node.Poses[i]) > 0 ? drive : Drive());
}

void GraphPlayer::RunSwitch(size_t at, float rate, bool begins)
{
	const GraphProgram::Node& node = m_Program->Nodes[at];
	GraphNodePlay& play = m_Play->Nodes[at];
	const Scratch& scratch = m_Scratch[at];
	const bool isOn = NumberOf(node.Numbers[0]) > 0.5f;
	play.Phase = begins ? float(isOn) : Onward(play.Phase, isOn ? m_Seconds : -m_Seconds, node.Numbers[1].Fixed);
	if (node.Numbers[1].Fixed <= 0)
		play.Phase = float(isOn);
	const float share = Smooth(play.Phase);
	play.Shares = {1 - share, share};
	Give(node.Poses[0], scratch.Into, 1 - share, rate, scratch.Leads && !isOn);
	Give(node.Poses[1], scratch.Into, share, rate, scratch.Leads && isOn);
}

void GraphPlayer::RunOneShot(size_t at, float rate, bool begins)
{
	const GraphProgram::Node& node = m_Program->Nodes[at];
	GraphNodePlay& play = m_Play->Nodes[at];
	const Scratch& scratch = m_Scratch[at];
	if (begins)
	{
		play.At = 0;
		play.Phase = play.Value = 0;
	}
	const float now = NumberOf(node.Numbers[0]) > 0.5f ? 1.0f : 0.0f, fadeIn = node.Numbers[1].Fixed,
				fadeOut = node.Numbers[2].Fixed;
	const bool isTold = now > play.Value;
	play.Value = now;
	if (isTold)
	{
		play.At = 1;
		Forget(node.Poses[1]);
	}
	else if (play.At == 1 && RemainingOf(node.Poses[1], rate) <= fadeOut + s_NoTime)
		play.At = 2;
	if (play.At == 1)
		play.Phase = Onward(play.Phase, m_Seconds, fadeIn);
	else if (play.At == 2)
	{
		play.Phase = fadeOut > 0 ? Onward(play.Phase, -m_Seconds, fadeOut) : 0;
		if (play.Phase <= 0)
			play.At = 0;
	}
	const float share = Smooth(play.Phase);
	play.Shares = {1 - share, share};
	Give(node.Poses[0], scratch.Into, 1 - share, rate, scratch.Leads && play.At != 1);
	Give(node.Poses[1], scratch.Into, share, rate, scratch.Leads && play.At == 1);
}

void GraphPlayer::RunSequence(size_t at, float rate, bool begins)
{
	const GraphProgram::Node& node = m_Program->Nodes[at];
	GraphNodePlay& play = m_Play->Nodes[at];
	const Scratch& scratch = m_Scratch[at];
	const int count = static_cast<int>(node.Poses.size());
	const float fade = node.Numbers[0].Fixed;
	const auto anyBut = [&](int not_) // -1: any.
	{
		uint32_t& chance = m_Play->Chance;
		chance ^= chance << 13;
		chance ^= chance >> 17;
		chance ^= chance << 5;
		const int among = not_ < 0 ? count : count - 1;
		const int pick = static_cast<int>(chance % static_cast<uint32_t>(std::max(among, 1)));
		return not_ >= 0 && pick >= not_ ? pick + 1 : pick;
	};
	if (begins || play.At >= count)
	{
		play.At = node.IsRandom ? anyBut(-1) : 0;
		play.Before = -1;
		play.Phase = 1;
	}
	else if (const float left = RemainingOf(node.Poses[static_cast<size_t>(play.At)], rate);
		left <= s_NoTime || (play.Phase >= 1 && left <= fade + s_NoTime))
	{
		const bool isLast = play.At + 1 == count;
		const int next = count == 1      ? 0
						 : node.IsRandom ? anyBut(play.At)
						 : !isLast       ? play.At + 1
						 : node.Holds    ? play.At
										 : 0;
		if (next != play.At)
		{
			play.Before = play.At;
			play.At = next;
			play.Phase = 0;
			Forget(node.Poses[static_cast<size_t>(next)]);
		}
		else if (count == 1 && !node.Holds && left <= s_NoTime)
			Forget(node.Poses[0]);
	}
	play.Phase = Onward(play.Phase, m_Seconds, fade);
	if (play.Phase >= 1)
		play.Before = -1;
	const float share = play.Before < 0 ? 1 : Smooth(play.Phase);
	play.Shares.assign(node.Poses.size(), 0);
	play.Shares[static_cast<size_t>(play.At)] = share;
	if (play.Before >= 0)
		play.Shares[static_cast<size_t>(play.Before)] = 1 - share;
	for (int i = 0; i < count; i++)
		if (const float one = play.Shares[static_cast<size_t>(i)]; one > 0)
			Give(node.Poses[static_cast<size_t>(i)], scratch.Into, one, rate, scratch.Leads && i == play.At);
}

// ---------------------------------------------------------------------------------------------------------------------

const GraphProgram::Change* GraphPlayer::FindChange(const GraphStay& stay, float rate)
{
	const int state = IndexOfState(stay.State);
	if (state < 0)
		return nullptr;
	const int output = m_Program->Graphs[static_cast<size_t>(state) + 1].Output;
	m_Values.back() = stay.Seconds;
	for (const GraphProgram::Change& change : m_Program->States[static_cast<size_t>(state)].Changes)
	{
		if (change.Condition)
		{
			if (change.Condition->Run(m_Values) != 0)
				return &change;
			continue;
		}
		const float left = RemainingOf(output, rate);
		// A clip that is shorter than the change into it and out of it is seen for a while nevertheless.
		const float early = !change.IsBeforeTheEnd ? 0 : std::min(change.Seconds, (stay.Seconds + left) / 2);
		if (left <= early + s_NoTime)
			return &change;
	}
	return nullptr;
}

std::optional<GraphProgram::Change> GraphPlayer::FindAsked(uint32_t machine) const
{
	const AnimationGraph& graph = *m_Program->Source;
	const GraphTransition* change = graph.FindTransition(m_Play->Asked);
	const GraphState* state = graph.FindState(change ? change->To : m_Play->Asked);
	if (!state || state->Machine != machine)
		return {};
	GraphProgram::Change way{.To = IndexOfState(state->Id), .Seconds = GraphTransition().Seconds};
	if (change)
	{
		way.Id = change->Id;
		way.IsSmooth = change->Curve == TransitionCurve::Smooth;
		way.Seconds = change->Seconds;
	}
	return way;
}

// As it was to be seen one step ago, for as long as it still fades out.
void GraphPlayer::Hold(GraphStay& stay) const
{
	if (stay.IsHeld)
		return;
	stay.IsHeld = true;
	const size_t lastAim = std::min(stay.FirstAim + stay.AimCount, m_AimsBefore.size());
	const auto within = [&](int aim) // By its place among those of the stay. Those further on are not the stay's.
	{
		return aim >= static_cast<int>(stay.FirstAim) && aim < static_cast<int>(lastAim)
				   ? aim - static_cast<int>(stay.FirstAim)
				   : -1;
	};
	float sum = 0;
	for (size_t i = stay.FirstClip; i < std::min(stay.FirstClip + stay.ClipCount, m_ClipsBefore.size()); i++)
	{
		GraphClipPlay clip = m_ClipsBefore[i];
		clip.Aim = within(clip.Aim);
		sum += clip.Weight;
		const auto same = std::ranges::find_if(stay.Held, [&](const GraphClipPlay& each)
			{ return each.Clip == clip.Clip && each.Seconds == clip.Seconds && each.Aim == clip.Aim; });
		if (same != stay.Held.end())
			same->Weight += clip.Weight;
		else
			stay.Held.push_back(clip);
	}
	for (size_t i = stay.FirstAim; i < lastAim; i++)
	{
		GraphAimPlay& aim = stay.HeldAims.emplace_back(m_AimsBefore[i]);
		aim.Into.clear();
		for (const GraphShare& each : m_AimsBefore[i].Into)
			if (const auto same = std::ranges::find(aim.Into, within(each.Aim), &GraphShare::Aim);
				same != aim.Into.end())
				same->Weight += each.Weight;
			else
				aim.Into.push_back({within(each.Aim), each.Weight});
	}
	for (GraphClipPlay& clip : stay.Held)
		clip.Weight /= sum;
	for (GraphAimPlay& aim : stay.HeldAims)
		for (GraphShare& each : aim.Into)
			each.Weight /= sum;
	if (stay.Held.empty())
		stay.Held.push_back({{}, 0, 1});
}

void GraphPlayer::PlayHeld(const GraphStay& stay, std::span<const GraphShare> into)
{
	float weight = 0;
	for (const GraphShare& each : into)
		weight += each.Weight * stay.Share;
	const auto first = static_cast<int>(m_Play->Aims.size());
	const auto place = [&](const GraphShare& held, const auto& put)
	{
		if (held.Aim >= 0)
			put(GraphShare{first + held.Aim, held.Weight * weight});
		else
			for (const GraphShare& each : into)
				put(GraphShare{each.Aim, held.Weight * each.Weight * stay.Share});
	};
	for (const GraphAimPlay& held : stay.HeldAims)
	{
		GraphAimPlay aim = held;
		aim.Into.clear();
		for (const GraphShare& each : held.Into)
			place(each, [&](const GraphShare& share) { aim.Into.push_back(share); });
		m_Play->Aims.push_back(std::move(aim));
	}
	for (const GraphClipPlay& held : stay.Held)
		place({held.Aim, held.Weight},
			[&](const GraphShare& share)
			{
				if (share.Weight > 0)
					m_Play->Clips.push_back({held.Clip, held.Seconds, share.Weight, share.Aim});
			});
}

void GraphPlayer::Enter(std::vector<GraphStay>& stays, const GraphProgram::Change& change)
{
	const GraphProgram::State& state = m_Program->States[static_cast<size_t>(change.To)];
	for (GraphStay& stay : stays) // Its clips can only be at one place, and that belongs to the new stay.
		if (stay.State == state.Id)
			Hold(stay);
	if (state.StartsAgain)
		ForgetState(static_cast<size_t>(change.To));
	if (stays.size() == s_MostStays) // The two oldest become one, so that nothing jumps.
	{
		GraphStay &oldest = stays[0], &next = stays[1];
		Hold(oldest);
		Hold(next);
		const float share = next.IsSmooth ? Smooth(next.Faded) : next.Faded;
		const auto scale = [](GraphStay& stay, float by)
		{
			for (GraphClipPlay& clip : stay.Held)
				clip.Weight *= by;
			for (GraphAimPlay& aim : stay.HeldAims)
				for (GraphShare& each : aim.Into)
					each.Weight *= by;
		};
		scale(next, share);
		scale(oldest, 1 - share);
		const auto shift = static_cast<int>(next.HeldAims.size());
		const auto moved = [&](int aim) { return aim < 0 ? aim : aim + shift; };
		for (GraphClipPlay clip : oldest.Held)
		{
			clip.Aim = moved(clip.Aim);
			next.Held.push_back(clip);
		}
		for (GraphAimPlay& aim : oldest.HeldAims)
		{
			for (GraphShare& each : aim.Into)
				each.Aim = moved(each.Aim);
			next.HeldAims.push_back(std::move(aim));
		}
		stays.erase(stays.begin());
	}
	stays.push_back({.State = state.Id,
		.Transition = change.Id,
		.Faded = 0,
		.FadeSeconds = change.Seconds,
		.IsSmooth = change.IsSmooth});
}

void GraphPlayer::RunMachine(size_t at, float rate, bool begins, bool goesOn)
{
	const Scratch& scratch = m_Scratch[at];
	const auto number = static_cast<size_t>(m_Program->Nodes[at].Machine);
	const GraphProgram::Machine& machine = m_Program->Machines[number];
	std::vector<GraphStay>& stays = m_Play->Machines[number].Stays;
	if (machine.First < 0)
	{
		stays.clear();
		return Give(-1, scratch.Into, 1, rate, false);
	}
	bool isNew = false;
	if (begins || stays.empty())
	{
		const auto first = static_cast<size_t>(machine.First);
		stays.clear();
		stays.push_back({.State = m_Program->States[first].Id});
		if (m_Program->States[first].StartsAgain)
			ForgetState(first);
		isNew = true;
	}
	else if (const std::optional<GraphProgram::Change> asked = FindAsked(machine.Node))
	{
		Enter(stays, *asked);
		isNew = true;
	}
	else if (m_MayChange && !goesOn)
		if (const GraphProgram::Change* change = FindChange(stays.back(), rate))
		{
			Enter(stays, *change);
			isNew = true;
		}

	for (GraphStay& stay : stays)
	{
		stay.Seconds += m_Seconds;
		stay.Faded = Onward(stay.Faded, m_Seconds, stay.FadeSeconds);
	}
	if (stays.back().Faded >= 1)
		stays.erase(stays.begin(), stays.end() - 1);
	float left = 1; // For those below: each covers as much of them as it has come in.
	for (size_t i = stays.size(); i-- > 0;)
	{
		const float faded = stays[i].IsSmooth ? Smooth(stays[i].Faded) : stays[i].Faded;
		stays[i].Share = i == 0 ? left : left * faded;
		left -= stays[i].Share;
	}
	for (size_t i = 0; i < stays.size(); i++)
	{
		GraphStay& stay = stays[i];
		const bool isNewest = i + 1 == stays.size();
		const float weight = scratch.Weight * stay.Share;
		stay.FirstClip = m_Play->Clips.size();
		stay.FirstAim = m_Play->Aims.size();
		if (stay.IsHeld)
			PlayHeld(stay, scratch.Into);
		else if (const int state = IndexOfState(stay.State); state >= 0 && weight > s_NoWeight)
		{
			const GraphProgram::State& from = m_Program->States[static_cast<size_t>(state)];
			RunGraph(static_cast<size_t>(state) + 1,
				{.Into = scratch.Into,
					.Share = stay.Share,
					.Rate = rate,
					.Leads = scratch.Leads && isNewest,
					.GoesOn = goesOn || (isNew && isNewest && !from.StartsAgain)},
				from.Name);
		}
		else
			Give(-1, scratch.Into, stay.Share, rate, false);
		stay.ClipCount = m_Play->Clips.size() - stay.FirstClip;
		stay.AimCount = m_Play->Aims.size() - stay.FirstAim;
	}
}

// ---------------------------------------------------------------------------------------------------------------------

// The parameters as they are now, and what was there of an older version of the graph.
void GraphPlayer::Take(const GraphProgram& program, const Animator& animator, GraphPlay& play, const FindClip& findClip)
{
	m_Program = &program;
	m_Play = &play;
	m_FindClip = &findClip;
	const AnimationGraph& graph = *program.Source;
	m_Values.clear();
	m_Vectors.clear();
	m_Turns.clear();
	for (const GraphParameter& each : graph.Parameters)
	{
		vec3& vector = m_Vectors.emplace_back(each.StartVec3);
		quat& turn = m_Turns.emplace_back(each.StartQuat);
		if (each.Kind == ParameterKind::Vec3 || each.Kind == ParameterKind::Quat)
		{
			for (const AnimatorParameter& set : animator.Parameters)
				if (IsSameName(set.Name, each.Name))
				{
					vector = set.AsVec3();
					turn = set.AsQuat();
				}
			m_Values.push_back(0);
			continue;
		}
		float value = each.Start;
		for (const AnimatorParameter& set : animator.Parameters)
			if (IsSameName(set.Name, each.Name))
				value = set.Value;
		m_Values.push_back(each.Kind != ParameterKind::Number ? float(value > 0.5f)
						   : each.HasLimits()                 ? std::clamp(value, each.Min, each.Max)
															  : value);
	}
	m_Values.push_back(0);

	if (play.Program != program.Key)
	{
		std::vector<GraphNodePlay> nodes;
		for (const GraphNode& node : graph.Nodes)
		{
			const auto known = std::ranges::find(play.Nodes, node.Id, &GraphNodePlay::Node);
			nodes.push_back(known == play.Nodes.end() ? GraphNodePlay{.Node = node.Id} : std::move(*known));
		}
		play.Nodes = std::move(nodes);
		std::vector<GraphMachinePlay> machines;
		for (const GraphProgram::Machine& machine : program.Machines)
		{
			const auto known = std::ranges::find(play.Machines, machine.Node, &GraphMachinePlay::Node);
			machines.push_back(
				known == play.Machines.end() ? GraphMachinePlay{.Node = machine.Node} : std::move(*known));
			std::erase_if(machines.back().Stays, [&](const GraphStay& stay) { return IndexOfState(stay.State) < 0; });
		}
		play.Machines = std::move(machines);
		play.Program = program.Key;
	}
	for (size_t i = 0; i < program.Nodes.size(); i++)
	{
		const GraphProgram::Node& node = program.Nodes[i];
		if (node.Kind == GraphNodeKind::Parameter)
		{
			play.Nodes[i].Value = node.Parameter < 0 ? 0 : m_Values[static_cast<size_t>(node.Parameter)];
			play.Nodes[i].Vec3 = node.Parameter < 0 ? vec3(0) : m_Vectors[static_cast<size_t>(node.Parameter)];
			play.Nodes[i].Quat = node.Parameter < 0 ? quat(1, 0, 0, 0) : m_Turns[static_cast<size_t>(node.Parameter)];
		}
		else if (node.Kind == GraphNodeKind::Expression)
			play.Nodes[i].Value = node.Code ? node.Code->Run(m_Values) : 0;
	}
}

void GraphPlayer::Run(float speed, float seconds)
{
	m_Seconds = seconds;
	m_Scratch.assign(m_Play->Nodes.size(), {});
	for (size_t i = 0; i < m_Scratch.size(); i++)
		m_Scratch[i].Before = std::exchange(m_Play->Nodes[i].Weight, 0.0f);
	std::swap(m_ClipsBefore, m_Play->Clips);
	m_Play->Clips.clear();
	std::swap(m_AimsBefore, m_Play->Aims);
	m_Play->Aims.clear();
	constexpr GraphShare whole{-1, 1};
	RunGraph(0, {.Into = {&whole, 1}, .Rate = speed}, {});
}

void GraphPlayer::Begin(
	const GraphProgram& program, const Animator& animator, GraphPlay& play, const FindClip& findClip)
{
	play = {};
	// A crowd with different Starts does not play what comes at random alike.
	play.Chance = std::max((std::bit_cast<uint32_t>(animator.Start) * 2654435761u) ^ 0x9e3779b9u, 1u); // 0 stays 0.
	play.HasBegun = true;
	Take(program, animator, play, findClip);
	m_Teller = nullptr;
	m_MayChange = false;
	Run(1, animator.Start);
}

void GraphPlayer::Advance(
	const GraphProgram& program, Animator& animator, float seconds, uint64_t step, const FindClip& findClip)
{
	GraphPlay& play = animator.InGraph;
	if (!play.HasBegun)
		Begin(program, animator, play, findClip);
	Take(program, animator, play, findClip);
	m_Teller = &animator;
	m_Step = step;
	m_MayChange = true;
	Run(animator.Speed, seconds);
	play.Asked = 0;
	for (const GraphParameter& each : program.Source->Parameters)
		if (each.Kind == ParameterKind::Trigger)
			for (AnimatorParameter& set : animator.Parameters)
				if (IsSameName(set.Name, each.Name))
					set.Value = 0;
}

} // namespace Engine
