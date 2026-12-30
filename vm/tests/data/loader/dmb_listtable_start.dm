/proc/pad0()
	return 0
/proc/cd(d)
	try
		var/x = 1 / d
		world.log << "ok [x]"
	catch(var/exception/e)
		world.log << "ERRxxxxxx [e.name]"

/world/New()
	cd(0)
	del(world)
