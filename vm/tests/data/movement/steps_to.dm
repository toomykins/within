// get_steps_to(Ref, Trg, Min): the directions of the whole path. The wall has one gap, so no tie between routes is left
// to a random choice. A non-dense mover walks through density.
var/global/gA = null
var/global/gB = null
var/global/gmin = null
/turf/tplain { }
/turf/twall { density = 1 }
/area/ar1 { }
/mob/m1
/obj/o1
/obj/blk { density = 1 }
/mob/ghost { density = 0 }

/proc/show(list/L)
	if(isnull(L)) return "null"
	var/s = "len=[L.len]:"
	for(var/x in L)
		s += " [x]"
	return s

/world/New()
	var/mob/m1/A = new(locate(5, 2, 1))
	var/obj/o1/B = new(locate(5, 8, 1))
	var/obj/o1/C = new(locate(5, 2, 1))
	var/obj/o1/E = new(locate(2, 2, 1))
	new /obj/blk(locate(2, 5, 1))
	world.log << "type [show(get_steps_to(A, B))]"
	world.log << "type-same [show(get_steps_to(A, C))]"
	world.log << "type-adj [show(get_steps_to(A, E))]"
	var/turf/T = locate(7, 8, 1)
	world.log << "toturf [show(get_steps_to(A, T))]"
	for(var/mn in list(0, 1, 2, 3, 5, 6, 7, 20, -1))
		gmin = mn
		world.log << "min [mn] [show(get_steps_to(A, B, gmin))]"
	world.log << "fromobj [show(get_steps_to(B, A))]"
	world.log << "fromturf [show(get_steps_to(T, A))]"
	world.log << "null1 [show(get_steps_to(null, A))]"
	var/mob/m1/F = new(locate(1, 1, 1))
	world.log << "diag [show(get_steps_to(F, locate(4, 4, 1)))]"
	world.log << "path0 [get_step_to(A, B)] [get_step_to(A, B, 0)]"
	var/list/other = list(1)
	world.log << "badarg [show(get_steps_to(other, A))]"
	world.log << "num [show(get_steps_to(A, B, "x"))]"
	var/l1 = get_steps_to(A, B)
	var/l2 = get_steps_to(A, B)
	world.log << "distinct [l1 == l2]"
	var/mob/m1/G = new(locate(1, 1, 1))
	var/obj/o1/H = new(locate(9, 9, 1))
	world.log << "far [show(get_steps_to(G, H))]"
	var/mob/ghost/Gh = new(locate(5, 2, 1))
	world.log << "ghost [show(get_steps_to(Gh, B))]"
	var/obj/blk/Bk = new(locate(5, 7, 1))
	world.log << "denseobj-target [show(get_steps_to(A, Bk))]"
	world.log << "denseobj-ghost [show(get_steps_to(Gh, Bk))]"
	new /obj/blk(locate(1, 5, 1))
	world.log << "sealed [show(get_steps_to(A, B))]"
	world.log << "sealed-ghost [show(get_steps_to(Gh, B))]"
	world.log << "sealed-step [get_step_to(A, B)]"
	del(src)
