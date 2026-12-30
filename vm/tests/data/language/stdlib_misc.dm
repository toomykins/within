var/g = 7
/mob
	var/list/stuff
/world/New()
	..()
	var/savefile/F = new /savefile("x.sav")
	F["a"] << g
	F["b"] << "hi"
	var/x
	var/y
	F["a"] >> x
	F["b"] >> y
	world.log << "S [x] [y] [istype(F, /savefile)]"
	var/list/L = list(1, 2, 3)
	var/list/M = L.Copy()
	var/m = new /matrix()
	m:Scale(g, 2)
	world.log << "M [m:a] [m:e]"
	var/obj/o = new /obj
	var/list/lo = bounds(o, 0)
	del(src)
