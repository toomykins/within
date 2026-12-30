/obj/a
	transform = matrix(2, 0, 5, 0, 3, 7)
	New()
		world.log << "New [type] [mt(transform)]"
		..()
/obj/a/b
/obj/a/c
	transform = matrix(1, 1, 0, 0, 1, 0)
/obj/a/d
	transform = null
/obj/a/e
	transform = matrix()
/obj/a/f
	alpha = 5
/turf/t
	transform = matrix(1, 0, 3, 0, 1, 4)
/area/q
	transform = matrix(1, 0, 3, 0, 1, 9)
/mob/m
	transform = matrix(1, 0, 3, 0, 1, 8)
/image/i
	transform = matrix(1, 0, 3, 0, 1, 8)
/mutable_appearance/m
	transform = matrix(1, 0, 3, 0, 1, 6)
/obj/g
	var/matrix/own = matrix(1,2,3,4,5,6)
	New()
		..()
		world.log << "own [mt(own)] [mt(transform)]"
/proc/mt(matrix/M)
	if(isnull(M)) return "null"
	if(!istype(M)) return "? [M]"
	return "[M.a],[M.b],[M.c],[M.d],[M.e],[M.f]"
/proc/w(what, x)
	world.log << "[what]: [mt(x)]"
/world/New()
	..()
	for(var/T in list(/obj/a, /obj/a/b, /obj/a/c, /obj/a/d, /obj/a/e, /obj/a/f, /turf/t, /area/q, /mob/m, /image/i, /mutable_appearance/m, /obj/g))
		var/atom/x = ispath(T, /turf) ? new T(locate(1,1,1)) : new T()
		w("[T] inst", x.transform)
		w("[T] initial", initial(x.transform))
		w("[T] init vars", initial(x.vars["transform"]))
		var/atom/ty = T
		w("[T] type initial", initial(ty.transform))
		x.transform = null
		w("[T] nulled", x.transform)
		x.transform = initial(x.transform)
		w("[T] back", x.transform)
		var/mutable_appearance/ma = new(x)
		w("[T] ma", ma.transform)
		w("[T] look", x.appearance:transform)
	var/obj/a/p = locate(/obj/a) in locate(2,1,1)
	w("map", p.transform)
	p = locate(/obj/a/b) in locate(2,1,1)
	w("map edited", p.transform)
	var/turf/t = locate(3,1,1)
	w("map turf", t.transform)
	w("map turf edited", locate(4,1,1):transform)
	var/area/r = t.loc
	w("map area", r.transform)
	var/obj/o = new
	o.appearance = /obj/a
	w("appearance type", o.transform)
	o = new
	o.overlays += /obj/a
	w("overlay type", o.overlays[1]:transform)
	var/image/I = image(/obj/a)
	w("image", I.transform)
	o = new /obj/a{pixel_x = 4}
	w("mod", o.transform)
	o = new /obj{transform = matrix(1,2,3,4,5,6)}
	w("mod own", o.transform)
	var/obj/a/s1 = new
	var/obj/a/s2 = new
	s1.transform.Scale(2)
	w("shared", s2.transform)
	w("self", s1.transform)
	var/matrix/M = s1.transform
	M.a = 99
	w("copy", s1.transform)
	world.log << "eq [s1.transform == s1.transform] saved [issaved(s1.transform)]"
	s1.transform *= 2
	w("mul", s1.transform)
	animate(s2, transform = matrix(), time = 5)
	w("anim", s2.transform)
	shutdown()
