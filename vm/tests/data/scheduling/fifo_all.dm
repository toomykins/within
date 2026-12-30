// All cases started together inside a tick, after the boot phase.
#include "fifo_cases.dm"
/world/New()
	..()
	spawn(z) main()
/proc/main()
	sleep(3)
	L("all start")
	cases()
	L("all end")
	sleep(30)
	del(world)
