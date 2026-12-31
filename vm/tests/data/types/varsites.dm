// One access site that meets receivers of many types: what it finds must be the var of the value at hand.
world
	maxx = 3
	maxy = 3
	maxz = 1

/proc/say(t)
	world.log << t

/proc/show(v)
	if(isnull(v)) return "null"
	if(islist(v)) return "list([length(v)])"
	if(isnum(v)) return "[v]"
	if(istext(v)) return "'[v]'"
	if(istype(v, /matrix))
		var/matrix/m = v
		return "matrix([m.a],[m.b],[m.c],[m.d],[m.e],[m.f])"
	if(ispath(v)) return "path [v]"
	if(isturf(v))
		var/turf/t = v
		return "turf [t.type]"
	if(isarea(v)) return "area"
	if(istype(v, /datum))
		var/datum/d = v
		return "a [d.type]"
	return "[v]"

// ---- the types ----

/datum/base
	var/v = 1
/datum/base/plain
/datum/base/plain/deeper
/datum/base/again
	v = "again"
/datum/base/again/twice
	v = null
// one and two hold the same place in two siblings
/datum/base/one
	var/one = 11
/datum/base/two
	var/two = 22
/datum/base/three
	var/filler = 0
	var/one = 33

/datum/other
	var/a = "a"
	var/b = "b"
	var/v = "other v"
	var/one = "other one"
/datum/shared
	var/static/v = "static v"
	var/one = 44
/datum/shared/sub
/datum/sharedone
	var/v = 5
	var/static/one = "static one"
/datum/sharedone/sub
	v = 6
/datum/shareglobal
	var/global/v = "global v"
/datum/without

// a datum whose vars are called what an atom's are
/datum/likeatom
	var/loc = "a loc"
	var/x = "an x"
	var/y = 0
	var/color = "a color"
	var/transform = "a transform"
	var/overlays = "some overlays"
	var/underlays
	var/contents = "contents"
	var/appearance = "an appearance"
	var/group = "a group"
	var/verbs = "verbs"
	var/filters = "filters"
	var/vis_contents
	var/key = "a key"
	var/dir = 3
	var/alpha = 1000
	var/icon = 5
	var/pixel_x = 1.5
	var/len = "a len"
	var/density = "dense"
	var/desc = 8
	var/name = 9

/obj/thing
	var/v = "obj v"
	var/one = "obj one"
	color = "#ff0000"
/obj/thing/sub
	v = "obj sub v"
	overlays = list()
/obj/shared
	var/static/v = "obj static v"
/mob/thing
	var/v = "mob v"
/area
	var/v = "area v"
/turf
	var/v = "turf v"
/turf/one
	v = "turf one v"
	var/one = "turf one"
/turf/two
	var/two = "turf two"
	var/one = "turf two one"
/turf/shared
	var/static/one = "turf static one"

/image/thing
	var/v = "image v"

// ---- the sites ----

/proc/get_v(datum/base/o)
	return o.v
/proc/get_one(datum/base/one/o)
	return o.one
/proc/get_two(datum/base/two/o)
	return o.two
/proc/get_loc(atom/o)
	return o.loc
/proc/get_x(atom/o)
	return o.x
/proc/get_y(atom/o)
	return o.y
/proc/get_color(atom/o)
	return o.color
/proc/get_transform(atom/o)
	return o.transform
/proc/get_overlays(atom/o)
	return o.overlays
/proc/get_underlays(atom/o)
	return o.underlays
/proc/get_contents(atom/o)
	return o.contents
/proc/get_vis(atom/movable/o)
	return o.vis_contents
/proc/get_filters(atom/o)
	return o.filters
/proc/get_group(mob/o)
	return o.group
/proc/get_type(datum/o)
	return o.type
/proc/get_parent_type(datum/o)
	return o.parent_type
/proc/read_dir(atom/o)
	return o.dir
/proc/get_alpha(atom/o)
	return o.alpha
/proc/get_icon(atom/o)
	return o.icon
/proc/get_pixel_x(atom/o)
	return o.pixel_x
/proc/get_len(list/o)
	return o.len
/proc/get_density(atom/o)
	return o.density
/proc/get_name(atom/o)
	return o.name
/proc/get_desc(atom/o)
	return o.desc
