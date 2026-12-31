// All tiles stay until the last one is done, and what is put on one that is done stays, in no place.
world
	maxx = 4
	maxy = 3
	maxz = 1
	turf = /turf/plain
var/turf/gone
var/obj/kept
/area/a
turf/plain
	Del()
		var/turf/T = locate(4,1,1)
		world.log << "turf Del [x],[y] area [loc.contents.len]; gone [gone?"[gone.x],[gone.y]":"null"]; 4,1 [T ? "[T.type] [T.x],[T.y] loc [T.loc] n [T.contents.len] same [T==gone]":"null"] step [get_step(src,SOUTH)?"y":"n"] block [length(block(locate(3,1,1),locate(4,3,1)))] range [length(range(1,src))] turfs [turfs()] tag [locate("gone")?"y":"n"]"
		if(T && y == 2)
			kept = new /obj/n(T)
			world.log << "  put n [T.contents.len]"
		if(y == 3)
			world.log << "  n is [T ? T.contents.len : "-"]"
		..()
/proc/turfs()
	. = 0
	for(var/turf/T in world) .++
/obj/n/Del()
	world.log << "n Del"
	..()
/obj/p/Del()
	world.log << "p Del, gone [gone?"y":"n"] src.loc [loc?"y":"n"]"
	..()
/world/New()
	..()
	var/area/a/A = new
	for(var/y in 1 to 3) A.contents += locate(4,y,1)
	gone = locate(4,1,1)
	gone.tag = "gone"
	for(var/y in 1 to 3) new /obj/p(locate(4,y,1))
	world.maxx = 3
	for(var/obj/O in world) world.log << "left [O.type] [O.x],[O.y] [O.loc?"y":"n"]"
	world.log << "area [A.contents.len]"
	world.maxy = 4
	world.log << "area [A.contents.len]"
	world.log << "end"
	shutdown()
