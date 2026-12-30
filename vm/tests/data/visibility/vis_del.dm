// Deleting an atom that others show in vis_contents, and replacing a turf that holds or is shown.
world
	maxx = 5
	maxy = 5
	maxz = 1

/obj/o
/turf/t2
/turf/t3
	vis_flags = VIS_INHERIT_ID

/proc/names(list/L)
	var/t = ""
	for(var/atom/A in L)
		t += "[A.name],"
	return "[L.len]:[t]"

/proc/raw(list/L)
	var/t = ""
	for(var/i in 1 to L.len)
		var/atom/A = L[i]
		t += "[isnull(A) ? "null" : A.name],"
	return "[L.len]:[t]"

/proc/vis(n)
	var/obj/o/A = new(locate(1, 1, 1))
	A.name = "A"
	var/obj/o/B = new(locate(2, 1, 1))
	B.name = "B"
	var/obj/o/X = new(locate(3, 1, 1))
	X.name = "X"
	var/obj/o/Y = new(locate(4, 1, 1))
	Y.name = "Y"
	var/mob/M = new(locate(5, 1, 1))
	M.name = "M"
	var/turf/T = locate(3, 3, 1)
	T.name = "T"
	var/turf/U = locate(4, 3, 1)
	U.name = "U"
	A.vis_contents += X
	A.vis_contents += Y
	A.vis_contents += X
	M.vis_contents += X
	T.vis_contents += X
	T.vis_contents += Y
	X.vis_contents += Y
	U.vis_contents += Y
	B.vis_contents += U
	B.vis_contents += T
	world.log << "before A [raw(A.vis_contents)] M [raw(M.vis_contents)] T [raw(T.vis_contents)]"
	world.log << "before Y [names(Y.vis_locs)] X [names(X.vis_locs)] U [names(U.vis_locs)]"
	var/list/al = A.vis_contents
	var/list/xl = X.vis_locs
	del(X)
	world.log << "del X: A [raw(A.vis_contents)] M [raw(M.vis_contents)] T [raw(T.vis_contents)]"
	world.log << "del X: Y [names(Y.vis_locs)] alias [raw(al)] xl [isnull(xl) ? "null" : xl.len]"
	del(Y)
	world.log << "del Y: A [raw(A.vis_contents)] T [raw(T.vis_contents)] U [raw(U.vis_contents)]"
	var/obj/o/Z = new(locate(1, 2, 1))
	Z.name = "Z"
	U.vis_contents += Z
	T.vis_contents += Z
	T.vis_contents += A
	world.log << "turf U locs [names(U.vis_locs)] T locs [names(T.vis_locs)]"
	var/turf/U2 = new /turf/t2(U)
	world.log << "new t2 over U: same [U2 == U] vis [raw(U2.vis_contents)] B [raw(B.vis_contents)]"
	world.log << "U2 locs [names(U2.vis_locs)]"
	var/turf/T2 = new /turf/t3(T)
	world.log << "new t3 over T: vis [raw(T2.vis_contents)] flags [T2.vis_flags] locs [names(T2.vis_locs)] B [raw(B.vis_contents)]"
	var/turf/T3 = new /turf/t2(T)
	world.log << "t3 -> t2: vis [raw(T3.vis_contents)] flags [T3.vis_flags] locs [names(T3.vis_locs)] B [raw(B.vis_contents)]"
	var/turf/V = locate(1, 5, 1)
	V.vis_flags = VIS_HIDE
	V.vis_contents += Z
	var/turf/V2 = new /turf/t2(V)
	world.log << "flags set on base turf, replaced: [V2.vis_flags]"
	var/turf/V3 = new /turf/t3(V)
	world.log << "to t3 [V3.vis_flags] vis [raw(V3.vis_contents)] Z locs [names(Z.vis_locs)]"
	del(Z)
	world.log << "del Z: U [raw(U2.vis_contents)] T [raw(T3.vis_contents)] V [raw(V3.vis_contents)] Z locs [isnull(Z) ? "null" : "x"]"
	del(B)
	world.log << "del B: T [raw(T3.vis_contents)] U locs [names(U2.vis_locs)] T locs [names(T3.vis_locs)]"

/world/New()
	vis(1)
	del(src)
