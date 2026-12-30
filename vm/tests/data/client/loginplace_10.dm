

#define CASE 10
world
	maxx = 5
	maxy = 5
	maxz = 2
	view = 3
	mob = /mob/p
	turf = /turf/t

/proc/L(s)
	world.log << s

/proc/where(atom/movable/m)
	return "loc=[m.loc ? m.loc : "null"] x=[m.x] y=[m.y] z=[m.z] type=[m.loc ? m.loc.type : "-"]"

/turf/t
	Enter(atom/movable/O)
		L("Enter [O.type] -> [x],[y],[z]")
#if CASE == 4
		if(x == 1 && y == 1) return 0
#endif
#if CASE == 10
		if(y == 1 && x <= 2) return 0
#endif
		return ..()
	Entered(atom/movable/O, atom/old)
		L("Entered [O.type] at [x],[y],[z] old=[old ? old : "null"]")
		return ..()
	Exit(atom/movable/O)
		L("Exit [O.type]")
		return ..()
	Exited(atom/movable/O)
		L("Exited [O.type]")
		return ..()
	Cross(atom/movable/O)
		L("Cross [O.type] at [x],[y],[z]")
		return ..()
	Crossed(atom/movable/O)
		L("Crossed [O.type] at [x],[y],[z]")
		return ..()
	Uncross(atom/movable/O)
		L("Uncross [O.type]")
		return ..()

/area
	Enter(atom/movable/O)
		L("area Enter [O.type]")
#if CASE == 11
		return 0
#endif
		return ..()
	Entered(atom/movable/O, atom/old)
		L("area Entered [O.type]")
		return ..()

/world/New()
	..()
	L("WORLD maxx=[maxx] maxy=[maxy] maxz=[maxz]")
#if CASE == 3
	var/turf/t1 = locate(1,1,1)
	t1.density = 1
#endif
#if CASE == 5
	for(var/turf/t in world)
		t.density = 1
#endif
#if CASE == 6
	world.maxz = 0
#endif
#if CASE == 7
	var/turf/t2 = locate(1,1,1)
	t2.density = 1
	var/turf/t3 = locate(2,1,1)
	t3.density = 1
	var/turf/t4 = locate(1,2,1)
	t4.density = 1
#endif

/client/New()
	L("CNEW before mob=[mob ? "[mob.type]" : "null"]")
#if CASE == 8
	var/mob/p/mm = new(locate(4,4,1))
	L("CNEW made at [where(mm)]")
	var/r = mm
#else
	var/r = ..()
#endif
	L("CNEW after mob=[mob ? "[mob.type]" : "null"] ret=[r ? "[r:type]" : "null"] [mob ? where(mob) : ""]")
	return r

/mob/p
	New()
		L("MOB New before [where(src)]")
		..()
#if CASE == 9
		loc = locate(3,3,1)
#endif
		L("MOB New after [where(src)]")
	Login()
		L("LOGIN entry [where(src)]")
#if CASE == 2
		L("LOGIN (no ..())")
		return
#else
		..()
		L("LOGIN after.. [where(src)]")
#endif
	Logout()
		L("LOGOUT [where(src)] client=[client ? 1 : 0]")
		..()
