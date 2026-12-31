// A src deleted with what it is in, and by the Del() of something let go of.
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
var/datum/x/Y
/proc/one()
	return 1
/proc/kill(o)
	del(o)
	return "killed"
/obj/box
/obj/in1
	var/id = 1
	proc/f1()
		del(loc)
		W("f1 loc [N(loc)] src [N(src)]")
	proc/f2()
		kill(loc)
		W("f2 loc [N(loc)] src [N(src)]")
	proc/f3()
		outer(loc)
		W("f3 loc [N(loc)] src [N(src)]")
	proc/f4()
		var/b = loc
		sleep(1)
		del(b)
		W("f4 loc [N(loc)] src [N(src)]")
	proc/f5()
		usr = src
		outer(loc)
		W("f5 loc [N(loc)] src [N(src)]")
	Del()
		W("in1 del [id]")
		..()
/proc/outer(b)
	W("outer usr [N(usr)]")
	kill(b)
	W("outer usr [N(usr)]")
/proc/viausr(o, b)
	usr = o
	del(b)
	W("viausr [N(usr)] [N(o)]")
/proc/holder(o, b)
	del(b)
	W("holder [N(o)]")
/datum/nd
	Del()
		if(X) del(X)
		..()
/datum/x
	var/n = "x"
	proc/nap(n)
		. = "nap."
		sleep(n)
		W("nap went on")
		return "napped"
	proc/fr()
		. = "fr."
		var/datum/nd/z = new
		z = null
		W("on1")
		Y.nap(2)
		W("on2")
	proc/up()
		. = "up."
		var/r = X.fr()
		W("up got [r]")
	proc/up2()
		. = "up2."
		sleep(1)
		var/r = X.fr()
		W("up2 got [r]")
	proc/res()
		. = "res."
		sleep(1)
		var/datum/nd/z = new
		z = null
		W("on1")
		Y.nap(2)
		W("on2")
	proc/res2()
		. = "res2."
		sleep(1)
		fr()
		W("on3")
	proc/ct()
		. = "ct."
		try
			Y.thr(2)
		catch(var/e)
			W("caught [e]")
			Y.nap(2)
			W("on")
	proc/ct2()
		. = "ct2."
		try
			Y.killthr(src)
		catch(var/e)
			W("caught [e]")
			Y.nap(2)
			W("on")
	proc/thr(n)
		sleep(n)
		throw "one"
	proc/killthr(o)
		del(o)
		throw "one"
	proc/nw()
		set waitfor = 0
		. = "nw."
		var/datum/nd/z = new
		z = null
		W("on1")
		Y.nap(2)
		W("on2")
	proc/frnw()
		. = "frnw."
		var/datum/nd/z = new
		z = null
		Y.nnw(2)
		W("on2")
	proc/nnw(n)
		set waitfor = 0
		. = "nnw."
		sleep(n)
		W("nnw went on")
	proc/fr3()
		. = "fr3."
		var/datum/nd/z = new
		z = null
		Y.deep(2)
		W("on2")
	proc/deep(n)
		. = "deep."
		nap(n)
		W("deep went on")
	proc/m1()
		. = "m1."
		Y.m1b(src)
		W("on2")
	proc/m1b(o)
		. = "m1b."
		var/datum/nd/z = new
		z = null
		W("m1b src [N(src)] o [N(o)]")
		nap(2)
		W("m1b went on")
/proc/Z(t)
	world.log << "[t]"
	X = new
	Y = new
	Y.n = "y"
/world/New()
	..()
	for(var/p in list("f1", "f2", "f3", "f4", "f5"))
		Z(p)
		var/obj/box/b = new
		var/obj/in1/o = new(b)
		var/obj/in1/o2 = new(b)
		o2.id = 2
		call(o, p)()
		W("o [N(o)] o2 [N(o2)] b [N(b)]")
	Z("others")
	var/obj/box/b = new
	var/obj/in1/o = new(b)
	viausr(o, b)
	b = new
	o = new(b)
	holder(o, b)
	W("[N(o)]")
	for(var/p in list("fr", "up", "up2", "res", "res2", "ct", "ct2", "nw", "frnw", "fr3", "m1"))
		Z(p)
		spawn(0)
			W("ready")
		spawn(1)
			W("tick")
			if(p == "ct") del(X)
		P(p, call(p == "up" || p == "up2" ? Y : X, p)())
		sleep(10)
	world.log << "end"
	shutdown()
