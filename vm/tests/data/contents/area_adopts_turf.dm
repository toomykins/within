/area
	New(l)
		if(started) world.log << "[type] New [contents.len] [name]"
/area/two
/area/three
/area/four
/area/five
var/started
/proc/cnt(w)
	var/s = ""
	for(var/area/A in world)
		s += "[A.type]:[A.name]:[A.contents.len] "
	world.log << "[w] [s]"
/proc/go()
	started = 1
	cnt("start")
	new /area/two(locate(1,1,1))
	cnt("two")
	new /area/three(locate(1,1,1))
	cnt("three")
	var/area/A = new /area/four
	A.name = "renamed"
	new /area/four(locate(1,1,1))
	cnt("four")
	new /area/four{name = "mod"}(locate(2,1,1))
	cnt("four mod")
	new /area/four{name = "mod"}(locate(1,1,1))
	cnt("four mod2")
	new /area/five{name = "mod"}(locate(2,1,1))
	new /area/five(locate(3,1,1))
	new /area/five
	cnt("five")
	world.log << "done"
/world/New()
	..()
	go()
	shutdown()
