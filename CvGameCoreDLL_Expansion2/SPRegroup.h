#pragma once

#include "SPWarLosses.h"
#include "SPReplacementBudget.h"

// A strategic pause only applies to the front that is consuming reserves.
// All inputs are in the existing save: no tactical call can extend the clock.
namespace SPRegroup
{
	enum Reason { NONE, THIN_LINE, OVER_BUDGET, RECOVERED, REVIEW };

	inline bool Paused(Reason reason)
	{
		return reason == THIN_LINE || reason == OVER_BUDGET;
	}

	inline Reason Assess(const SPWarLosses::Totals& front, int pressure, int stalled,
		const SPReplacementBudget& army, int gap, int warTurns)
	{
		// A new war, one bad volley, a productive advance, or a quiet front
		// must not inherit another enemy's replacement shortfall.
		if(army.fronts <= 0 || army.cities <= 0 || warTurns < 2 ||
			front.losses < 5 || front.losingTurns < 2 || stalled < 2)
			return NONE;
		if(gap <= 0 || front.latest >= 2 || pressure < 2 || front.kills * 3 >= front.losses * 4)
			return RECOVERED;

		const bool thin = army.land < army.target || army.line < army.cities || army.line * 4 < army.land;
		// A partial refill need not restart a depleted front. Enter on a
		// substantial deficit, tolerate a smaller one after prolonged losses.
		const int minimum = thin && stalled >= 3 ? 2 : 3;
		if(gap < minimum || (!thin && (front.losses <= front.kills ||
			(gap * 5 < army.land && front.losses * 3 < army.land))))
			return RECOVERED;

		// Review for two turns per replacement window, even if fresh
		// casualties keep arriving. Normal attack and occupation checks
		// still apply. Counting from war entry keeps unrelated fronts apart.
		if(warTurns % SPReplacementBudget::WINDOW < 2)
			return REVIEW;
		return thin ? THIN_LINE : OVER_BUDGET;
	}
}
