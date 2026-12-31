// Del() of what is cut off: what it can read, what it saves, what stays without `..()`, and procs that run on.
world
	maxx = 5
	maxy = 4
	maxz = 2
	turf = /turf/plain
/area/a
/area/b
turf/floor
turf/keep
	Del()
		world.log << "keep Del [x],[y] n [contents.len]"
turf/save
	Del()
		world.log << "save Del [x],[y],[z] max [world.maxx],[world.maxy],[world.maxz] n [contents.len] loc [loc?"y":"n"] locate [locate(5,1,1)?"y":"n"] here [locate(x,y,z)==src?"y":"n"] step [get_step(src,WEST)?"y":"n"]"
		for(var/obj/O in src) if(O.name == "saved") O.loc = locate(1,1,1)
		..()
		world.log << "save after [src?"y":"n"]"
turf/plain
	var/plain
turf/Exited(atom/movable/M)
	world.log << "Exited [M]"
	..()
area/Exited(atom/movable/M)
	world.log << "area Exited [M]"
	..()
obj/o
	var/hold = 0
	New(l, n)
		..()
		if(n) name = n
	Del()
		world.log << "Del [name] at [x],[y],[z] loc [loc ? "[loc.type]" : "null"] max [world.maxx] n [contents.len]"
		if(hold) return
		..()
	proc/go(turf/T)
		set waitfor = 0
		while(1)
			sleep(1)
			world.log << "[name] runs [x],[y] [loc?"y":"n"]"
turf/proc/tick()
	set waitfor = 0
	for(var/i in 1 to 3)
		sleep(1)
		world.log << "turf runs [x],[y]"
	world.log << "turf ran"
/proc/D(v)
	if(isnull(v)) return "null"
	var/atom/A = v
	return "[A.type]([A.x],[A.y],[A.z] loc [A.loc ? A.loc.type : "null"])"
/proc/dump(w)
	var/s = ""
	for(var/obj/o/O in world) s += " [O.name]:[O.x],[O.y],[O.z],[O.loc?"[O.loc.type]":"null"]"
	world.log << "[w]: max [world.maxx],[world.maxy],[world.maxz]:[s]"
var/list/G = list()
/world/New()
	..()
	var/area/a/A = new
	for(var/turf/T in block(locate(4,1,1), locate(5,2,1))) A.contents += T
	for(var/x in 4 to 5) for(var/y in 1 to 2)
		var/turf/T = x == 4 ? new /turf/save(locate(x,y,1)) : (y == 1 ? new /turf/keep(locate(x,y,1)) : new /turf/plain(locate(x,y,1)))
		var/obj/o/O = new(T, "o[x][y]")
		new /obj/o(O, "in[x][y]")
		if(y == 2) O.hold = 1
		new /obj/o(T, "saved")
		if(x == 4) O.go()
		T.tick()
		G["[x][y]"] = T
		G += T
		G += O
	var/obj/o/W = new(locate(3,3,1), "wide")
	W.bound_width = 96
	var/obj/o/V = new(locate(1,4,1), "vis")
	V.vis_contents += locate(5,2,1)
	V.vis_contents += locate(4,2,1)
	var/turf/K = locate(5,1,1)
	var/obj/o/S = locate(5,2,1).contents[1]
	dump("before")
	world.maxx = 3
	dump("after")
	world.log << "K [D(K)] S [D(S)] area [A.contents.len] vis [V.vis_contents.len] W obounds [length(obounds(W))]"
	for(var/i in 1 to G.len) world.log << "G[i] [istext(G[i]) ? "[G[i]]=[D(G[G[i]])]" : D(G[i])]"
	sleep(5)
	dump("later")
	world.maxx = 4
	dump("grown")
	world.log << "K [D(K)] area [A.contents.len] of [locate(4,1,1)?.loc?.type]"
	for(var/n in list(0, 2))
		world.maxy = n
		dump("maxy [n]")
		world.log << "[world.maxy] [locate(1,1,1)?"y":"n"]"
	world.maxy = 3
	dump("back")
	world.maxz = 0
	dump("z0")
	world.maxz = 1
	dump("z1")
	sleep(3)
	world.log << "end"
	shutdown()
