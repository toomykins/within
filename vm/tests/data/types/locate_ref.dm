/datum/app
/obj/o
/mob/m

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "found [v:type]"]"

/proc/same(label, v, want)
	world.log << "[label]: [v == want ? "same" : "different"]"

/world/New()
	..()
	var/datum/app/a = new
	var/datum/app/b = new
	var/obj/o/ob = new
	var/mob/m/mo = new
	var/image/im = new
	var/list/L = list(a, ob, mo)
	var/list/Lst = list(1, 2)
	var/ra = "\ref[a]"
	var/rb = "\ref[b]"
	var/ro = "\ref[ob]"
	var/rm = "\ref[mo]"
	var/ri = "\ref[im]"
	var/rl = "\ref[Lst]"
	world.log << "tag: [copytext(ra, 1, 5)] [copytext(ro, 1, 5)] [copytext(rm, 1, 5)] [copytext(rl, 1, 5)]"
	show("datum", locate(ra))
	show("datum in L", locate(ra) in L)
	same("datum in L is a", locate(ra) in L, a)
	show("datum not in L", locate(rb) in L)
	show("datum alone", locate(rb))
	same("datum alone is b", locate(rb), b)
	show("obj", locate(ro))
	show("obj in L", locate(ro) in L)
	show("mob in L", locate(rm) in L)
	show("mob not in L2", locate(rm) in list(a))
	show("image", locate(ri))
	world.log << "list: [islist(locate(rl))]"
	show("bracketed", locate("[ra]"))
	show("datum in empty", locate(ra) in list())
	show("datum in obj", locate(ra) in ob)
	show("junk", locate("0x21ffffff"))
	show("typed in L", locate(/datum/app) in L)
	b = null
	show("freed", locate(rb))
	del(ob)
	show("deleted obj", locate(ro))
	shutdown()
