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
	using SPWarExit::DropClaims;
	using SPWarExit::BothAccept;
	assert(!DropClaims(9, 20, 4, false));
	assert(!DropClaims(13, 10, 3, true));
	assert(!DropClaims(30, 1, 4, false));
	assert(!DropClaims(14, 4, 1, true));
	assert(DropClaims(14, 5, 0, true));
	assert(DropClaims(17, 2, 2, true));
	assert(DropClaims(10, 3, 0, false));
	assert(DropClaims(24, 2, 1, true));
	assert(!DropClaims(24, 2, 0, true));
	assert(BothAccept(false, false, true, true));
	assert(BothAccept(true, true, false, false));
	assert(!BothAccept(true, false, false, true));
	assert(!BothAccept(true, true, true, false));
	assert(BothAccept(true, true, true, true));
	return 0;
}
