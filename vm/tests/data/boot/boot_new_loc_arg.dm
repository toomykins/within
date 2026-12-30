// A placed movable's New() receives its loc as the first argument, as a runtime new() does. Turfs and areas
// receive nothing.
var/seen = 0
/area/zone/New()
	..()
	world.log << "area New args=[args.len]"
/turf/space/New()
	..()
	seen++
	if(seen == 1)
		world.log << "turf New args=[args.len]"
/obj/thing/New(l)
	..()
	world.log << "obj New args=[args.len] l=[l ? l:type : "null"] same=[l == loc]"
/obj/other/New()
	..()
	world.log << "other New args=[args.len]"
/world/New()
	..()
	world.log << "world New"
	new /obj/thing(locate(1, 1, 1))
	new /obj/thing()
