/area/zone
/area/zone2
/obj/holder
/world/New()
	..()
	world.maxx = 4
	world.maxy = 4
	world.maxz = 2
	var/area/zone2/A2 = new
	var/turf/T1 = locate(3,1,2)
	var/turf/T2 = locate(2,2,1)
	var/turf/T3 = locate(1,3,2)
	var/turf/T4 = locate(4,4,1)
	A2.contents += T1
	A2.contents += T2
	A2.contents += T3
	A2.contents += T4
	var/s = ""
	for(var/atom/X in A2.contents)
		s += "([X.x],[X.y],[X.z]) "
	world.log << "contents order: [s]"
	var/obj/holder/H = new(A2)
	world.log << "holder at ([H.x],[H.y],[H.z]) loc=[H.loc.type]"
	var/obj/holder/H2 = new(A2)
	world.log << "holder2 at ([H2.x],[H2.y],[H2.z])"
	var/obj/holder/H3 = new
	H3.loc = A2
	world.log << "holder3 at ([H3.x],[H3.y],[H3.z]) loc=[H3.loc.type]"
	var/mob/M = new
	M.Move(A2)
	world.log << "mob Move at ([M.x],[M.y],[M.z])"
