// All cases started from /world/New, before it returns.
#include "fifo_cases.dm"
/world/New()
	..()
	L("boot start")
	cases()
	L("boot end")
	spawn(30) del(world)
