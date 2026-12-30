var/g = 2
var/gn
var/gs = "x"
/proc/setd(atom/A, v, lbl)
	A.dir = v
	world.log << "[lbl] -> [A.dir]"
/proc/reset(atom/A)
	A.dir = 1
/world/New()
	var/obj/O = new()
	var/lst = list(0.5, 255, 256, 257, 65535, 65536, 1000000, 16777216, 1e10, -0.5, -4, 0.99, 1.99, 33, 32)
	for(var/v in lst)
		reset(O)
		var/x = v * g / 2
		setd(O, x, "[x]")
	reset(O)
	setd(O, new /obj(), "obj")
	reset(O)
	setd(O, list(1), "list")
	var/image/I = image(null)
	world.log << "image dir [I.dir]"
	I.dir = g - 2
	world.log << "image 0 -> [I.dir]"
	I.dir = gn
	world.log << "image null -> [I.dir]"
	I.dir = g + 2
	world.log << "image 4 -> [I.dir]"
	var/turf/T = locate(1,1,1)
	world.log << "turf [T]"
	var/area/A = new()
	setd(A, g + 2, "area4")
	setd(A, g - 2, "area0")
	var/mutable_appearance/MA = new()
	MA.dir = g - 2
	world.log << "ma 0 -> [MA.dir]"
	MA.dir = gn
	world.log << "ma null -> [MA.dir]"
	del(src)
