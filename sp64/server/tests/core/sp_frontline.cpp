// Standalone tests for the integer policy compiled into CvTacticalAI.
#include <cassert>
#include "../../../../CvGameCoreDLL_Expansion2/SPFrontline.h"

int main()
{
	assert(!SPFrontline::Recent(101, -1));
	assert(!SPFrontline::Recent(101, 102));
	assert(SPFrontline::Recent(101, 101));
	assert(SPFrontline::Recent(101, 99));
	assert(!SPFrontline::Recent(101, 98));

	SPFrontline front = {};
	assert(front.Priority(false, false, 99, 20) == 0);
	assert(front.Priority(true, true, 0, 20) > 0);
	front.fire = 3;
	front.damage = 200;
	assert(!front.Exposed(100, true)); // Bombardment alone cannot retake a city.
	front.approaching = 1;
	assert(front.Exposed(100, false));
	assert(!front.WaitForSupport(true)); // No adjacent occupier.
	front.fire = 0;
	front.damage = 40;
	assert(front.Priority(false, true, 0, 20) == 0);
	assert(front.Priority(false, true, 25, 20) > 0);
	assert(front.Priority(false, false, 0, 20) > 0);

	front.adjacent = 1;
	assert(front.Priority(false, true, 0, 24) == 0);
	assert(front.Priority(false, true, 0, 25) > 0);
	assert(front.Priority(false, false, 0, 14) == 0);
	assert(front.Priority(false, false, 0, 15) > 0);
	assert(!front.Exposed(100, false));
	assert(front.Exposed(100, true));
	assert(front.WaitForSupport(true));
	assert(!front.WaitForSupport(false));
	front.cover = 1;
	assert(!front.WaitForSupport(true));
	front.damage = 99;
	assert(!front.Exposed(100, false));
	front.damage = 100;
	assert(front.Exposed(100, false));
	front.damage = 50;
	front.cover = 0;
	assert(front.Exposed(100, false));
	assert(!front.Exposed(101, false));

	// Cover can make a new volley worthwhile, but cannot substitute for
	// damage this turn or protect a city facing lethal counterfire.
	assert(front.NeedsRally(false));
	assert(front.NeedsRally(true));
	assert(!front.CanResume(10, 10, 100));
	front.cover = 1;
	assert(!front.NeedsRally(true));
	assert(front.NeedsRally(false));
	assert(!front.CanResume(10, 9, 100));
	assert(front.CanResume(10, 10, 100));
	front.damage = 100;
	assert(!front.CanResume(1, 90, 100));
	assert(front.StageOutside(50));
	assert(!front.StageOutside(51));
	front.adjacent = front.approaching = 0;
	front.fire = 3;
	assert(front.CanResume(1, 1, 100));
	assert(!front.StageOutside(50));
	assert(!front.CanResume(0, 1, 100));
	front.adjacent = 1;
	front.damage = 50;
	assert(!front.CanResume(15, 15, 100));
	front.damage = 49;
	assert(front.CanResume(15, 15, 100));

	for(int a = 0; a <= 6; ++a)
	for(int b = 0; b <= 6; ++b)
	for(int f = 0; f <= 6; ++f)
	for(int c = 0; c <= 6; ++c)
	for(int d = 0; d <= 200; d += 10)
	{
		SPFrontline p = {a,b,f,c,d};
		assert(!p.WaitForSupport(false));
		assert(!p.WaitForSupport(true) || p.Exposed(100, true));
		assert(!p.Exposed(100, false) || p.Exposed(100, true));
		assert(!p.Exposed(150, false) || p.Exposed(100, false));
		assert(p.Priority(true, false, 50, d) >= p.Priority(false, true, 50, d));
		SPFrontline guarded = {a,b,f,c+1,d};
		assert(!guarded.WaitForSupport(true) || p.WaitForSupport(true));
		assert(!guarded.Exposed(100, false) || p.Exposed(100, false));
		assert(p.NeedsRally(false));
		assert(!guarded.NeedsRally(true) || p.NeedsRally(true));
		assert(!p.CanResume(20, 19, 100));
		assert(!p.CanResume(20, 20, 100) || guarded.CanResume(20, 20, 100));
		assert(!p.CanResume(20, 20, 100) || p.CanResume(20, 21, 100));
		assert(!p.CanResume(20, 20, 100) || p.CanResume(20, 20, 150));
		assert(!(a + b && d >= 100) || !p.CanResume(20, 1000, 100));
	}
}
