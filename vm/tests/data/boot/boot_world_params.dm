var/gs = "k"
/world/proc/show()
	world.log << "bare [islist(params)] [params.len] [params[gs]]"
/world/New()
	world.log << "islist [islist(world.params)] len [world.params.len] [world.params[gs]]"
	show()
	world.params[gs] = "v"
	show()
	del(src)