/proc/get_tag(datum/o)
	return o.tag

/proc/set_v(datum/base/o, x)
	o.v = x
/proc/set_one(datum/base/one/o, x)
	o.one = x
/proc/set_two(datum/base/two/o, x)
	o.two = x
/proc/set_color(atom/o, x)
	o.color = x
/proc/set_transform(atom/o, x)
	o.transform = x
/proc/set_overlays(atom/o, x)
	o.overlays = x
/proc/set_dir(atom/o, x)
	o.dir = x
/proc/set_alpha(atom/o, x)
	o.alpha = x
/proc/set_pixel_x(atom/o, x)
	o.pixel_x = x
/proc/set_density(atom/o, x)
	o.density = x
/proc/set_name(atom/o, x)
	o.name = x
/proc/set_desc(atom/o, x)
	o.desc = x
/proc/set_tag(datum/o, x)
	o.tag = x
/proc/set_loc(atom/movable/o, x)
	o.loc = x
/proc/set_x(atom/movable/o, x)
	o.x = x
/proc/set_len(list/o, x)
	o.len = x
/proc/set_step_x(atom/movable/o, x)
	o.step_x = x
/proc/get_step_x(atom/movable/o)
	return o.step_x

// the same through src, and through a bare name in a proc several types share
/datum/base/proc/mine()
	return v
/datum/base/proc/mine_src()
	return src.v
/datum/base/proc/put(x)
	v = x
/datum/base/proc/put_src(x)
	src.v = x
/atom/proc/where()
	return "[show(loc)] [src.x],[y] [show(src.color)] [show(src.type)]"

// a chain: the holder's own var, then the held one's
/datum/holder
	var/datum/base/held
	var/other = 1
/datum/holder/sub
	var/more
/proc/through(datum/holder/h)
	return h.held.v
/proc/put_through(datum/holder/h, x)
	h.held.v = x

/proc/label(o)
	if(isnull(o)) return "null"
	if(istext(o)) return "text"
	if(isnum(o)) return "number"
	if(ispath(o)) return "path"
	if(istype(o, /list)) return "list"
	if(o == world) return "world"
	var/datum/d = o
	return "[d.type]"

/proc/ask(site, o)
	try
		say("  [label(o)]: [show(call(site)(o))]")
	catch(var/exception/e)
		say("  [label(o)]: ERROR [e.name]")
/proc/tell(site, reader, o, x)
	try
		call(site)(o, x)
		say("  [label(o)] = [show(x)]: [show(call(reader)(o))]")
	catch(var/exception/e)
		say("  [label(o)] = [show(x)]: ERROR [e.name]")

