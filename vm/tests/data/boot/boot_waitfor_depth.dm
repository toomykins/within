var/turf/ta
var/turf/tb
var/limit = 230
/mob/m
	var/n = 0
	proc/hop(turf/from)
		set waitfor = 0
		sleep(0.1)
		n++
		if(n >= limit)
			world.log << "done n=[n]"
			return
		if(from == ta)
			Move(tb)
		else
			Move(ta)
/turf/Entered(atom/movable/A, atom/OldLoc)
	var/mob/m/M = A
	if(istype(M))
		M.hop(src)
/world/New()
	world.maxx = 3
	world.maxy = 3
	world.maxz = 1
	ta = locate(1,1,1)
	tb = locate(2,1,1)
	var/mob/m/M = new(ta)
	M.Move(tb)
	sleep(limit + 10)
	world.log << "end n=[M.n]"
	del(src)
