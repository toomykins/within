// vis_locs read between vis_contents edits: adds, removals, duplicates, assignment, Cut, deletes, turf holders.
world
	maxx = 4
	maxy = 4
	maxz = 1

/obj/o

/proc/names(list/L)
	var/t = ""
	for(var/atom/A in L)
		t += "[A.name],"
	return "[L.len]:[t]"

/proc/vis()
	var/obj/o/A = new(locate(1, 1, 1))
	A.name = "A"
	var/obj/o/B = new(locate(2, 1, 1))
	B.name = "B"
	var/obj/o/C = new(locate(3, 1, 1))
	C.name = "C"
	var/obj/o/D = new(locate(4, 1, 1))
	D.name = "D"
	var/obj/o/X = new(locate(1, 2, 1))
	X.name = "X"
	var/obj/o/Y = new(locate(2, 2, 1))
	Y.name = "Y"
	var/turf/T = locate(3, 3, 1)
	T.name = "T"
	world.log << "none [names(X.vis_locs)]"
	A.vis_contents += X
	world.log << "a [names(X.vis_locs)]"
	C.vis_contents += X
	world.log << "ac [names(X.vis_locs)]"
	world.log << "touch B [length(B.vis_contents)]"
	B.vis_contents += X
	world.log << "acb [names(X.vis_locs)]"
	A.vis_contents += X
	world.log << "dup [names(X.vis_locs)] [length(A.vis_contents)]"
	A.vis_contents -= X
	world.log << "minus a [names(X.vis_locs)]"
	A.vis_contents += X
	world.log << "back a [names(X.vis_locs)]"
	A.vis_contents = list(Y, X, T)
	world.log << "assign [names(X.vis_locs)] Y [names(Y.vis_locs)] T [names(T.vis_locs)]"
	var/list/L = C.vis_contents
	L.Cut()
	world.log << "cut c [names(X.vis_locs)]"
	D.vis_contents += Y
	T.vis_contents += X
	world.log << "turf holder [names(X.vis_locs)] Y [names(Y.vis_locs)]"
	var/list/xl = X.vis_locs
	B.vis_contents -= X
	world.log << "same list [xl == X.vis_locs] [names(xl)]"
	del(B)
	world.log << "del b [names(X.vis_locs)]"
	del(Y)
	world.log << "del y [names(X.vis_locs)]"
	for(var/i in 1 to 3)
		C.vis_contents += X
		world.log << "loop [i] [names(X.vis_locs)]"
		C.vis_contents -= X
		world.log << "loop [i] [names(X.vis_locs)]"
	del(A)
	world.log << "del a [names(X.vis_locs)] T [names(T.vis_locs)]"
	var/obj/o/E = new(locate(1, 3, 1))
	E.name = "E"
	E.vis_contents += X
	world.log << "new e [names(X.vis_locs)]"

/world/New()
	vis()
	del(src)
