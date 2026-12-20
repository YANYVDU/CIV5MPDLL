#pragma once

namespace SPWarExit
{
	// More expensive fronts need less evidence. A promising offensive gets extra time,
	// but cannot justify a campaign indefinitely in the absence of a retained gain.
	inline bool Seek(int turns, int pressure, int stalled, bool nearlyWon, bool offensive, bool promising)
	{
		if(turns < 6 || pressure < 2 || nearlyWon)
			return false;
		const int minimum = pressure >= 4 ? 3 : (pressure == 3 ? 4 : 6);
		return stalled >= minimum + (offensive ? 3 : 0) + (promising ? 3 : 0);
	}

	// Both sides must have independently chosen peace. A favorable projection
	// may keep the victor asking for cities despite material losses on a stalled
	// front. Wait longer for an offensive to produce a gain before conceding.
	inline bool DropClaims(int turns, int losses, int pressure, bool attacking)
	{
		if(turns < (attacking ? 14 : 10) || losses < 2)
			return false;
		return pressure >= 2 || losses >= (attacking ? 5 : 3) || (turns >= 24 && pressure > 0);
	}

	// A side which already accepts the status quo need not pay again.
	// A claimant must separately consent to waiving its demand.
	inline bool BothAccept(bool weDemand, bool weConcede, bool theyDemand, bool theyConcede)
	{
		return (!weDemand || weConcede) && (!theyDemand || theyConcede);
	}
}
