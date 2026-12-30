/obj/a
/obj/b
/mob/a
/mob/b
/proc/show(what, list/l)
	var/s = ""
	for(var/atom/x in l) s += "[x.type][x.name] "
	world.log << "[what]: [s]"
/proc/mk(t, loc, n)
	var/atom/movable/A = new t(loc)
	A.name = "[n]"
	return A
/proc/tst(atom/holder, what)
	var/list/L = list()
	L += mk(/mob/a, holder, 1)
	L += mk(/obj/a, holder, 2)
	L += mk(/mob/b, holder, 3)
	L += mk(/obj/b, holder, 4)
	L += mk(/obj/a, holder, 5)
	show("[what] made", holder.contents)
	var/atom/movable/m = L[2]
	m.loc = null
	show("[what] out", holder.contents)
	m.loc = holder
	show("[what] back", holder.contents)
	m = L[1]
	m.Move(null)
	m.loc = null
	m.loc = holder
	show("[what] mob back", holder.contents)
	holder.contents += mk(/obj/a, null, 6)
	show("[what] +=", holder.contents)
	holder.contents.Insert(1, mk(/mob/a, null, 7))
	show("[what] insert", holder.contents)
	world.log << "1st [holder.contents[1]] last [holder.contents[holder.contents.len]] find [holder.contents.Find(L[1])] [holder.contents.Find(L[2])]"
	holder.contents -= L[4]
	show("[what] -=", holder.contents)
	var/list/c = holder.contents.Copy()
	show("[what] copy", c)
	holder.contents.Cut(1,2)
	show("[what] cut", holder.contents)
	var/list/nw = list(mk(/mob/a, null, 8), mk(/obj/a, null, 9))
	holder.contents = nw
	show("[what] =", holder.contents)
	show("locate", list(locate(/atom/movable) in holder, locate(/mob) in holder))
/world
	maxx = 3
	maxy = 1
/world/New()
	..()
	tst(locate(1,1,1), "turf")
	tst(new /obj/a(), "obj")
	tst(new /mob/a(locate(2,1,1)), "mob")
	var/area/r = locate(/area)
	show("area", r.contents)
	var/obj/o = new /obj/a(locate(3,1,1))
	o.contents += mk(/mob/a, null, "in")
	show("area", r.contents)
	var/obj/v = new
	for(var/i in 1 to 3)
		v.vis_contents += mk(/mob/a, null, "m[i]")
		v.vis_contents += mk(/obj/a, null, "o[i]")
	show("vis", v.vis_contents)
	v.overlays += /mob/a
	v.overlays += /obj/a
	world.log << "ov [v.overlays.len]"
	shutdown()
