// A proc that runs, or has run something, when its src is deleted; with try and catch.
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
var/G
/proc/kill(o)
	del(o)
	return "killed"
/proc/one()
	return 1
/datum/x
	var/n = "x"
	var/v
	proc/nap(n)
		. = "nap."
		sleep(n)
		W("nap went on")
		return "napped"
	proc/thr(n)
		sleep(n)
		throw "ball"
	proc/catch1()
		. = "c1."
		try
			Y.thr(3)
		catch(var/e)
			W("one [e] src [N(src)]")
			W("two")
			. = "c1b"
			for(var/i in 1 to 2)
				W("three [i]")
			W("four [N(v)]")
			var/z = one()
			W("five [z]")
			sleep(1)
			W("six")
		W("after catch")
	proc/catch2()
		. = "c2."
		try
			Y.thr(3)
		catch(var/e)
			W("one [e]")
			sleep(1)
			W("two")
			one()
			W("three")
		W("after catch")
	proc/catch3()
		. = "c3."
		try
			Y.thr(3)
		catch
			W("one")
		W("after")
		spawn(1) W("spawned after [N(src)]")
		var/list/l = list(1,2,3)
		for(var/a in l) W("a [a]")
		W("then")
		return "c3 ends"
	proc/run1()
		. = "run1."
		var/a = src
		W("one")
		del(a)
		W("two [N(src)]")
		return "end"
	proc/run2()
		. = "run2."
		var/r = "[one()] [kill(src)] [one()]"
		W("two [r]")
	proc/run3()
		. = "run3."
		return kill(src)
	proc/run4()
		. = "run4."
		var/r = Y.run5(src)
		W("run4 went on [N(r)]")
	proc/run5(o)
		. = "run5."
		kill(o)
		W("run5 goes on [N(o)]")
		return "run5 ends"
	proc/run6()
		. = "run6."
		G = src
		for(var/datum/x/q in world) if(0) return
		try
			kill(src)
			W("after kill")
		catch(var/e)
			W("caught [e]")
		W("after try")
	proc/run7()
		. = "run7."
		var/a = src
		try
			del(a)
			W("after del")
		catch(var/e)
			W("caught [e]")
		W("after try")
	proc/run8()
		. = "run8."
		var/a = src
		spawn(-1)
			. = "spawn"
			del(a)
			W("spawn went on")
		W("run8 went on")
	proc/run9()
		. = "run9."
		spawn(-1)
			sleep(2)
			W("spawn went on")
		sleep(1)
		W("run9 went on")
	proc/run10()
		. = "run10."
		kill2(src)
		W("run10 went on [N(src)]")
	proc/kill2(o)
		. = "k2."
		del(o)
		W("kill2 went on")
	proc/run11()
		. = "run11."
		del(src)
		W("run11 went on")
	proc/rec(n)
		. = "rec[n]"
		if(n) 
			. = rec(n - 1)
			W("rec went on")
		else
			Y.run5(src)
			W("rec bottom went on")
	proc/thrower2(o)
		del(o)
		throw "ball"
	proc/run12()
		. = "run12."
		try
			Y.thrower2(src)
		catch(var/e)
			W("caught [e] [N(src)]")
			W("still")
		W("after try")
	proc/run13()
		. = "run13."
		try
			thrower2(src)
		catch(var/e)
			W("caught [e] [N(src)]")
		W("after try")
	proc/argz(a, b, c)
		W("args called [N(a)] [N(b)] [N(c)]")
	proc/run14()
		. = "run14."
		argz(new /datum/t("a1"), Y.nap(3), new /datum/t("a2"))
		W("run14 went on")
	proc/trace()
		. = "trace."
		Y.trace2()
	proc/trace2()
		sleep(3)
		var/datum/x/q
		q.v = 1
	proc/run15()
		. = "run15."
		var/a = src
		if(del2(a)) W("yes")
		else W("no")
		W("run15 went on")
	proc/del2(a)
		. = 1
		var/datum/nd/z = new
		z.v = a
		z = null
		W("del2 went on [N(a)] [N(src)]")
	proc/run16()
		. = "run16."
		var/datum/nd/z = new
		z.v = src
		z = null
		W("run16 went on [N(src)]")
		W("run16 went on")
		one()
		W("run16 after one")
/datum/nd
	var/v
	Del()
		del(v)
		..()
/datum/x/keepalive
	Del()
		W("no")
/proc/Z(t)
	world.log << "[t]"
	X = new
	Y = new
	Y.n = "y"
/world/New()
	..()
	for(var/p in list("catch1", "catch2", "catch3", "run14", "trace"))
		Z(p)
		spawn() P(p, call(X, p)())
		sleep(1); del(X); W("deleted"); sleep(8)
	for(var/p in list("run1", "run2", "run3", "run4", "run6", "run7", "run8", "run10", "run11", "run12", "run13", "run15", "run16"))
		Z(p)
		P(p, call(X, p)())
	Z("rec")
	P("rec", X.rec(3))
	Z("run9")
	spawn() P("run9", X.run9())
	sleep(0); kill(X); sleep(4)
	Z("keepalive")
	X = new /datum/x/keepalive
	P("run1", X.run1())
	spawn() P("nap", X.nap(3))
	sleep(1); del(X); W("deleted"); sleep(6)
	world.log << "end"
	shutdown()
