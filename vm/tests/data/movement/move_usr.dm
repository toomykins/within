/proc/say(s)
	world.log << "[s] usr=[usr ? usr.name : "null"]"
/turf/t
	Enter(a)
		say("Enter")
		return ..()
	Entered(a)
		say("Entered")
	Exited(a)
		say("Exited")
	Crossed(a)
		say("tCrossed")
	New()
		..()
		if(started) say("turf New")
/turf/t/two
/area
	Enter(a)
		say("aEnter")
		return ..()
	Entered(a)
		say("aEntered")
/area/two
	New()
		say("area New")
		..()
var/started
/obj/o
	New()
		say("oNew")
	Move(a, b)
		say("oMove")
		return ..()
	Cross(a)
		say("Cross")
		return ..()
	Bump(a)
		say("oBump")
		..()
	Del()
		say("oDel")
		..()
/obj/q
/obj/holder
	Entered(a)
		say("holder Entered")
	Exited(a)
		say("holder Exited")
/mob/m
	Del()
		say("mDel")
		..()
	Move(a, b)
		say("mMove")
		return ..()
	New()
		..()
		say("mNew")
		spawn(0) say("mNew spawned")
		helper()
	proc/helper()
		say("mHelper")
		new /obj/o(null)
/mob/m/sub
	New(loc, kind)
		say("subNew before")
		..()
		say("subNew after")
/datum/d
	New()
		say("dNew")
	Del()
		say("dDel")
		..()
/proc/go(mob/U)
	usr = U
	started = 1
	say("start")
	var/obj/o/O = new(locate(1,1,1))
	var/obj/q/Q = new(locate(1,1,1))
	var/obj/holder/H = new(locate(1,2,1))
	say("-- obj Move")
	O.Move(locate(2,1,1))
	say("-- obj step")
	step(O, EAST)
	say("-- obj q")
	Q.Move(locate(2,1,1))
	step(Q, WEST)
	walk(Q, EAST, 1)
	sleep(2)
	walk(Q, 0)
	say("-- into holder")
	Q.Move(H)
	Q.Move(locate(1,1,1))
	say("-- mob")
	var/mob/m/M = new /mob/m/sub(locate(1,1,1))
	M.Move(locate(2,1,1))
	say("-- mob bumps obj")
	locate(3,2,1):density = 1
	M.density = 1
	Q.density = 1
	Q.loc = locate(2,2,1)
	step(M, NORTH)
	say("-- area")
	var/area/two/A = new /area/two(locate(3,1,1))
	var/turf/T = locate(3,1,1)
	world.log << "turf area [T.loc.type] [A.contents.len] same [T.loc == A]"
	A.contents += Q
	world.log << "Q at [Q.x],[Q.y]"
	A.contents += M
	world.log << "M at [M.x],[M.y]"
	Q.loc = null
	say("-- turf new")
	new /turf/t/two(locate(3,2,1))
	say("-- datum")
	var/datum/d/D = new
	del(D)
	del(O)
	del(M)
	D = new
	D = null
	say("-- loc")
	usr = null
	new /mob/m(null)
	world.log << "done"
/world
	turf = /turf/t
	maxx = 3
	maxy = 2
/mob/n
/world/New()
	..()
	var/mob/U = new /mob/n
	U.name = "U"
	go(U)
	shutdown()
