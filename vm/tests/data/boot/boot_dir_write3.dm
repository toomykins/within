var/g = 2
var/gn
var/gs = "x"
/proc/seti(atom/A, v, lbl)
	A.dir = v
	world.log << "[lbl] -> [A.dir]"
/world/New()
	world.maxx = 1
	world.maxy = 1
	world.maxz = 1
	var/image/I = image(null)
	var/lst = list(-1, 300, 2.7, -0.5, 1000000, 0.5)
	for(var/v in lst)
		var/x = v * g / 2
		seti(I, x, "img [x]")
	seti(I, gs, "img str")
	var/area/A = new()
	world.log << "area default [A.dir]"
	seti(A, g + 2, "area4")
	seti(A, g - 2, "area0")
	seti(A, gn, "areanull")
	seti(A, g + 3, "area5")
	seti(A, g - 4, "area-2")
	seti(A, g + 300, "area302")
	var/turf/T = locate(1,1,1)
	world.log << "turf [T] dir [T.dir]"
	seti(T, g - 2, "turf0")
	seti(T, gn, "turfnull")
	seti(T, g + 2, "turf4")
	seti(T, g - 2, "turf0b")
	seti(T, g * 300, "turf600")
	var/mob/M = new()
	seti(M, g + 300, "mob302")
	del(src)
