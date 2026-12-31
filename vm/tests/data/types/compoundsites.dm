// One site of o.v op= x, o.v++, o?.v, initial(o.v) and &o.v that receivers of many types go through, and one site of o.name
// and the like that frozen appearances and entries of overlays go through between ordinary objects.
world
	maxx = 3
	maxy = 3
/proc/say(t)
	world.log << t
/proc/show(v)
	if(isnull(v)) return "null"
	if(istype(v, /list)) return "list([length(v)])"
	if(isnum(v)) return "[v]"
	if(istext(v)) return "'[v]'"
	if(ispath(v)) return "path [v]"
	if(istype(v, /datum))
		var/datum/d = v
		return "a [d.type]"
	return "[v]"
/datum/a
	var/v = 1
	var/w = 5
/datum/a/k
	v = 10
/datum/a/s
	var/x1 = 3
/datum/b
	var/q = 1
	var/w = 7
	var/v = 100
/datum/st
	var/static/v = 1000
	var/w = 1
/datum/st/sub
/datum/gl
	var/w = 9
	var/global/v = 5000
/datum/no
/obj/o
	var/v = 20
	var/w = 1
	name = "an o"
	icon_state = "ist"
/obj/o/p
	v = 30
/mob/m
	var/v = 40
	name = "an m"
	icon_state = "mst"
/turf/t1
	var/v = 50
/turf/t2
	var/z1
	var/v = 60

/proc/plus(datum/a/o)
	o.v += 2
	return o.v
/proc/inc(datum/a/o)
	. = o.v++
	. = "[.] [++o.v] [o.v--] [--o.v]"
/proc/logic(datum/a/o)
	o.v ||= 77
	. = "[o.v]"
	o.v &&= 0
	. += " [o.v]"
	o.v |= 6
	. += " [o.v]"
	o.v <<= 2
	. += " [o.v]"
	o.v ^= 1
	. += " [o.v]"
/proc/nullit(datum/a/o)
	o.v = null
	o.v += "txt"
	. = "[o.v]"
	o.v = list()
	o.v += 5
	o.v |= 6
	. += " [length(o.v)] [o.v[1]]"
	o.v[1] += 4
	. += " [o.v[1]]"
	o.v = 3
/proc/local_plus(datum/a/o)
	var/datum/a/l = o
	l.v += l.w
	l.w = l.v - l.w
	return "[l.v] [l.w]"
/proc/safe(datum/a/o)
	return show(o?.v)
/proc/isit(datum/a/o)
	return "[issaved(o.v)] [show(initial(o.v))]"
/proc/swp(datum/a/o)
	var/datum/a/k = new /datum/a/k
	k.v = o.v
	o.v = "swapped"
	. = "[show(k.v)] [show(o.v)]"
	o.v = k.v
/proc/ptr(datum/a/o)
	var/p = &o.v
	*p = 12
	o.v = o.v + 1
	*p = *p + 1
	return "[o.v] [*p]"
/proc/varsy(datum/a/o)
	o.vars["v"] = 8
	o.v += 1
	return "[o.vars["v"]] [o.v]"

/proc/g_name(atom/o)
	return o.name
/proc/g_icon_state(atom/o)
	return o.icon_state
/proc/g_color(atom/o)
	return o.color
/proc/g_layer(atom/o)
	return o.layer
/proc/g_type(datum/o)
	return o.type
/proc/g_x(atom/o)
	return o.x
/proc/g_loc(atom/o)
	return o.loc
/proc/g_len(list/o)
	return o.len
/proc/g_index(regex/o)
	return o.index
/proc/g_a(matrix/o)
	return o.a
/proc/g_v(datum/a/o)
	return o.v
/proc/g_file(sound/o)
	return o.file
/proc/g_tag(datum/o)
	return o.tag
/proc/p_name(atom/o)
	o.name += "+"
	return o.name
/proc/p_layer(atom/o)
	o.layer += 0.5
	o.layer++
	return o.layer
/proc/p_alpha(atom/o)
	. = o.alpha--
	. = "[.] [o.alpha]"
/proc/p_a(matrix/o)
	o.a *= 2
	return o.a
/proc/p_v(datum/a/o)
	o.v -= 1
	return o.v

/proc/ask(site, o, l)
	try
		say("  [l]: [show(call(site)(o))]")
	catch(var/exception/e)
		say("  [l]: ERROR [e.name]")

/world/New()
	..()
	var/turf/t1/ta = new(locate(1,1,1))
	var/turf/t2/tb = new(locate(2,1,1))
	var/obj/o/o = new(ta)
	var/obj/o/p/p = new(tb)
	var/mob/m/m = new(tb)
	var/list/all = list(new /datum/a, new /datum/a/k, new /datum/a/s, new /datum/b, new /datum/st, new /datum/st/sub, new /datum/gl, new /datum/no, o, p, m, ta, tb, list(1), null, "text", 5, /datum/a)
	for(var/pass in 1 to 2)
		for(var/site in list(/proc/plus, /proc/inc, /proc/logic, /proc/nullit, /proc/local_plus, /proc/safe, /proc/isit, /proc/swp, /proc/ptr, /proc/varsy))
			say("[pass] [site]")
			for(var/n in 1 to length(all))
				if((site == /proc/isit && (n == 8 || n == 18)) || (site == /proc/varsy && n == 14)) continue
				ask(site, all[n], n)
	var/image/i = image(null, o, "ims", 4)
	i.name = "an i"
	var/mutable_appearance/ma = new(o)
	ma.name = "a ma"
	o.overlays += i
	o.overlays += ma
	p.color = "red"
	var/regex/re = regex("b", "g")
	re.Find("abab")
	var/list/things = list("o" = o, "o look" = o.appearance, "m" = m, "m look" = m.appearance, "image" = i, "i look" = i.appearance, "ma" = ma, "ma look" = ma.appearance,
		"overlay 1" = o.overlays[1], "overlay 2" = o.overlays[2], "p" = p, "regex" = re, "matrix" = matrix(1,2,3,4,5,6), "null" = null, "turf" = ta, "list" = list(1), "text" = "text", "a" = new /datum/a)
	for(var/pass in 1 to 2)
		for(var/site in list(/proc/g_name, /proc/g_icon_state, /proc/g_color, /proc/g_layer, /proc/g_type, /proc/g_x, /proc/g_loc, /proc/g_len, /proc/g_index, /proc/g_a, /proc/g_v, /proc/g_file, /proc/g_tag, /proc/p_name, /proc/p_layer, /proc/p_alpha, /proc/p_a, /proc/p_v))
			say("[pass] [site]")
			for(var/k in things)
				if(site == /proc/g_loc && k == "ma") continue
				ask(site, things[k], k)
	del(world)
