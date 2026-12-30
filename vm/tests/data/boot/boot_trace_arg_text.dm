var/gn
/datum/d
	var/name2
/obj/o
/mob/m
/proc/bad(a, b, c, d, e, f, h, i)
	var/datum/d/q = gn
	var/x = q.name2
/world/New()
	world.maxx = 1
	world.maxy = 1
	world.maxz = 1
	var/datum/d/D = new()
	var/obj/o/O = new()
	O.name = "bob"
	var/mob/m/M = new()
	var/list/L = list(1, 2)
	bad(D, O, M, L, locate(1,1,1), /obj/o, "str", 5.5)
	bad(new /image(), world, null, 1e9, -3, null, new /matrix(), new /datum/d())
	del(src)
