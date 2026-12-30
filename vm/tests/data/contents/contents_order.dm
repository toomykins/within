/obj/a
/obj/b
/mob/a
/mob/b
/obj/c
	New()
		..()
		new /mob/b(loc)
/turf/s/New()
	..()
	if(x == 1 && y == 1) world.log << "turf New sees [contents.len]"
/area/q
/proc/show(what, list/l)
	var/s = ""
	for(var/atom/x in l) s += "[x.type]([x.x],[x.y]) "
	world.log << "[what]: [s]"
/world/New()
	..()
	for(var/turf/t in world)
		if(t.contents.len) show("turf [t.x],[t.y]", t.contents)
	for(var/area/r in world) show("area [r.type]", r.contents)
	show("world", world.contents)
	show("oview", range(3, locate(2,1,1)))
	var/turf/t = locate(1,1,1)
	new /obj/a(t)
	show("after new obj", t.contents)
	new /mob/a(t)
	show("after new mob", t.contents)
	new /obj/b(t)
	show("after new obj", t.contents)
	var/s = ""
	for(var/atom/movable/m in t) s += "[m.type] "
	world.log << "for in: [s]"
	shutdown()
