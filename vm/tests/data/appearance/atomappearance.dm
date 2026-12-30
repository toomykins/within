/obj/o
	icon_state = "base"
	name = "thing"
	layer = 4

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/world/New()
	var/obj/o/o = new
	o.dir = 4
	o.pixel_x = 3
	var/a = o.appearance
	show("truthy", a ? "yes" : "no")
	show("isnull", isnull(a))
	show("type", a:type)
	show("icon_state", a:icon_state)
	show("name", a:name)
	show("layer", a:layer)
	show("dir", a:dir)
	show("pixel_x", a:pixel_x)
	show("islist", islist(a))
	var/list/L = list(a)
	show("list-len", length(L))
	o.icon_state = "changed"
	show("snapshot", a:icon_state)
	show("later", o.appearance:icon_state)
	var/list/M = list(a, 0, null, "", "x")
	var/n = 0
	for(var/e in M)
		if(!e)
			n++
	show("falsy-count", n)
	var/obj/o/p = new
	p.overlays += a
	show("ov-len", length(p.overlays))
	show("ov-first-type", p.overlays[1]:type)
	del(src)
