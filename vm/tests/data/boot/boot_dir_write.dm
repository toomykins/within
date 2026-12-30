var/g = 2
var/gn
var/gs = "x"
/proc/setd(atom/movable/A, v, lbl)
	A.dir = v
	world.log << "[lbl] -> [A.dir]"
/world/New()
	var/obj/O = new()
	setd(O, g + 2, "4")
	setd(O, g - 2, "0")
	setd(O, gn, "null")
	setd(O, g + 1, "3")
	setd(O, g - 3, "-1")
	setd(O, g * 8, "16")
	setd(O, g * 50, "100")
	setd(O, g + 0.5, "2.5")
	setd(O, gs, "str")
	setd(O, g + 12, "14")
	setd(O, g + 13, "15")
	setd(O, g + 14, "16b")
	setd(O, g + 3, "5")
	setd(O, g + 4, "6")
	setd(O, g + 7, "9")
	setd(O, g + 8, "10")
	var/turf/T = locate(1,1,1)
	var/mob/M = new()
	setd(M, gn, "mnull")
	setd(M, g - 2, "m0")
	setd(M, g + 6, "m8")
	O.dir = 4
	O.dir = gn
	world.log << "after O.dir = null: [O.dir]"
	O.dir += 0
	world.log << "after += 0: [O.dir]"
	O.dir = g + 1
	O.dir |= 4
	world.log << "|= : [O.dir]"
	O.dir = 2
	O.dir -= 1
	world.log << "-= : [O.dir]"
	O.dir = 2
	O.dir -= 2
	world.log << "-= 2: [O.dir]"
	del(src)
