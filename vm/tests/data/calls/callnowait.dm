// call()() by path, by name and with an argument list, of procs that sleep.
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
/proc/gnap(n)
	. = "gnap."
	sleep(n)
	W("gnap went on")
	return "g"
/proc/gfast(n)
	. = "x"
	return "fast[n]"
/datum/x
	proc/nap(n, b)
		. = "nap."
		sleep(n)
		W("nap went on [N(b)] [N(src)] usr [N(usr)]")
		return "napped"
	proc/fast(n)
		return "fast[n]"
	proc/deep(n)
		. = "deep."
		nap(n)
		return "deep ends"
	proc/fail()
		. = "fail."
		var/datum/x/q
		q.fast()
		return "BAD"
	proc/thr()
		throw "ball"
	proc/thr2()
		sleep(1)
		throw "ball"
	verb/v(n as num)
		sleep(n)
		W("v went on")
		return "v"
	proc/nw(n)
		set waitfor = 0
		. = "nw."
		sleep(n)
		W("nw went on")
		return "BAD"
/datum/x/y
	nap(n, b)
		. = "y."
		W("override")
		. = ..()
		W("override goes on [.]")
/datum/x/z
	nap(n)
		sleep(n)
		W("z went on")
		return "z"
#define T(what, e) W(what); r = e; W("got [N(r)]"); sleep(4)
/world/New()
	..()
	var/r
	X = new
	T("name", call(X, "nap")(2, 1))
	T("path", call(X, /datum/x/proc/nap)(2, 1))
	T("ref", call(X, /datum/x::nap())(2, 1))
	T("fast", call(X, /datum/x/proc/fast)(2))
	T("deep", call(X, /datum/x/proc/deep)(2))
	T("fail", call(X, /datum/x/proc/fail)(2))
	T("verb", call(X, /datum/x/verb/v)(2))
	T("nw", call(X, /datum/x/proc/nw)(2))
	T("arglist", call(X, /datum/x/proc/nap)(arglist(list(2, 1))))
	T("arglist name", call(X, "nap")(arglist(list(2, 1))))
	T("named", call(X, /datum/x/proc/nap)(b = 5, n = 2))
	T("named name", call(X, "nap")(b = 5, n = 2))
	T("global", call(/proc/gnap)(2))
	T("global arglist", call(/proc/gnap)(arglist(list(2))))
	T("global on obj", call(X, /proc/gnap)(2))
	var/p = /datum/x/proc/nap
	T("path in var", call(X, p)(2, 1))
	T("null obj, global", call(null, /proc/gnap)(2))
	T("path, statement", 0)
	call(X, p)(2)
	W("after statement")
	sleep(4)
	for(var/k in list(/datum/x/y, /datum/x/z))
		X = new k
		T("[k] name", call(X, "nap")(2, 1))
		T("[k] base path", call(X, /datum/x/proc/nap)(2, 1))
		T("[k] fast", call(X, /datum/x/proc/fast)(2))
	T("override path", call(X, /datum/x/z/nap)(2))
	world.log << "end"
	shutdown()
