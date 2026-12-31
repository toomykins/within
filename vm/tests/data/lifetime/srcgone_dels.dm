// A src deleted in the Del() of what is deleted.
/proc/L(t)
	world.log << "  [world.time] [t]"
/proc/S(v)
	return isnull(v) ? "null" : "[v]"
#define W(t) world.log << "  [world.time] [t]"
#define N(v) (isnull(v) ? "null" : "[v]")
/datum/t
	var/n
	New(n)
		src.n = n
	Del()
		W("release [n]")
		..()
/proc/P(t, r)
	L("[t] returned [S(r)]")
/world/Error(exception/e)
	W("ERROR [e.name] line [e.line]")
	for(var/l in splittext(e.desc, "\n")) if(!findtext(l, "source file")) W("| [l]")
var/datum/x/X
/datum/kd
	Del()
		if(X) del(X)
		..()
/datum/kn
	Del()
		if(X) del(X)
/datum/d
	Del()
		..()
/datum/n
	Del()
		return
/datum/p
/obj/box
/obj/box/d
	Del()
		..()
/obj/kd
	Del()
		if(X) del(X)
		..()
/datum/h
	var/v
/proc/killer(o)
	del(o)
/datum/x
	proc/m1()
		var/datum/kd/z = new
		del(z)
		W("on [N(z)]")
	proc/m2()
		var/datum/kn/z = new
		del(z)
		W("on [N(z)]")
	proc/m3()
		del(new /datum/kd)
		W("on")
	proc/m4()
		var/datum/d/q = new
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/m5()
		var/datum/p/q = new
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/m6()
		var/datum/d/q = new
		var/datum/kd/z = new
		z = null
		W("F")
		q = null
		W("on")
	proc/m7()
		var/datum/n/q = new
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on [N(q)]")
	proc/m8()
		var/list/q = list(new /datum/d)
		var/datum/kd/z = new
		z = null
		W("F")
		q -= q[1]
		W("on")
		q += 5
		W("on")
	proc/m9()
		var/obj/box/b = new
		new /obj/kd(b)
		del(b)
		W("on [N(b)]")
	proc/m10()
		var/obj/box/d/b = new
		new /obj/kd(b)
		del(b)
		W("on [N(b)]")
	proc/m11()
		var/datum/h/h = new
		h.v = new /datum/kd
		del(h)
		W("on [N(h)]")
	proc/m12()
		var/datum/h/h = new
		h.v = new /datum/kd
		h = null
		W("on [N(h)]")
	proc/m13()
		var/obj/box/b = new
		b.name = "z"
		var/obj/kd/k = new(b)
		b = null
		k.loc = null
		k = null
		W("on")
	proc/m14()
		var/list/l = list(new /datum/kd)
		var/datum/h/h = new
		h.v = l
		l = null
		del(h)
		W("on")
	proc/m15()
		var/datum/kd/z = new
		var/list/l = list(z)
		z = null
		del(l[1])
		W("on")
	proc/m16()
		var/datum/n/q = new
		var/datum/d/r = new
		var/datum/kd/z = new
		z = null
		q = null
		W("F")
		var/a = r
		r = null
		del(a)
		W("on [N(q)]")
	proc/m17()
		var/datum/kn/z = new
		del(z)
		W("F")
		del(z)
		W("on [N(z)]")
/world/New()
	..()
	for(var/i in 1 to 17)
		world.log << "m[i]"
		X = new
		call(X, "m[i]")()
		sleep(1)
	world.log << "end"
	shutdown()
