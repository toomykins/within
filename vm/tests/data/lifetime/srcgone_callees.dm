// A src deleted by a callee that then sleeps; ids in use again; loops of catch blocks.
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
/world
	maxx = 2
	maxy = 1
	maxz = 1
/proc/one()
	return 1
/proc/kill(o)
	del(o)
	return "killed"
/obj/box
/obj/b2
	Del()
		W("b2 del")
		..()
/obj/in1
	proc/f()
		. = "f."
		del(loc)
		W("f on1")
		one()
		W("f on2")
	proc/g()
		. = "g."
		sleep(3)
		W("BAD g")
/obj/in1/d
	Del()
		W("in1 del")
		..()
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
	proc/nap2(n)
		. = "nap2."
		sleep(n)
		W("nap2 went on")
		. = nap(n)
		W("nap2 went on 2 [.]")
		sleep(n)
		W("nap2 went on 3")
		return "napped2"
	proc/mid()
		. = "mid."
		. = Y.nap(3)
		W("mid went on [N(src)] [n]")
	proc/mid2()
		. = "mid."
		. = Y.nap2(1)
		W("mid2 went on")
	proc/killnap(o, n)
		. = "kn."
		del(o)
		sleep(n)
		W("killnap went on")
		return "kn ends"
	proc/r1()
		. = "r1."
		. = Y.killnap(src, 3)
		W("r1 went on")
	proc/r2()
		. = "r2."
		. = own()
		W("r2 went on [.]")
	proc/own()
		. = "own."
		Y.killnap(src, 3)
		W("own went on")
	proc/r3()
		. = "r3."
		Y.r3b(src)
		W("r3 went on")
	proc/r3b(o)
		. = "r3b."
		one()
		killnap(o, 2)
		W("r3b went on")
		sleep(2)
		W("r3b went on 2")
	proc/r4()
		set waitfor = 0
		. = "r4."
		Y.killnap(src, 3)
		W("r4 went on")
	proc/r5()
		. = "r5."
		try
			Y.killnap(src, 3)
			W("r5 went on")
		catch(var/e)
			W("caught")
	proc/r6()
		. = "r6."
		try
			try
				Y.thr(src)
			catch(var/e)
				W("caught [e]")
				throw "two"
		catch(var/f)
			W("caught [f]")
			one()
			W("on")
		W("after")
	proc/thr(o)
		sleep(2)
		throw "one"
	proc/r7()
		. = "r7."
		var/datum/nd/z = new
		z = null
		W("on1")
		sleep(3)
		W("on2")
	proc/r8()
		. = "r8."
		sleep(1)
		var/datum/nd/z = new
		z = null
		W("on1")
		sleep(3)
		W("on2")
	proc/r9()
		. = "r9."
		sleep(1)
		var/datum/nd/z = new
		z = null
		W("on1")
		Y.nap2(1)
		W("on2")
	proc/r10()
		. = "r10."
		sleep(1)
		Y.killnap(src, 3)
		W("on2")
	proc/r11(n)
		. = "r11.[n]"
		if(n) r11(n - 1)
		else
			sleep(1)
			Y.killnap(src, 3)
		W("on2")
	proc/r12()
		. = "r12."
		var/datum/nd/z = new
		z = null
		. = Y.r12b()
		W("on2")
	proc/r12b()
		return 5
	proc/r13()
		. = "r13."
		var/datum/nd/z = new
		z = null
		. = "r13 later"
		var/datum/x/q = new
		W("r13 on [N(q)] [N(src)]")
		one()
		W("r13 on2")
	proc/r14()
		. = "r14."
		return Y.killnap(src, 3)
	proc/r15()
		return own()
	proc/two(o)
		. = "two."
		sleep(2)
		W("two went on")
/proc/Z(t)
	world.log << "[t]"
	X = new
	Y = new
	Y.n = "y"
/proc/runs(p, a)
	P(p, call(X, p)(a))
/proc/many()
	. = list()
	for(var/i in 1 to 5)
		var/datum/x/q = new
		q.n = "new[i]"
		. += q
/world/New()
	..()
	var/list/hold
	for(var/p in list("mid", "nap", "nap2"))
		Z("[p], ids used again")
		spawn() P(p, call(X, p)(3))
		sleep(1); del(X); hold = many(); W("deleted"); sleep(8); hold = null
	Z("bottom, ids used again")
	spawn() X.mid()
	sleep(1); del(X); hold = many(); W("deleted"); sleep(8); hold = null
	Z("mid2")
	spawn() P("mid2", X.mid2())
	sleep(1.5); del(X); W("deleted"); sleep(6)
	for(var/k in list(/obj/in1, /obj/in1/d))
		Z("box [k]")
		var/obj/box/b = new
		var/obj/in1/o = new k(b)
		P("f", o.f())
		b = new
		o = new k(b)
		spawn() P("g", o.g())
		sleep(1)
		del(b)
		W("deleted")
		sleep(5)
		b = new /obj/b2
		o = new k(b)
		P("f", o.f())
	for(var/p in list("r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"))
		Z(p)
		spawn(0)
			W("ready")
		spawn(1)
			W("tick")
			if(p == "r6") del(X)
		P(p, call(X, p)(2))
		sleep(6)
		Z("[p] in spawn")
		spawn() 
			spawn(0) W("ready")
			P(p, call(X, p)(2))
			sleep(0)
			W("after")
		if(p == "r6") spawn(1) del(X)
		sleep(6)
	Z("deleted twice in one wait")
	spawn()
		P("two", X.two())
		var/datum/x/A = Y
		P("two", A.two())
	sleep(1); del(X); del(Y); W("deleted"); sleep(5)
	world.log << "end"
	shutdown()
