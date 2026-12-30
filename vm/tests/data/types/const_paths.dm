/obj/thing
	var/v = 1
	var/w = "x"
/proc/pr1()
	return "pr1"
/obj/proc/pr2()
	return "pr2"
/obj/thing/proc/pr3()
/obj/thing/verb/vb()
/datum/holder
	var/a = /obj/thing{v = 5; w = "edited"}
	var/b = /obj/thing
	var/c
	var/d = /proc/pr1
	var/e = /obj/proc/pr2
	var/f = /obj/thing/proc/pr3
	var/g = /obj/thing/verb/vb
	var/list/l = list(/obj/thing{v = 7})
	var/h = /mob
	var/i = /mob/m{name = "mm"}
/datum/holder/sub
	b = /obj/thing{v = 6}
	c = /obj/thing{v = 8; w = ""}
	d = /obj/thing/proc/pr3
	a = null
/mob/m
/obj/user
	var/xx = /obj/thing{v = 9}
	desc = "q"
var/gl = /obj/thing{v = 11}
var/global/gp = /proc/pr1
var/const/K = /obj/thing
/proc/d(what, v)
	var/s = "[what]: [isnull(v) ? "null" : "[v]"] path=[ispath(v)] ispath(thing)=[ispath(v, /obj/thing)] eq=[v == /obj/thing]"
	if(ispath(v, /atom))
		var/atom/t = new v()
		s += " type=[t.type]"
		if(istype(t, /obj/thing))
			var/obj/thing/q = t
			s += " v=[q.v] w=[isnull(q.w) ? "null" : q.w]"
		else s += " name=[t.name]"
	world.log << s
/world/New()
	..()
	for(var/T in list(/datum/holder, /datum/holder/sub))
		var/datum/holder/h = new T
		world.log << "--- [T]"
		d("a", h.a)
		d("b", h.b)
		d("c", h.c)
		d("d", h.d)
		d("e", h.e)
		d("f", h.f)
		d("g", h.g)
		d("l", h.l[1])
		d("h", h.h)
		d("i", h.i)
		d("ia", initial(h.a))
		d("ib", initial(h.b))
		d("ic", initial(h.c))
		d("id", initial(h.d))
		world.log << "call [call(h.d)()] [call(new /obj/thing, h.e)()]"
	var/obj/user/u = new
	d("x", u.xx)
	d("gl", gl)
	d("gp", gp)
	d("K", K)
	var/datum/holder/z = /datum/holder
	d("typeinit", initial(z.a))
	shutdown()
