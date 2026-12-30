// More things on the map than a 16-bit count can hold, and gaps of more cells than one step can cross.
var/list/found = list()
/turf/t
/area/a
/obj/o/New()
	..()
	found["[type] row [y]"]++
/obj/o/one
	name = "one"
/obj/o/far
	name = "far"
	New()
		..()
		world.log << "far at [x],[y],[z] [name]"
/world/New()
	..()
	var/n = 0
	for(var/obj/o/o in world) n++
	world.log << "[maxx]x[maxy]x[maxz], [n] things"
	for(var/k in found) world.log << "[k]: [found[k]]"
