#include "../../../../CvGameCoreDLL_Expansion2/SPWarExit.h"
#include <cassert>

int main()
{
	using SPWarExit::Seek;
	assert(!Seek(5, 4, 5, false, false, false));
	assert(!Seek(30, 1, 30, false, false, false));
	assert(!Seek(30, 4, 30, true, true, true));
	assert(!Seek(30, 4, 0, false, false, false));
	assert(!Seek(6, 4, 2, false, false, false));
	assert(Seek(6, 4, 3, false, false, false));
	assert(!Seek(6, 3, 3, false, false, false));
	assert(Seek(6, 3, 4, false, false, false));
	assert(!Seek(6, 2, 5, false, false, false));
	assert(Seek(6, 2, 6, false, false, false));
	assert(!Seek(12, 2, 8, false, true, false));
	assert(!Seek(12, 2, 8, false, false, true));
	assert(!Seek(12, 2, 11, false, true, true));
	assert(Seek(12, 2, 12, false, true, true));
	return 0;
}
