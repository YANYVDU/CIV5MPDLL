#pragma once

// Count distinct land units within two tiles. A hybrid can fill either
// vacancy, but it cannot be its own supporting battery.
struct SPAssaultGroup
{
	enum Role { COMPLETE, CAPTURER, BATTERY, ESCORT };
	int line, ranged, hybrid, adjacent;

	void Add(bool capture, bool fire, int distance)
	{
		if(distance > 2)
			return;
		if(capture && distance == 1)
			++adjacent;
		if(capture && fire)
			++hybrid;
		else if(capture)
			++line;
		else if(fire)
			++ranged;
	}

	bool Supported() const
	{
		return line + hybrid > 0 && ranged + hybrid > 0 && line + ranged + hybrid > 1;
	}

	Role Need(bool approach, bool breached) const
	{
		if(!line && !hybrid)
			return CAPTURER;
		if(!breached && !Supported())
			return BATTERY;
		if(approach && !adjacent)
			return CAPTURER;
		if(line + hybrid < 2)
			return ESCORT;
		return COMPLETE;
	}

	// Moving into contact and authorizing melee are separate decisions.
	// A credible volley opens another opportunity next turn. A token
	// bombardment with no follow-up belongs to ordinary field tactics.
	static bool Press(int hp, int expected, int shots, bool finisher, bool advanced)
	{
		if(finisher && expected >= hp)
			return true;
		return hp > 1 && shots > 0 && (advanced || 4 * shots >= hp);
	}
};
