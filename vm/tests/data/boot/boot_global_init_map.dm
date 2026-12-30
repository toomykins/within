/turf/space/New()
	..()
	world.log << "turf New [x],[y]"
/area/zone/New()
	..()
	world.log << "area New"
/obj/thing/New()
	..()
	world.log << "obj New [x],[y]"
var/gi = ginit()
/proc/ginit()
	world.log << "ginit: maxx=[world.maxx] turfs=[world.contents.len] obj=[locate(/obj/thing) ? "found" : "none"] sp=[locate(/turf/space) ? "found" : "none"] at(1,1)=[locate(1,1,1)]"
	return 1
/world/New()
	..()
	world.log << "world New"
