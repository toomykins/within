// vis_locs order: holders of several kinds, ids reused after a delete.
world
	maxx = 4
	maxy = 4
	maxz = 1

/obj/o
/mob/m
/area/ar

/proc/names(list/L)
	var/t = ""
	for(var/atom/A in L)
		t += "[A.name],"
	return "[L.len]:[t]"

/world/New()
	var/obj/o/X = new(locate(1, 2, 1))
	X.name = "X"
	var/obj/o/P1 = new(locate(1, 1, 1))
	P1.name = "P1"
	var/obj/o/P2 = new(locate(1, 1, 1))
	P2.name = "P2"
	var/obj/o/P3 = new(locate(1, 1, 1))
	P3.name = "P3"
	var/mob/m/M = new(locate(2, 1, 1))
	M.name = "M"
	var/turf/T2 = locate(4, 4, 1)
	T2.name = "T2"
	var/turf/T1 = locate(1, 1, 1)
	T1.name = "T1"
	var/image/I = image(null)
	world.log << "refs X=\ref[X] P1=\ref[P1] P2=\ref[P2] P3=\ref[P3] M=\ref[M] T1=\ref[T1] T2=\ref[T2]"
	M.vis_contents += X
	P3.vis_contents += X
	T2.vis_contents += X
	P2.vis_contents += X
	T1.vis_contents += X
	world.log << "kinds [names(X.vis_locs)]"
	del(P1)
	var/obj/o/Q = new(locate(3, 1, 1))
	Q.name = "Q"
	world.log << "Q=\ref[Q]"
	Q.vis_contents += X
	world.log << "reuse [names(X.vis_locs)]"
	I.vis_contents += X
	world.log << "image [X.vis_locs.len]"
	P3.vis_contents -= X
	P3.vis_contents += X
	world.log << "readd [names(X.vis_locs)]"
	del(src)
