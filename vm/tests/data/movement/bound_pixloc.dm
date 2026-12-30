// bound_pixloc(Atom, Dir) and the pixloc var: a point of the atom's bounding box, 1-based pixels, in tiles of
// world.icon_size. pixel_x/y do not move the box; step_x/y and bound_x/y do.
/turf/tplain { }
/area/ar1 { }
/mob/m1
/obj/o1
/obj/big
	bound_width = 64
	bound_height = 64
/obj/off
	pixel_x = 5
	pixel_y = -3
	bound_x = 4
	bound_y = 2
	bound_width = 20
	bound_height = 10
/obj/stepped
	step_x = 7
	step_y = 9

var/global/gd = 0
var/global/ga = null

/obj/odd
	bound_width = 21
	bound_height = 15
	bound_x = 1
/obj/neg
	bound_x = -40
	bound_y = -3
/proc/pl(pixloc/P)
	if(isnull(P)) return "null"
	var/turf/T = P.loc
	return "[P.x],[P.y],[P.z] [P.type] loc=[T ? "[T.x],[T.y]" : "null"]"

/world/New()
	var/mob/m1/A = new(locate(3, 4, 1))
	var/obj/big/Bg = new(locate(2, 2, 1))
	var/obj/off/Of = new(locate(5, 6, 1))
	var/obj/stepped/St = new(locate(7, 7, 1))
	var/obj/o1/Tl = new(locate(3, 4, 1))
	for(var/d in list(0, 1, 2, 4, 5, 6, 8, 9, 10, 3, 7, 16, 32))
		gd = d
		world.log << "A dir [d] [pl(bound_pixloc(A, gd))]"
	for(var/d in list(1, 2, 4, 8, 6, 10))
		gd = d
		world.log << "big dir [d] [pl(bound_pixloc(Bg, gd))]"
		world.log << "off dir [d] [pl(bound_pixloc(Of, gd))]"
		world.log << "step dir [d] [pl(bound_pixloc(St, gd))]"
	ga = locate(4, 5, 1)
	gd = 5
	world.log << "turf [pl(bound_pixloc(ga, gd))]"
	ga = null
	world.log << "null [pl(bound_pixloc(ga, gd))]"
	ga = 5
	world.log << "num [pl(bound_pixloc(ga, gd))]"
	ga = Tl
	gd = null
	world.log << "nulldir [pl(bound_pixloc(ga, gd))]"
	gd = "x"
	world.log << "strdir [pl(bound_pixloc(ga, gd))]"
	gd = 1
	var/pixloc/P = bound_pixloc(A, gd)
	world.log << "istype [istype(P, /pixloc)] [P.x] [P.y]"
	world.log << "loc [P.loc]"
	world.log << "pixloc var [pl(A.pixloc)] [pl(Of.pixloc)]"
	A.pixel_x = 12
	A.pixel_w = 3
	gd = 8
	world.log << "A pixel_x 12 w 3 [pl(bound_pixloc(A, gd))]"
	var/obj/o1/Held = new(A)
	world.log << "contained [pl(bound_pixloc(Held, gd))]"
	var/obj/odd/Od = new(locate(4, 4, 1))
	var/obj/neg/Ng = new(locate(4, 4, 1))
	for(var/d in list(0, 1, 2, 4, 8, 12, 15, 5, 10))
		gd = d
		world.log << "odd dir [d] [pl(bound_pixloc(Od, gd))]"
		world.log << "neg dir [d] [pl(bound_pixloc(Ng, gd))]"
	var/pixloc/Q = bound_pixloc(A, 0)
	Q.x = 5
	world.log << "set [Q.x]"
	del(src)
