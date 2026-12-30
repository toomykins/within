/area/zone
/turf/wall
	density = 1
/turf/floor
/obj/holder
/turf/Enter(atom/movable/mover, atom/oldloc)
	world.log << "Enter [x] [mover.type] from [oldloc ? oldloc.type : "null"]"
	. = ..()
	world.log << "  -> [.]"
/turf/Cross(atom/movable/mover)
	world.log << "Cross [x]"
	return !density
/turf/Entered(atom/movable/A)
	world.log << "Entered [x]"
/area/Entered(atom/movable/A)
	world.log << "area Entered"
/world/New()
	..()
	world.maxx = 4
	world.maxy = 1
	world.maxz = 1
	var/area/zone/A = new
	new /turf/wall(locate(1,1,1))
	new /turf/floor(locate(2,1,1))
	new /turf/wall(locate(3,1,1))
	A.contents += locate(1,1,1)
	A.contents += locate(2,1,1)
	A.contents += locate(3,1,1)
	world.log << "-- new"
	var/obj/holder/H = new(A)
	world.log << "holder at [H.x]"
	world.log << "-- assign"
	var/obj/holder/H2 = new
	H2.loc = A
	world.log << "holder2 at [H2.x]"
