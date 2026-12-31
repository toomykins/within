// A proc that waits, or whose callee does, when its src is deleted.
/proc/L(t)
	world.log << "  [world.time] [t]"
/proc/S(v)
	return isnull(v) ? "null" : "[v]"
/datum/t
	var/n
	New(n)
		src.n = n
	Del()
		L("release [n]")
		..()
var/datum/x/X
var/datum/x/Y
/datum/x
	var/n = "x"
	var/x = 1
	proc/nap(n)
		. = "nap."
		sleep(n)
		L("nap went on")
		return "napped"
	proc/start()
		spawn(3) L("BAD body ran")
	proc/start2()
		spawn()
			var/r = Y.nap(3)
			L("BAD after nap [r]")
	proc/mid(datum/x/y)
		. = "mid."
		var/r = y.nap(3)
		L("mid went on [S(r)]")
		return r
	proc/a()
		. = "a."
		. = b()
		L("a went on [.]")
	proc/b()
		. = "b."
		Y.c()
		L("b went on")
	proc/c()
		. = "c."
		var/r = X.d()
		L("c went on [S(r)]")
	proc/d()
		. = "d."
		sleep(5)
		L("d went on")
	proc/held(datum/t/a, b)
		var/datum/t/l1 = new("l1")
		var/datum/t/l2 = new("l2")
		var/list/l = list(new /datum/t("in list"))
		. = new /datum/t("dot")
		for(var/datum/t/z in list(new /datum/t("e1"), new /datum/t("e2")))
			if(b)
				Y.nap(b)
			else
				sleep(5)
			L("held went on [l1] [l2] [l]")
	proc/tryit(datum/x/y)
		. = "tryit."
		try
			var/r = y.nap(3)
			L("after nap in try [S(r)]")
		catch(var/e)
			L("caught [e]")
		L("tryit goes on")
		return "tried"
	proc/thrower(n)
		sleep(n)
		throw "ball"
	proc/faulter(n)
		sleep(n)
		var/datum/x/q
		q.n = 1
	proc/catcher(how)
		. = "catcher."
		try
			call(Y, how)(3)
			L("no throw")
		catch(var/e)
			L("catcher caught [istext(e) ? e : "error"]")
		L("catcher goes on")
	proc/outer(how)
		try
			. = X.catcher(how)
			L("outer got [S(.)]")
		catch(var/e)
			L("outer caught [istext(e) ? e : "error"]")
	proc/nw()
		set waitfor = 0
		. = "nw."
		sleep(3)
		L("nw went on")
	proc/nw2()
		set waitfor = 0
		. = "nw2."
		Y.nap(3)
		L("nw2 went on")
	proc/loops()
		. = "loops."
		for(var/i in 1 to 5)
			. = "loop [i]"
			Y.nap(1)
	proc/stop()
		while(x)
			sleep(1)
		L("stop went on")
	proc/usestop()
		. = "us."
		Y.stop()
		L("usestop went on")
	proc/chg(datum/x/o)
		src = o
		. = "chg."
		sleep(3)
		L("chg went on [S(src)]")
/datum/x/k
	nap(n)
		. = "k."
		. = ..()
		L("k went on [S(.)]")
/datum/x/slow
	New(n)
		if(n == 2)
			. = "newdot"
			del(src)
		sleep(3)
		L("New went on")
/datum/x/sdel
	Del()
		L("Del begins")
		sleep(3)
		L("Del goes on [S(src)]")
		..()
		L("BAD after ..()")
/proc/P(t, r)
	L("[t] returned [S(r)]")
/proc/Z(t)
	world.log << "[t]"
	X = new
	Y = new
	Y.n = "y"
