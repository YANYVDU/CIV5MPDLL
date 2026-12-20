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
}
