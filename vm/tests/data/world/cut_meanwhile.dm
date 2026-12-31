// Del() that moves things on, makes new ones, changes the size again or sleeps during a cut.
world
	maxx = 5
	maxy = 3
	maxz = 1
var/mode = 0
obj/o
	New(l, n)
		..()
		if(n) name = n
	Del()
		world.log << "Del [name] [x],[y] loc [loc?"y":"n"]"
		..()
turf/Del()
	world.log << "turf Del [x],[y] mode [mode] max [world.maxx],[world.maxy] n [contents.len]"
	switch(mode)
		if(1)
			if(x == 4) for(var/obj/O in src) O.loc = locate(5, y, 1)
		if(4)
			if(x == 4 && y == 1)
				mode = 0
				world.maxx = 5
				world.log << "inner grown [world.maxx],[world.maxy]"
		if(5)
			sleep(2)
			world.log << "slept [x],[y] [world.maxx]"
		if(6)
			var/obj/o/O = new(src, "own[x][y]")
			world.log << "made [O.x] [O.loc?"y":"n"]"
	..()
/proc/count()
	var/t = 0
	var/s = ""
	for(var/turf/T in world) t++
	for(var/obj/O in world) s += " [O.name]:[O.x],[O.y],[O.loc?"y":"n"]"
	return "[world.maxx],[world.maxy] turfs [t] [s]"
/proc/fill()
	for(var/x in 3 to 5) for(var/y in 1 to 3) new /obj/o(locate(x,y,1), "o[x][y]")
/world/New()
	..()
	for(var/m in list(1,4,5,6))
		mode = 0
		for(var/obj/O in world) O.loc = null
		for(var/obj/o/O in world) del O
		maxx = 5
		maxy = 3
		fill()
		world.log << "== [m] [count()]"
		mode = m
		maxx = 3
		world.log << "== done [count()]"
		sleep(6)
		mode = 0
		world.log << "== later [count()]"
	world.log << "end"
	shutdown()
