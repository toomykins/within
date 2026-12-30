/datum/app
/obj/o
/mob/m
/turf/t
/area/ar

/proc/tag(label, v, text = 1)
	var/r = "\ref[v]"
	var/b = text ? "[v]" : ""
	world.log << "[label]: tag=[copytext(r, 1, 6)] bracket_tag=[copytext(b, 1, 6)] islist=[islist(v)] isloc=[isloc(v)]"

/proc/ty(label, v)
	var/t = v:type
	var/p = v:parent_type
	world.log << "[label]: type=[t] ptype=[p] istype_datum=[istype(v, /datum)] istype_atom=[istype(v, /atom)] istype_list=[istype(v, /list)] istype_image=[istype(v, /image)] istype_movable=[istype(v, /atom/movable)]"

/proc/rt(label, v)
	var/r = "\ref[v]"
	var/x = locate(r)
	world.log << "[label]: roundtrip=[x == v ? "same" : "different"] found=[isnull(x) ? "null" : "[x:type]"]"

/world/New()
	world.maxx = 1
	world.maxy = 1
	world.maxz = 1
	..()
	var/list/G = list()
	G += 1
	G += 2
	var/datum/app/a = new
	var/obj/o/ob = new
	var/mob/m/mo = new
	var/turf/t/tu = locate(1, 1, 1)
	var/area/ar/ae = locate(/area/ar)
	var/image/im = new
	var/mutable_appearance/ma = new
	var/icon/ic = new
	var/sound/so = new
	var/matrix/mx = new
	var/list/L = list(G[1] + 5, G[2] + 6)
	var/savefile/sf = new
	var/regex/rx = new("a")
	var/datum/dd = new /datum
	tag("datum", a)
	tag("bare datum", dd)
	tag("obj", ob)
	tag("mob", mo)
	tag("turf", tu)
	tag("area", ae)
	tag("image", im)
	tag("mutable_appearance", ma)
	tag("icon", ic)
	tag("sound", so)
	tag("matrix", mx)
	tag("list", L)
	tag("savefile", sf, 0)
	tag("regex", rx)
	tag("world", world, 0)
	ty("datum", a)
	ty("obj", ob)
	ty("mob", mo)
	ty("turf", tu)
	ty("area", ae)
	ty("image", im)
	ty("mutable_appearance", ma)
	ty("icon", ic)
	ty("sound", so)
	ty("matrix", mx)
	ty("list", L)
	ty("savefile", sf)
	ty("regex", rx)
	rt("datum", a)
	rt("obj", ob)
	rt("mob", mo)
	rt("turf", tu)
	rt("area", ae)
	rt("image", im)
	rt("mutable_appearance", ma)
	rt("icon", ic)
	rt("sound", so)
	rt("matrix", mx)
	rt("list", L)
	rt("savefile", sf)
	rt("regex", rx)
	var/lt = L:type
	world.log << "list type const: [lt == /list] [lt]"
	shutdown()