/world/New()
	..()
	var/turf/here = locate(1, 1, 1)
	var/turf/there = locate(2, 1, 1)
	var/turf/shared = new /turf/shared(locate(3, 3, 1))
	var/obj/thing/thing = new(here)
	var/obj/thing/sub/thing2 = new(thing)
	var/obj/shared/thing3 = new(there)
	var/mob/thing/m = new(there)
	var/image/thing/i = new
	var/mutable_appearance/ma = new
	var/list/all = list(new /datum/base, new /datum/base/plain, new /datum/base/plain/deeper, new /datum/base/again,
		new /datum/base/again/twice, new /datum/base/one, new /datum/base/two, new /datum/base/three, new /datum/other,
		new /datum/shared, new /datum/shared/sub, new /datum/sharedone, new /datum/sharedone/sub, new /datum/shareglobal,
		new /datum/without, new /datum/likeatom, thing, thing2, thing3, m, i, ma, here, shared, here.loc,
		list(1, 2), null, "text", 7, world)
	var/list/movables = list(thing, thing2, thing3, m)
	var/list/paths = list(/datum/base, /datum/base/again, /datum/without)
	var/list/readers = list(/proc/get_v, /proc/get_one, /proc/get_two, /proc/get_loc, /proc/get_x, /proc/get_y,
		/proc/get_color, /proc/get_transform, /proc/get_overlays, /proc/get_underlays, /proc/get_contents, /proc/get_vis,
		/proc/get_filters, /proc/get_type, /proc/get_parent_type, /proc/read_dir, /proc/get_alpha, /proc/get_icon,
		/proc/get_pixel_x, /proc/get_len, /proc/get_density, /proc/get_name, /proc/get_desc, /proc/get_tag)
	for(var/pass in 1 to 2)
		for(var/r in readers)
			say("pass [pass] [r]")
			for(var/o in all)
				if(r == /proc/get_vis && isarea(o)) continue
				ask(r, o)
		for(var/r in list(/proc/get_v, /proc/get_one, /proc/get_two, /proc/get_type, /proc/get_parent_type, /proc/get_tag))
			for(var/o in paths)
				ask(r, o)
		for(var/o in movables)
			ask(/proc/get_step_x, o)
	say("group")
	ask(/proc/get_group, m)
	ask(/proc/get_group, all[16])

	say("writes")
	var/list/writes = list(/proc/set_v = /proc/get_v, /proc/set_one = /proc/get_one, /proc/set_two = /proc/get_two,
		/proc/set_color = /proc/get_color, /proc/set_dir = /proc/read_dir, /proc/set_alpha = /proc/get_alpha,
		/proc/set_pixel_x = /proc/get_pixel_x, /proc/set_density = /proc/get_density, /proc/set_name = /proc/get_name,
		/proc/set_desc = /proc/get_desc, /proc/set_overlays = /proc/get_overlays, /proc/set_transform = /proc/get_transform)
	for(var/w in writes)
		for(var/x in list(2.5, "txt", null, 300))
			if(w == /proc/set_color && isnum(x)) continue
			if(w == /proc/set_overlays && istext(x)) continue
			say("[w]")
			for(var/o in all)
				if(o == world) continue
				tell(w, writes[w], o, x)
	for(var/x in list(2.5, "txt", null, 300))
		for(var/o in movables)
			tell(/proc/set_step_x, /proc/get_step_x, o, x)
	say("tags")
	for(var/o in list(all[1], thing, here))
		tell(/proc/set_tag, /proc/get_tag, o, "marked")
		say("  located [show(locate("marked"))]")
		tell(/proc/set_tag, /proc/get_tag, o, null)
		say("  located [show(locate("marked"))]")
	say("places")
	for(var/o in list(all[16], thing, m))
		tell(/proc/set_loc, /proc/get_loc, o, there)
		tell(/proc/set_x, /proc/get_x, o, 3)
		tell(/proc/set_loc, /proc/get_loc, o, null)
	tell(/proc/set_len, /proc/get_len, all[26], 5)
	tell(/proc/set_len, /proc/get_len, all[16], 5)

	say("statics are one cell")
	set_v(all[10], "changed")
	say("[show(get_v(all[10]))] [show(get_v(all[11]))] [show(get_v(all[1]))]")

	say("through src")
	for(var/pass in 1 to 2)
		for(var/n in 1 to 8)
			var/datum/base/b = all[n]
			b.put(n * pass)
			say("  [b.type] [show(b.mine())] [show(b.mine_src())]")
			b.put_src("[n]")
			say("  [b.type] [show(b.mine())] [show(b.mine_src())]")
	for(var/atom/a in list(thing, m, here, here.loc, there))
		say("  [a.where()]")

	say("a turf made another in place")
	var/turf/t = locate(2, 2, 1)
	for(var/path in list(/turf/one, /turf/two, /turf, /turf/shared, /turf/two, /turf/one))
		new path(t)
		ask(/proc/get_v, t)
		ask(/proc/get_one, t)
		ask(/proc/get_two, t)
		ask(/proc/get_type, t)
		tell(/proc/set_v, /proc/get_v, t, "kept?")
		tell(/proc/set_one, /proc/get_one, t, "kept too?")

	say("through a holder")
	var/datum/holder/h1 = new
	var/datum/holder/sub/h2 = new
	for(var/n in list(1, 4, 6, 9, 10, 15, 17, 26, 27))
		h1.held = all[n]
		h2.held = all[n]
		ask(/proc/through, h1)
		ask(/proc/through, h2)
		tell(/proc/put_through, /proc/through, h2, n)
	ask(/proc/through, null)
	ask(/proc/through, all[1])

	say("world")
	var/before = world.time
	say("[world.time == before] [world.tick_lag] [world.maxx] [isnum(world.tick_usage)] [world.icon_size]")
	world.tick_lag = 0.5
	say("[world.tick_lag] [world.fps]")
	del(world)
