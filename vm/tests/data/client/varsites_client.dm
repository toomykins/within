

world
	maxx = 3
	maxy = 3
	maxz = 1
	mob = /mob/p
/world/New()
	..()

/datum/base
	var/v = "datum v"
	var/color = "a color"
	var/dir = 7
	var/pixel_x = 1.5
	var/mob = "no mob"
	var/view = "a view"
	var/screen = "a screen"
	var/other = "datum other"
/datum/base/proc/act(a, b)
	return "datum act [a] [b]"
/client
	var/v = "client v"
	var/static/other = "client static"
/client/proc/act(a, b)
	return "client act [a] [b] [v] [src.v]"
/mob/p
	var/v = "mob v"
	var/other = "mob other"
/mob/p/proc/act(a, b)
	return "mob act [a] [b]"

/proc/show(v)
	if(isnull(v)) return "null"
	if(islist(v)) return "list([length(v)])"
	if(ismob(v)) return "a mob"
	return "[v]"
/proc/get_v(datum/base/o)
	return o.v
/proc/get_other(datum/base/o)
	return o.other
/proc/get_color(datum/base/o)
	return o.color
/proc/read_dir(datum/base/o)
	return o.dir
/proc/get_pixel_x(datum/base/o)
	return o.pixel_x
/proc/get_mob(datum/base/o)
	return o.mob
/proc/read_view(datum/base/o)
	return o.view
/proc/get_screen(datum/base/o)
	return o.screen
/proc/get_type(datum/o)
	return o.type
/proc/get_loc(atom/o)
	return o.loc
/proc/get_ckey(mob/o)
	return length(o.ckey) > 0
/proc/set_v(datum/base/o, x)
	o.v = x
/proc/set_other(datum/base/o, x)
	o.other = x
/proc/set_color(datum/base/o, x)
	o.color = x
/proc/set_dir(datum/base/o, x)
	o.dir = x
/proc/set_pixel_x(datum/base/o, x)
	o.pixel_x = x
/proc/set_screen(datum/base/o, x)
	o.screen = x
/proc/act(datum/base/o)
	return o.act(1, 2)

/proc/ask(name, site, o)
	try
		world.log << "[name]: [show(call(site)(o))]"
	catch(var/exception/e)
		world.log << "[name]: ERROR [e.name]"
/proc/tell(name, site, reader, o, x)
	try
		call(site)(o, x)
		world.log << "[name] = [show(x)]: [show(call(reader)(o))]"
	catch(var/exception/e)
		world.log << "[name] = [show(x)]: ERROR [e.name]"

/client/New()
	. = ..()
	var/datum/base/d = new
	var/list/names = list("datum", "client", "mob", "datum", "client")
	var/list/all = list(d, src, mob, d, src)
	for(var/pass in 1 to 2)
		for(var/r in list(/proc/get_v, /proc/get_other, /proc/get_color, /proc/read_dir, /proc/get_pixel_x, /proc/get_mob,
				/proc/read_view, /proc/get_screen, /proc/get_type, /proc/get_loc, /proc/get_ckey, /proc/act))
			world.log << "[r]"
			for(var/n in 1 to length(all))
				ask(names[n], r, all[n])
	var/list/writes = list(/proc/set_v = /proc/get_v, /proc/set_other = /proc/get_other, /proc/set_color = /proc/get_color,
		/proc/set_dir = /proc/read_dir, /proc/set_pixel_x = /proc/get_pixel_x, /proc/set_screen = /proc/get_screen)
	for(var/w in writes)
		world.log << "[w]"
		for(var/x in list(2, null))
			for(var/n in 1 to length(all))
				if(names[n] != "datum" && (w == /proc/set_color || w == /proc/set_pixel_x)) continue
				if(names[n] == "client" && w == /proc/set_dir && isnull(x)) continue
				tell(names[n], w, writes[w], all[n], x)
	world.log << "end"
