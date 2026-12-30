/proc/zz_g(name, val)
	world.log << "[name] [val]"
/proc/pc()
	zz_g("c", global.(1))
/proc/pd()
	zz_g("d", global.(5 - 4))
/world/New()
	..()
	spawn(0) pc()
	spawn(1) pd()
	spawn(5) world.log << "done"
