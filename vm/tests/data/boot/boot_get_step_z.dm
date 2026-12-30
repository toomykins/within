// get_step(Ref, UP) and get_step(Ref, DOWN) move along z; off the top or bottom they return null.
var/gup = 16
var/gdown = 32
/proc/at(turf/t)
	return t ? "[t.x],[t.y],[t.z]" : "null"
/world/New()
	..()
	world.maxz = 3
	var/turf/mid = locate(2, 2, 2)
	world.log << "up [at(get_step(mid, gup))]"
	world.log << "down [at(get_step(mid, gdown))]"
	world.log << "upN [at(get_step(mid, gup | NORTH))]"
	world.log << "top [at(get_step(locate(1, 1, 3), gup))]"
	world.log << "bottom [at(get_step(locate(1, 1, 1), gdown))]"
	world.log << "plain [at(get_step(mid, NORTH))]"
