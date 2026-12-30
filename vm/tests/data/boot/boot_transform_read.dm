/mob/m
/obj/o
/turf/t
/image/im
/world/New()
	var/mob/m/M = new()
	var/obj/o/O = new()
	var/matrix/a = M.transform
	world.log << "mob: [isnull(a)] [istype(a, /matrix)]"
	var/matrix/b = O.transform
	world.log << "obj: [isnull(b)] [istype(b, /matrix)]"
	var/image/I = new /image()
	var/matrix/c = I.transform
	world.log << "image: [isnull(c)] [istype(c, /matrix)]"
	var/matrix/d = M.transform
	world.log << "same: [a == d] [a == b]"
	M.transform.Turn(90)
	world.log << "mut: [M.transform.b] [O.transform.b] [a.b]"
	var/matrix/e = M.transform
	e.Turn(90)
	world.log << "mut2: [M.transform.b] [O.transform.b] [a.b]"
	del(src)
