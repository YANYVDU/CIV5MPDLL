#include "../../../../CvGameCoreDLL_Expansion2/SPRegroup.h"
#include <cassert>

int main()
{
	using namespace SPRegroup;
	SPReplacementBudget army;
	army.Reset();
	army.fronts = 2;
	army.land = 36;
	army.line = 7;
	army.target = 42;
	army.cities = 9;
	SPWarLosses::Totals front = { 12, 6, 3, 0 };
	SPReplacementBudget::WarDemand war = { 19, 3, true };
	for(int i = 0; i < 14; ++i)
		army.Credit(13, false);
	int gap = army.Gap(war, 13);
	assert(gap == 5);
	assert(Assess(front, 3, 2, army, gap, 13) == THIN_LINE);
	assert(Paused(THIN_LINE) && Paused(OVER_BUDGET));
	assert(!Paused(Assess(front, 3, 0, army, gap, 13))); // Consolidated gain
	assert(!Paused(Assess(front, 3, 6, army, gap, 1)));  // Fresh declaration
	SPWarLosses::Totals quiet = { 1, 0, 1, 0 };
	assert(!Paused(Assess(quiet, 3, 6, army, gap, 13))); // Other front
	quiet.losses = 20;
	assert(!Paused(Assess(quiet, 3, 6, army, gap, 13))); // Single event
	quiet = front;
	quiet.latest = 2;
	assert(Assess(quiet, 3, 6, army, gap, 13) == RECOVERED);
	quiet.latest = 0;
	quiet.kills = 16;
	assert(Assess(quiet, 3, 6, army, gap, 13) == RECOVERED);
	assert(Assess(front, 3, 2, army, 2, 13) == RECOVERED);
	assert(Assess(front, 3, 3, army, 2, 13) == THIN_LINE);
	for(int i = 0; i < 5; ++i)
		army.Credit(13, true);
	assert(Assess(front, 3, 3, army, army.Gap(war, 13), 13) == RECOVERED);
	army.line = 20;
	army.land = 60;
	assert(Assess(front, 3, 3, army, gap, 13) == RECOVERED);
	assert(Assess(front, 3, 3, army, 15, 13) == OVER_BUDGET);
	int held = 0;
	for(int turn = 2; turn < 80; ++turn)
	{
		Reason reason = Assess(front, 3, 30, army, 15, turn);
		if(Paused(reason))
			++held;
		else
		{
			assert(reason == REVIEW);
			held = 0;
		}
		assert(held <= 3);
	}
}
