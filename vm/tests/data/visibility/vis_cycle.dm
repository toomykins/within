// vis_contents refuses an entry that would make a cycle, and anything that is not an atom or an image.
// A refusal is silent and leaves the list as it was; a list of several entries lands every acceptable one.
world
	maxx = 3
	maxy = 3
	maxz = 1

/obj/o
/mob/m

/proc/names(list/L)
	var/t = ""
	for(var/V in L)
		if(istype(V, /atom))
			var/atom/A = V
			t += "[A.name],"
		else if(istype(V, /image))
			var/image/I = V
			t += "[I.name],"
		else
			t += "[V],"
	return "[L.len]:[t]"

/proc/mk(nm, x)
	var/obj/o/A = new(locate(x, 1, 1))
	A.name = nm
	return A

/proc/clr(list/xs)
	for(var/a in xs)
		var/list/q = a:vis_contents
		q.Cut()

/proc/vis(n)
	var/obj/o/A = mk("A", 1)
	var/obj/o/B = mk("B", 2)
	var/obj/o/C = mk("C", 3)
	var/obj/o/D = mk("D", 1)
	var/turf/T = locate(2, 2, 1)
	T.name = "T"
	var/turf/T2 = locate(3, 3, 1)
	T2.name = "T2"
	var/turf/T3 = locate(1, 3, 1)
	T3.name = "T3"
	var/mob/m/M = new(locate(1, 2, 1))
	M.name = "M"
	var/image/I = new /image()
	I.name = "I"
	var/image/J = new /image()
	J.name = "J"
	var/list/all = list(A, B, C, D, M, T, T2, T3, I, J)

	// self, the same through Add and Insert and |=
	A.vis_contents += A
	world.log << "self [names(A.vis_contents)]"
	A.vis_contents.Add(A)
	A.vis_contents.Insert(1, A)
	A.vis_contents |= A
	world.log << "self ops [names(A.vis_contents)]"
	// a list of several: each is taken or refused alone
	A.vis_contents.Add(D, A, C)
	world.log << "add several [names(A.vis_contents)]"
	clr(all)
	B.vis_contents += A
	A.vis_contents += list(D, B, C)
	world.log << "plus list [names(A.vis_contents)]"
	clr(all)
	B.vis_contents += A
	A.vis_contents |= list(B, A, C)
	world.log << "or list [names(A.vis_contents)]"
	clr(all)
	B.vis_contents += A
	A.vis_contents.Insert(1, B, D)
	world.log << "insert [names(A.vis_contents)]"
	clr(all)
	B.vis_contents += A
	A.vis_contents = list(D, B, C)
	world.log << "assign [names(A.vis_contents)] B locs [names(B.vis_locs)] D locs [names(D.vis_locs)] C locs [names(C.vis_locs)]"
	A.vis_contents = list(B, D, A, C)
	world.log << "assign again [names(A.vis_contents)]"
	clr(all)
	// two, three, four in a ring
	A.vis_contents += B
	B.vis_contents += A
	world.log << "two [names(A.vis_contents)] [names(B.vis_contents)]"
	B.vis_contents += C
	C.vis_contents += A
	world.log << "three [names(B.vis_contents)] [names(C.vis_contents)]"
	C.vis_contents += D
	D.vis_contents += A
	world.log << "four [names(C.vis_contents)] [names(D.vis_contents)]"
	// a ring broken by a removal can be closed the other way round
	A.vis_contents -= B
	B.vis_contents -= C
	B.vis_contents += A
	world.log << "removed [names(A.vis_contents)] [names(B.vis_contents)]"
	clr(all)
	// a diamond is not a cycle
	A.vis_contents += list(B, C)
	B.vis_contents += D
	C.vis_contents += D
	D.vis_contents += A
	world.log << "diamond [names(A.vis_contents)] [names(B.vis_contents)] [names(C.vis_contents)] [names(D.vis_contents)] D locs [names(D.vis_locs)]"
	var/list/L = A.vis_contents
	B.vis_contents = L
	world.log << "copy [names(B.vis_contents)] [names(A.vis_contents)]"
	clr(all)
	// mobs
	M.vis_contents += M
	M.vis_contents += A
	A.vis_contents += M
	world.log << "mob [names(M.vis_contents)] [names(A.vis_contents)]"
	clr(all)
	// images
	I.vis_contents += I
	I.vis_contents += J
	J.vis_contents += I
	world.log << "image [names(I.vis_contents)] [names(J.vis_contents)]"
	I.vis_contents += A
	A.vis_contents += I
	world.log << "image atom [names(I.vis_contents)] [names(A.vis_contents)]"
	clr(all)
	// a ring through a turf is found
	B.vis_contents += T
	T.vis_contents += C
	C.vis_contents += B
	world.log << "ring turf [names(B.vis_contents)] [names(T.vis_contents)] [names(C.vis_contents)] T locs [names(T.vis_locs)]"
	clr(all)
	T.vis_contents += T
	world.log << "turf self [names(T.vis_contents)]"
	C.vis_contents += T
	T.vis_contents += C
	world.log << "turf holder, obj shown [names(C.vis_contents)] [names(T.vis_contents)]"
	clr(all)
	A.vis_contents += T
	T.vis_contents += T2
	T2.vis_contents += A
	world.log << "turf ring from turf [names(A.vis_contents)] [names(T.vis_contents)] [names(T2.vis_contents)]"
	clr(all)
	// but a turf that is added is never checked for a cycle, only for being the holder
	T.vis_contents += C
	C.vis_contents += T
	world.log << "turf shown [names(T.vis_contents)] [names(C.vis_contents)]"
	clr(all)
	T.vis_contents += T2
	T2.vis_contents += T
	world.log << "turf pair [names(T.vis_contents)] [names(T2.vis_contents)]"
	clr(all)
	T.vis_contents += A
	A.vis_contents += B
	B.vis_contents += T
	world.log << "turf shown last [names(T.vis_contents)] [names(A.vis_contents)] [names(B.vis_contents)]"
	clr(all)
	T.vis_contents = list(T2, T, A)
	world.log << "turf assign [names(T.vis_contents)]"
	clr(all)
	// what is not an atom or an image is refused too
	var/n0 = null
	var/datum/dd = new()
	var/area/ar = locate(/area)
	var/list/ll = list(1)
	A.vis_contents += n0
	A.vis_contents += dd
	A.vis_contents += ar
	A.vis_contents += 7
	A.vis_contents += "s"
	world.log << "not atoms [names(A.vis_contents)]"
	A.vis_contents += list(ll, 7, "s", B, n0, dd, I)
	world.log << "mixed [names(A.vis_contents)]"
	A.vis_contents += B
	A.vis_contents.Insert(1, B)
	world.log << "dup [names(A.vis_contents)]"
	world.log << "end"

/world/New()
	vis(1)
	del(src)