/world/New()
	..()
	Z("start: src of a spawn not begun")
	X.start(); sleep(1); del(X); L("deleted"); sleep(6)
	Z("start2: bottom")
	X.start2(); sleep(1); del(X); L("deleted"); sleep(6)
	Z("top")
	spawn() P("nap", X.nap(3))
	sleep(1); del(X); L("deleted"); sleep(6)
	Z("mid")
	spawn() P("mid", X.mid(Y))
	sleep(1); del(X); L("deleted"); sleep(6)
	Z("innermost")
	spawn() P("mid", X.mid(Y))
	sleep(1); del(Y); L("deleted"); sleep(6)
	Z("many frames")
	spawn() P("a", X.a())
	sleep(1); del(X); L("deleted"); sleep(6)
	Z("many frames, the other")
	spawn() P("a", X.a())
	sleep(1); del(Y); L("deleted"); sleep(6)
	Z("many frames, both")
	spawn() P("a", X.a())
	sleep(1); del(Y); L("deleted 1"); del(X); L("deleted 2"); sleep(6)
	Z("held, top")
	spawn() P("held", X.held(new /datum/t("arg")))
	sleep(1); del(X); L("deleted"); sleep(0); L("slept 0"); sleep(6)
	Z("held, middle")
	spawn() P("held", X.held(new /datum/t("arg"), 3))
	sleep(1); del(X); L("deleted"); sleep(0); L("slept 0"); sleep(6)
	Z("held, bottom")
	spawn() X.held(new /datum/t("arg"), 3)
	sleep(1); del(X); L("deleted"); sleep(0); L("slept 0"); sleep(6)
	Z("try, callee")
	spawn() P("tryit", X.tryit(Y))
	sleep(1); del(Y); L("deleted"); sleep(6)
	Z("try, itself")
	spawn() P("tryit", X.tryit(Y))
	sleep(1); del(X); L("deleted"); sleep(6)
	for(var/how in list("thrower", "faulter"))
		Z("[how], the catcher is gone")
		var/datum/x/O = new
		spawn() P("outer", O.outer(how))
		sleep(1); del(X); L("deleted"); sleep(6)
		Z("[how], the thrower is gone")
		O = new
		spawn() P("outer", O.outer(how))
		sleep(1); del(Y); L("deleted"); sleep(6)
	Z("nw")
	P("nw", X.nw())
	sleep(1); del(X); L("deleted"); sleep(6)
	Z("nw2")
	P("nw2", X.nw2())
	sleep(1); del(X); L("deleted"); sleep(6)
	Z("nw2, inner")
	P("nw2", X.nw2())
	sleep(1); del(Y); L("deleted"); sleep(6)
	Z("loops")
	spawn() P("loops", X.loops())
	sleep(2.5); del(X); L("deleted"); sleep(6)
	Z("loops, inner")
	spawn() P("loops", X.loops())
	sleep(2.5); del(Y); L("deleted"); sleep(6)
	Z("stop")
	spawn() P("usestop", X.usestop())
	sleep(2); del(Y); L("deleted"); sleep(6)
	Z("stop, user")
	spawn() P("usestop", X.usestop())
	sleep(2); del(X); L("deleted"); sleep(3); Y.x = 0; sleep(3)
	Z("changed src, old")
	spawn() P("chg", X.chg(Y))
	sleep(1); del(X); L("deleted"); sleep(6)
	Z("changed src, new")
	spawn() P("chg", X.chg(Y))
	sleep(1); del(Y); L("deleted"); sleep(6)
	Z("..()")
	X = new /datum/x/k
	spawn() P("k", X.nap(3))
	sleep(1); del(X); L("deleted"); sleep(6)
	Z("call()()")
	spawn() P("call", call(X, "nap")(3))
	sleep(1); del(X); L("deleted"); sleep(6)
	Z("New, waiting")
	spawn()
		var/datum/x/v = new /datum/x/slow(1)
		P("new", v)
	sleep(1)
	for(var/datum/x/slow/s)
		L("found")
		del(s)
	L("deleted"); sleep(6)
	Z("New, deletes itself")
	var/datum/x/v = new /datum/x/slow(2)
	P("new", v)
	Z("Del that waits")
	X = new /datum/x/sdel
	spawn() P("nap", X.nap(9))
	sleep(1)
	del(X); L("deleted [S(X)]"); sleep(1); L("still [S(X)]"); sleep(12); L("now [S(X)]")
	Z("Del that waits, again")
	X = new /datum/x/sdel
	spawn() P("nap", X.nap(9))
	sleep(1)
	del(X); L("deleted [S(X)]"); sleep(1); del(X); L("deleted twice [S(X)]"); sleep(12); L("now [S(X)]")
	world.log << "end"
	shutdown()
