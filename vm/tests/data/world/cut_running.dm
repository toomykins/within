// Procs of turfs that go, loops over them, and moves that cut the map.
world
	maxx = 6
	maxy = 2
	maxz = 1
	turf = /turf/plain
var/n = 0
var/mode = ""
turf/plain
	var/list/mine
	Del()
		world.log << "turf Del [x],[y] usr [usr ? "[usr]" : "null"]"
		..()
	proc/cutself()
		world.log << "cutself [x]"
		world.maxx = 5
		world.log << "cut, src [isnull(src) ? "null" : "there"] usr [usr ? "y" : "n"]"
		. = 7
		sleep(1)
		world.log << "slept"
		return 8
	proc/waits()
		sleep(2)
		. = 5
		world.log << "waited, src [isnull(src) ? "null" : "there"]"
		if(src) world.log << "src true"
		other()
	proc/other()
		world.log << "other"
	Enter(atom/movable/A)
		return 1
	Entered(atom/movable/A)
		if(mode == "entered")
			mode = ""
			world.maxx = 3
			world.log << "Entered cut [A ? "[A.x]" : "null"]"
obj/o/Del()
	world.log << "obj Del usr [usr ? "[usr]" : "null"]"
	..()
obj/again
	var/turf/at
	New()
		..()
		at = loc
	Del()
		n++
		if(n < 200) new /obj/again(at)
		..()
mob/m
	proc/act()
		world.maxx = 2
/world/New()
	..()
	var/turf/plain/T = locate(6,1,1)
	new /obj/again(T)
	new /obj/o(T)
	var/v = T.cutself()
	world.log << "returned [v] n [n] T [T ? "y":"n"]"
	world.maxx = 4
	var/obj/o/O = new(locate(1,1,1))
	T = locate(4,1,1)
	mode = "entered"
	v = O.Move(T)
	world.log << "Move [v ? 1 : 0] O [O ? "[O.x],[O.y] [O.loc?"y":"n"]" : "null"] T [T ? "y":"n"]"
	mode = ""
	T = locate(3,1,1)
	spawn() T.waits()
	var/list/L = list(T, 1, T)
	L[T] = T
	new /obj/o(T)
	sleep(1)
	var/mob/m/M = new(locate(1,1,1))
	usr = M
	M.act()
	world.log << "L [L.len] [L[1] ? "y":"n"] [L[3] ? "y":"n"]"
	sleep(4)
	var/turf/S = locate(2,1,1)
	for(var/turf/X in list(locate(1,1,1), S, locate(1,2,1)))
		if(X == S) world.maxx = 1
		world.log << "loop [X ? "[X.x]" : "null"]"
	for(var/i in 1 to 2)
		world.maxx = 3
		for(var/turf/X in world)
			if(X.x == 3 && X.y == 1) world.maxx = 2
			world.log << "world loop [X ? "[X.x],[X.y]" : "null"]"
	world.log << "end"
	shutdown()
