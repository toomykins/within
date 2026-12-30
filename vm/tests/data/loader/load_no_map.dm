// No map in the file: the world starts empty, and grows by hand.
/turf/base
/area/base
/obj/o
/world
	turf = /turf/base
	area = /area/base
/world/New()
	..()
	world.log << "[maxx]x[maxy]x[maxz] [locate(1, 1, 1) ? "a turf" : "nothing"]"
	maxx = 2
	maxy = 2
	maxz = 1
	var/n = 0
	for(var/turf/t in world) n++
	var/turf/t = locate(2, 2, 1)
	world.log << "[maxx]x[maxy]x[maxz] [n] [t ? t.type : "none"] [t && t.loc ? t.loc.type : "none"]"
	var/obj/o = new(t)
	world.log << "[o.x],[o.y],[o.z]"
