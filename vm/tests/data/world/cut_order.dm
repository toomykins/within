// The order in which a smaller map deletes, for each side and for a size of 0.
world
	maxx = 6
	maxy = 5
	maxz = 2
turf/t
obj/o
	Del()
		world.log << "Del of obj [name]"
		..()
mob/m
	Del()
		world.log << "Del of mob"
		..()
turf/Del()
	world.log << "Del of turf [x],[y]"
	..()
/proc/count()
	var/t = 0
	var/o = 0
	var/m = 0
	for(var/turf/T in world) t++
	for(var/obj/O in world) o++
	for(var/mob/M in world) m++
	return "turfs [t] objs [o] mobs [m]"
/proc/probe(name, value)
	var/turf/T = locate(6, 5, 1)
	var/obj/o/O = new(T)
	O.name = "held"
	var/obj/o/I = new(O)
	I.name = "inside"
	new /obj/o(T)
	var/mob/m/M = new(T)
	var/area/A = T.loc
	world.vars[name] = value
	world.log << "[name]=[value]: obj [O ? "[O.x],[O.y],[O.z] loc [O.loc ? "yes" : "null"]" : "null"]; inside [I ? "loc [I.loc ? "yes" : "null"]" : "null"]; mob [M ? "[M.x],[M.y] loc [M.loc ? "yes" : "null"]" : "null"]; turf [T ? "[T.x],[T.y],[T.z] [T.type] loc [T.loc ? "yes" : "null"]" : "null"]; area [A ? A.contents.len : "null"]; [count()]"
	world.maxx = 6
	world.maxy = 5
	world.maxz = 2
	world.log << "back: turf [T ? "[T.x],[T.y] [T.type]" : "null"]; obj [O ? "[O.x]" : "null"]; at 6,5 [locate(6,5,1)]; area [A ? A.contents.len : "null"]; [count()]"
	if(O) del O
	if(M) del M
world/New()
	..()
	world.log << "start [count()]"
	probe("maxx", 4)
	probe("maxy", 3)
	probe("maxx", 0)
	probe("maxz", 0)
	world.log << "done"
	world.log << "end"
	shutdown()
