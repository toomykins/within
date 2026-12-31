// An area in the list of view() and range() comes at the first of its turfs that is listed, and with none it is absent.
world
	maxx = 9
	maxy = 9
	maxz = 1
/area
	luminosity = 1
	name = "one"
/area/two
	name = "two"
/area/three
	name = "three"
/turf/wall
	opacity = 1
var/seed = 1
/proc/R(n)
	seed = (seed * 137 + 1021) % 65521
	return seed % n
/proc/nm(v)
	if(isturf(v)) return "[v:x][v:y]"
	return v:name
/proc/out(w, list/L)
	var/s = ""
	for(var/v in L) s += " [nm(v)]"
	world.log << "[w] [L.len]:[s]"
/proc/looks(how, C, D)
	out("[how] view", view(D, C))
	out("[how] oview", oview(D, C))
	out("[how] range", range(D, C))
	out("[how] orange", orange(D, C))
	var/list/L = list()
	for(var/area/A in view(D, C)) L += A
	for(var/area/A in orange(D, C)) L += A
	for(var/A as area|mob in range(D, C)) L += A
	out("[how] loops", L)
/world/New()
	..()
	new /area/two
	new /area/three
	var/area/one = locate(/area)
	for(var/n in 1 to 40)
		seed = n * 97 + 5
		for(var/atom/movable/M in world) del M
		for(var/turf/T in world)
			if(R(6)) new /turf(T)
			else new /turf/wall(T)
		for(var/turf/T in world)
			var/area/A = list(one, locate(/area/two), locate(/area/three))[1 + R(3)]
			A.contents += T
			T.invisibility = R(3) ? 0 : list(1, 10, 100, 101)[1 + R(4)]
		var/turf/at = locate(2 + R(7), 2 + R(7), 1)
		var/mob/M = new(at)
		M.name = "m"
		M.see_invisible = list(0, 5, 50, 100, 101)[1 + R(5)]
		if(!R(4)) M.sight = SEE_TURFS
		var/obj/O = new(locate(2 + R(7), 2 + R(7), 1))
		O.name = "o"
		looks("[n] mob [M.see_invisible]", M, R(4))
		looks("[n] obj", O, R(4))
		looks("[n] turf", at, R(3))
	world.log << "end"
	shutdown()
