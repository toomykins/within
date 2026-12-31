// What shows a turf that goes, and what it shows, tile by tile.
world
	maxx = 4
	maxy = 3
	maxz = 1
var/obj/V
var/obj/W
/proc/vis()
	. = "V"
	for(var/turf/T in V.vis_contents) . += " [T.x],[T.y]"
	. += " W"
	for(var/turf/T in W.vis_contents) . += " [T.x],[T.y]"
	var/turf/T = locate(4,1,1)
	. += " locs [length(T.vis_locs)]"
turf/Del()
	world.log << "T [x],[y] [vis()]"
	..()
	world.log << "T after [vis()]"
obj/o/Del()
	world.log << "o [vis()]"
	..()
/world/New()
	..()
	V = new(locate(1,1,1))
	W = new /obj/o(locate(4,2,1))
	for(var/y in 1 to 3)
		V.vis_contents += locate(4,y,1)
		W.vis_contents += locate(4,y,1)
	new /obj/o(locate(4,1,1))
	new /obj/o(locate(4,3,1))
	var/obj/keep = W
	world.maxx = 3
	world.log << "V [V.vis_contents.len] [keep ? "keep" : "null"]"
	world.log << "end"
	shutdown()
