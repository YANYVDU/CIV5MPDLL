#include "../../../../CvGameCoreDLL_Expansion2/SPAssaultGroup.h"
#include <cassert>

int main()
{
	typedef SPAssaultGroup Group;
	Group g = {};
	g.Add(true, true, 3);
	assert(g.Need(false, false) == Group::CAPTURER);
	g.Add(true, true, 2);
	assert(!g.Supported() && g.Need(false, false) == Group::BATTERY);
	g.Add(false, true, 2);
	assert(g.Supported() && g.Need(true, false) == Group::CAPTURER);
	assert(g.Need(false, false) == Group::ESCORT);
	g.Add(true, false, 1);
	assert(g.Need(true, false) == Group::COMPLETE);
	Group breach = {};
	breach.Add(true, false, 2);
	assert(breach.Need(true, true) == Group::CAPTURER);
	assert(Group::Press(1, 1, 0, true, false));
	assert(!Group::Press(1, 20, 20, false, true));
	assert(!Group::Press(60, 55, 0, true, true));
	assert(!Group::Press(60, 12, 12, false, false));
	assert(Group::Press(60, 12, 12, false, true));
	assert(Group::Press(60, 15, 15, false, false));
	return 0;
}
