// istype() over every pair of these types, of values and of what is no plain object.
/datum/a
/datum/a/b
/datum/a/b/c
/datum/a/b2
/datum/z
	parent_type = /datum/a/b
/datum/z/y
/obj/o
/obj/o/p
/obj/q
	parent_type = /obj/o/p
/mob/m
/mob/m/n
/mob/odd
	parent_type = /mob/m/n
/turf/t
/turf/t/u
/area/r
/atom/movable/mv
/atom/movable/mv/w
/client/New()
	return ..()
/proc/kinds()
	return list(/datum, /datum/a, /datum/a/b, /datum/a/b/c, /datum/a/b2, /datum/z, /datum/z/y, /obj, /obj/o, /obj/o/p,\
		/obj/q, /mob, /mob/m, /mob/m/n, /mob/odd, /turf, /turf/t, /turf/t/u, /area, /area/r, /atom, /atom/movable,\
		/atom/movable/mv, /atom/movable/mv/w, /list, /alist, /matrix, /icon, /image, /mutable_appearance, /sound,\
		/savefile, /client, /regex, /exception, /database, /vector, /pixloc, /generator, /particles)
/proc/row(name, v)
	var/s = ""
	var/n = 0
	for(var/k in kinds())
		s += istype(v, k) ? "1" : "."
		n += !isnull(astype(v, k))
	world.log << "[name]: [s] [n]"
world
	maxx = 1
	maxy = 1
	maxz = 1
/world/New()
	..()
	var/turf/T = locate(1, 1, 1)
	for(var/k in kinds())
		var/v
		if(ispath(k, /turf))
			v = new k(T)
		else if(k in list(/list, /alist, /savefile, /client, /database, /vector, /pixloc, /generator, /icon, /atom, /datum, /sound, /regex))
			continue
		else
			v = new k(null)
		row("[k]", v)
	for(var/k in kinds())
		row("the type [k]", k)
	row("datum", new /datum)
	row("null", null)
	row("0", 0)
	row("5", 5)
	row("text", "text")
	row("a path as text", "/datum/a")
	row("list", list())
	row("full list", list(1, a = 2))
	row("alist", alist(a = 1))
	row("args", args)
	row("contents", T.contents)
	row("verbs", T.verbs)
	row("overlays", T.overlays)
	row("vars", T.vars)
	row("world.contents", world.contents)
	row("world", world)
	row("world.log", world.log)
	row("icon", new /icon)
	row("sound", sound())
	row("regex", regex("a"))
	row("matrix", matrix())
	row("image", image(null))
	row("appearance", T.appearance)
	row("vector", vector(1, 2))
	row("pixloc", pixloc(1, 1, 1))
	row("generator", generator("num", 0, 1))
	row("area", T.loc)
	T.filters = filter(type = "blur", size = 1)
	row("filters", T.filters)
	row("filter", T.filters[1])
	T.filters = null
	row("no filters", T.filters)
	row("a proc", /proc/row)
	row("a file", file("x.txt"))
	row("a savefile", new /savefile())
	var/datum/gone = new /datum/a
	del(gone)
	row("deleted", gone)
	var/datum/a/b/t = new
	world.log << "implied type: [istype(t)]"
	t = new /datum/a
	world.log << "implied type: [istype(t)]"
	for(var/bad in list(null, 5, "/datum/a", t))
		world.log << "istype(t, [isnull(bad) ? "null" : isnum(bad) ? "5" : istext(bad) ? "text" : "an object"]): [istype(t, bad)]"
	// for(var/type/X) over all there are
	var/n = 0
	for(var/datum/a/X) n++
	world.log << "datums of /datum/a: [n]"
	n = 0
	for(var/datum/a/b/X) n++
	world.log << "datums of /datum/a/b: [n]"
	world.log << "end"
	shutdown()
