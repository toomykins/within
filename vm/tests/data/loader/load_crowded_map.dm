// More things on the map than cells, on three levels, with vars set in the map editor.
/proc/text_of(v)
	if(islist(v))
		. = "("
		for(var/k in v)
			. += text_of(k)
			if(istext(k) && !isnull(v[k])) . += "=[text_of(v[k])]"
			. += ";"
		return . + ")"
	return isnull(v) ? "null" : "[v]"
/turf/ground
	var/depth = 1
/turf/ground/wet
	depth = 2
/tile
	parent_type = /turf
	name = "tile"
	var/depth = 9
/area/inside
	var/label = "none"
/zone
	parent_type = /area
	name = "zone"
	var/label = "zone"
/thing
	parent_type = /obj
	name = "thing"
	var/n = 5
/obj/crate
	var/n = 1
	var/kind
	var/list/items = list("a", "b" = 2)
/obj/crate/proc/open()
	return
/obj/crate/big
	n = 10
	items = list("c")
/mob/guard
	var/n = 3
	var/list/route
/proc/report(atom/a, what)
	world.log << "[what] [a.type] [a.name] at [a.x],[a.y],[a.z] in [a.loc ? a.loc.type : "nothing"]"
/turf/New()
	..()
	report(src, "turf")
/area/New()
	..()
	world.log << "area [type] [name] [src:label]"
/obj/New()
	..()
	report(src, "obj")
	if(istype(src, /obj/crate))
		var/obj/crate/c = src
		world.log << "  n=[c.n] kind=[text_of(c.kind)] items=[text_of(c.items)] icon=[text_of(c.icon)]"
	else world.log << "  n=[src:n]"
/mob/New()
	..()
	report(src, "mob")
	world.log << "  n=[src:n] route=[text_of(src:route)] dir=[dir]"
/world/New()
	..()
	world.log << "size [maxx]x[maxy]x[maxz]"
	for(var/z in 1 to maxz)
		for(var/y in 1 to maxy)
			for(var/x in 1 to maxx)
				var/turf/t = locate(x, y, z)
				var/s = ""
				for(var/obj/o in t) s += " [o.type]"
				for(var/mob/m in t) s += " [m.type]"
				world.log << "[x],[y],[z] [t.type] depth=[t:depth] [t.loc.type] [t.loc:label] under=[t.underlays.len]:[s]"
	var/obj/o = new /obj/crate{n = 77; kind = "made"}(locate(1, 1, 1))
	world.log << "[o:n] [o:kind] [text_of(o:items)]"
	o = new /obj/crate/big{items = list("x" = list(1, 2)); name = "odd"}(locate(1, 1, 2))
	world.log << "[o:n] [o.name] [text_of(o:items)]"
	var/mob/m = new /mob/guard{n = 8; route = list("w", "e")}(locate(2, 1, 2))
	world.log << "[m.type] [m:n] [text_of(m:route)]"
