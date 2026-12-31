// What names a turf that goes, its contents list and its tag, while the cut is under way and after it.
world
	maxx = 4
	maxy = 2
	maxz = 1
	turf = /turf/plain
var/turf/gone
var/turf/later
var/list/held
/area/a
turf/plain/Del()
	world.log << "turf Del [x],[y] area [loc.contents.len]"
	..()
/proc/where(w)
	var/area/a/A = locate()
	world.log << "  [w]: gone [gone ? "[gone.x],[gone.y] n [gone.contents.len]" : "null"] later [later ? "[later.x],[later.y]" : "null"] held [held.len] [held[1] ? "y" : "null"] area [A.contents.len] cell [locate(4,1,1)?"y":"n"] tag [locate("gone")?"y":"n"] turfs [turfs()] max [world.maxx]"
/proc/turfs()
	. = 0
	for(var/turf/T in world) .++
obj/a/Del()
	world.log << "a Del, on it [gone?.contents.len]"
	where("a")
	for(var/obj/b/B in gone) B.loc = locate(1,1,1)
	for(var/obj/d/D in gone) D.loc = locate(4,2,1)
	if(gone) new /obj/c(gone)
	new /obj/e(locate(4,1,1))
	..()
	where("a after")
obj/b/Del()
	world.log << "b Del [x],[y]"
	..()
obj/c/Del()
	world.log << "c Del [x],[y]"
	..()
obj/d/Del()
	world.log << "d Del [x],[y]"
	..()
obj/e/Del()
	world.log << "e Del [x],[y]"
	..()
mob/m
	Del()
		world.log << "m Del [x],[y]"
		where("m")
		..()
	Exited(A)
		world.log << "m Exited [A]"
	Uncrossed(A)
		world.log << "m Uncrossed"
	Logout()
		world.log << "m Logout"
/world/New()
	..()
	var/area/a/A = new
	for(var/y in 1 to 2) A.contents += locate(4,y,1)
	gone = locate(4,1,1)
	gone.tag = "gone"
	later = locate(4,2,1)
	held = gone.contents
	new /obj/a(gone)
	new /obj/b(gone)
	new /obj/d(gone)
	new /mob/m(gone)
	new /mob/m(later)
	where("before")
	world.maxx = 3
	where("after")
	for(var/obj/O in world) world.log << "left [O.type] [O.x],[O.y] [O.loc?"y":"n"]"
	for(var/mob/O in world) world.log << "left [O.type] [O.x],[O.y] [O.loc?"y":"n"]"
	for(var/i in 1 to 3)
		world.maxx = 4
		world.maxx = 3
	world.log << "end"
	shutdown()
