/area/a
/obj/o
	var/n = 0
	Del()
		world.log << "Del [n]"
		..()
/world/New()
	world.maxx = 3
	world.maxy = 3
	world.maxz = 1
	var/area/a/A = new()
	for(var/x in 1 to 3)
		for(var/y in 1 to 3)
			A.contents.Add(locate(x, y, 1))
	// leaving a tile and dropping the last variable ends the object at once, though the area listed it
	var/obj/o/O = new(locate(2, 2, 1))
	O.n = 1
	world.log << "len [count(A)]"
	O.loc = null
	O = null
	world.log << "after leave"
	// del() of something the area listed finds nothing left to look for
	var/obj/o/P = new(locate(1, 1, 1))
	P.n = 2
	world.log << "len [count(A)]"
	del(P)
	world.log << "len [count(A)]"
	// the view is made again after a change, and lists what is there now
	var/obj/o/Q = new(locate(3, 3, 1))
	Q.n = 3
	world.log << "len [count(A)]"
	del(Q)
	world.log << "len [count(A)]"
	del(src)
/proc/count(area/A)
	return A.contents.len
