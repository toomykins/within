



/var/gn = 3
/var/gcount = 0
/obj/mk
	icon = 'a1.dmi'
	var/made = 0
/obj/kid
	icon = 'a1.dmi'
/turf/t
	icon = 'a1.dmi'
/area/a

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/world
	turf = /turf/t
	area = /area/a

/world/New()
	world.maxx = 4
	world.maxy = 4
	world.maxz = 1
	var/obj/mk/A = new(locate(1, 1, 1))
	var/obj/mk/B = new(locate(2, 2, 1))
	var/obj/mk/C = new(locate(3, 3, 1))

	// 1. `in world`, a made atom
	var/n = 0
	var/kids = 0
	for(var/atom/X in world)
		n++
		if(istype(X, /obj/kid))
			kids++
		if(istype(X, /obj/mk))
			var/obj/mk/M = X
			if(!M.made)
				M.made = 1
				new /obj/kid(M.loc)
	show("1 world visits", n)
	show("1 world kids visited", kids)

	// 2. `in world`, a deleted one before its turn
	var/obj/mk/D = new(locate(4, 4, 1))
	var/seenD = 0
	for(var/obj/mk/Y in world)
		if(Y == A)
			del(D)
		if(Y == D)
			seenD++
	show("2 deleted visited", seenD)

	// 4. `in turf` (contents of a turf)
	var/turf/T = locate(1, 1, 1)
	var/c4 = 0
	for(var/obj/O in T)
		c4++
		if(c4 < gn + 2)
			new /obj/kid(T)
	show("4 turf visits", c4)

	// 5. a plain list
	var/list/L = list(1, 2, 3)
	var/c5 = 0
	for(var/e in L)
		c5++
		if(c5 < gn + 2)
			L += 9
	show("5 list visits", c5)

	// 6. `in block`
	var/c6 = 0
	for(var/turf/U in block(locate(1, 1, 1), locate(2, 2, 1)))
		c6++
		new /obj/kid(U)
	show("6 block visits", c6)

	// 7. `in view`
	var/c7 = 0
	for(var/obj/kid/V in view(2, locate(2, 2, 1)))
		c7++
		if(c7 < gn)
			new /obj/kid(V.loc)
	show("7 view visits", c7)

	// 8. `in orange` and `in range`
	var/c8 = 0
	for(var/obj/kid/W in range(1, locate(2, 2, 1)))
		c8++
		if(c8 < gn)
			new /obj/kid(W.loc)
	show("8 range visits", c8)

	// 9. `in world` for turfs only: made turfs are not part of the walk
	var/c9 = 0
	for(var/turf/Q in world)
		c9++
	show("9 turf visits", c9)

	// 10. `in A.contents` of an obj holding atoms
	var/c10 = 0
	var/obj/mk/H = new(locate(4, 4, 1))
	new /obj/kid(H)
	for(var/obj/kid/Z in H.contents)
		c10++
		if(c10 < gn)
			new /obj/kid(H)
	show("10 contents visits", c10)

	// 11. `in oview`, `in hearers`
	var/c11 = 0
	for(var/obj/kid/R in oview(1, locate(2, 2, 1)))
		c11++
		if(c11 < gn)
			new /obj/kid(R.loc)
	show("11 oview visits", c11)
	del(world)
