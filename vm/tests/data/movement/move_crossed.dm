/proc/say(s)
	world.log << "[s] usr=[usr ? usr.name : "null"]"
/turf/t
	Crossed(atom/a, atom/b)
		say("t Crossed [x] [a] [b] n=[args.len]")
	Uncrossed(atom/a, atom/b)
		say("t Uncrossed [x] [a] [b] n=[args.len]")
/turf/v
	Entered(atom/a, atom/b)
		say("v Entered [a] [b]")
		. = ..()
		say("v Entered ret [isnull(.) ? "null" : .]")
	Exited(atom/a, atom/b)
		say("v Exited [a] [b]")
		. = ..()
		say("v Exited ret [isnull(.) ? "null" : .]")
	Crossed(atom/a)
		say("v Crossed [a]")
		..()
	Uncrossed(atom/a)
		say("v Uncrossed [a]")
		..()
/turf/w
	Entered(atom/a, atom/b)
		say("w Entered [a] [b]")
	Exited(atom/a, atom/b)
		say("w Exited [a] [b]")
	Crossed(atom/a)
		say("w Crossed [a]")
	Uncrossed(atom/a)
		say("w Uncrossed [a]")
/area/one
	Crossed(atom/a, atom/b)
		say("area1 Crossed [a] [b]")
	Uncrossed(atom/a, atom/b)
		say("area1 Uncrossed [a] [b]")
/area/two
	Entered(atom/a, atom/b)
		say("area2 Entered [a]")
		..()
	Exited(atom/a, atom/b)
		say("area2 Exited [a]")
		..()
	Crossed(atom/a, atom/b)
		say("area2 Crossed [a]")
	Uncrossed(atom/a, atom/b)
		say("area2 Uncrossed [a]")
/obj/o
	Crossed(atom/a)
		say("o Crossed [a]")
	Uncrossed(atom/a)
		say("o Uncrossed [a]")
/obj/big
	bound_width = 64
	New()
		return
/mob/m
	Entered(atom/a)
		say("m Entered [a]")
		..()
	Crossed(atom/a)
		say("m Crossed [a]")
		..()
/proc/go(mob/U)
	usr = U
	var/mob/m/M = new(locate(1,1,1))
	new /obj/o(locate(2,1,1))
	for(var/i in 2 to 5)
		world.log << "-- to [i]"
		M.Move(locate(i,1,1))
	for(var/i in 1 to 4)
		world.log << "-- back [i]"
		step(M, WEST)
	var/obj/o/O = locate()
	world.log << "-- into obj"
	M.Move(O)
	M.Move(locate(3,1,1))
	world.log << "-- obj into mob"
	O.Move(M)
	O.Move(locate(3,1,1))
	world.log << "-- direct"
	var/turf/T = locate(1,1,1)
	T.Entered(M, O)
	T.Exited(M, O)
	T.Crossed(M)
	M.Entered(O)
	O.Entered(M)
	var/area/A = locate(/area/one)
	A.Entered(M)
	A.Exited(M)
	T.Entered(null)
	T.Entered()
	world.log << "-- big"
	var/obj/big/B = new(locate(1,2,1))
	step(B, EAST)
	step(B, EAST)
	world.log << "-- loc"
	M.loc = locate(1,1,1)
	world.log << "done"
/world
	movement_mode = LEGACY_MOVEMENT_MODE
/mob/n
/world/New()
	..()
	var/mob/U = new /mob/n
	U.name = "U"
	go(U)
	shutdown()
