/turf/wall
/obj/o
/mob/m
/datum/d
/world/New()
	world.maxx = 2
	world.maxy = 2
	world.maxz = 1
	var/turf/wall/W = new(locate(1,1,1))
	var/obj/o/O = new()
	var/mob/m/M = new()
	var/datum/d/D = new()
	var/list/L = list(W, O, M, D, locate(2,2,1), 5, "s", null)
	var/n = 0
	for(var/atom/A in L)
		n++
	world.log << "atom in: [n]"
	n = 0
	for(var/atom/A as anything in L)
		n++
	world.log << "atom anything: [n]"
	n = 0
	for(var/turf/T in L)
		n++
	world.log << "turf in: [n]"
	n = 0
	for(var/turf/T as anything in L)
		n++
	world.log << "turf anything: [n]"
	n = 0
	for(var/obj/X as anything in L)
		n++
	world.log << "obj anything: [n]"
	n = 0
	for(var/mob/X in L)
		n++
	world.log << "mob in: [n]"
	n = 0
	for(var/atom/movable/X in L)
		n++
	world.log << "movable in: [n]"
	n = 0
	for(var/X as anything in L)
		n++
	world.log << "any: [n]"
	n = 0
	for(var/datum/X in L)
		n++
	world.log << "datum in: [n]"
	n = 0
	for(var/datum/X as anything in L)
		n++
	world.log << "datum anything: [n]"
	n = 0
	for(var/area/X in L)
		n++
	world.log << "area in: [n]"
	del(src)
