// Which statements a proc still gets past once its src is gone.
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
var/obj/m/M
var/turf/T
/world
	maxx = 2
	maxy = 1
	maxz = 1
/turf/trap
	Enter(o)
		return 1
	Entered(o)
		W("entered")
		if(X) del(X)
/obj/m
	icon_state = "a"
/obj/m/ov
	Move(a)
		return ..()
/obj/bare
/proc/one()
	return 1
/proc/kill(o)
	del(o)
	return "killed"
/datum/nd
	Del()
		if(X) del(X)
		..()
/datum/nd2
	Del()
		if(X) del(X)
/datum/op
	proc/operator+(o)
		del(X)
		return 7
	proc/operator<<(o)
		del(X)
		return 8
	proc/operator""()
		del(X)
		return "op"
	proc/operator[](i)
		del(X)
		return 9
	proc/operator[]=(i, v)
		del(X)
	proc/operator~=(v)
		del(X)
		return 1
	proc/operator+=(v)
		del(X)
		return src
/datum/killer
	New()
		del(X)
/datum/killer2
	New()
		if(X) del(X)
		sleep(2)
		W("killer2 went on")
/datum/x
	var/v = "vv"
	proc/nap(n)
		. = "nap."
		sleep(n)
		W("nap went on")
	proc/nw(n)
		set waitfor = 0
		. = "nw."
		sleep(n)
		W("nw went on")
	proc/mv()
		. = "."
		M.Move(T)
		W("BAD?")
	proc/mvov()
		. = "."
		M = new /obj/m/ov(locate(1,1,1))
		M.Move(T)
		W("BAD?")
	proc/mvcall()
		. = "."
		call(M, "Move")(T)
		W("BAD?")
	proc/stp()
		. = "."
		step(M, EAST)
		W("on1")
		W("on2")
		one()
		W("on3")
	proc/newat()
		. = "."
		new /obj/bare(T)
		W("on1")
		one()
		W("on3")
	proc/newk()
		. = "."
		new /datum/killer
		W("on1")
	proc/newk2()
		. = "."
		var/z = new /datum/killer2
		W("on1 [N(z)]")
	proc/lminus()
		. = "."
		var/list/l = list(new /datum/nd)
		l -= l[1]
		W("on1")
		l.Remove(4)
		W("on1b")
		one()
		W("on2")
	proc/lremove()
		. = "."
		var/list/l = list(new /datum/nd)
		l.Remove(l[1])
		W("on1")
		one()
		W("on2")
	proc/lcut()
		. = "."
		var/list/l = list(new /datum/nd)
		l.Cut()
		W("on1")
		one()
		W("on2")
	proc/llen()
		. = "."
		var/list/l = list(new /datum/nd)
		l.len = 0
		W("on1")
		var/obj/bare/b = new
		W("on2 [N(b)]")
		b.Move(null)
		W("on3")
	proc/opplus()
		. = "."
		var/datum/op/o = new
		var/r = o + 1
		W("on1 [r]")
		one()
		W("on2")
	proc/opout()
		. = "."
		var/datum/op/o = new
		o << 1
		W("on1")
		one()
		W("on2")
	proc/optext()
		. = "."
		var/datum/op/o = new
		var/r = "[o]"
		W("on1 [r]")
		one()
		W("on2")
	proc/opidx()
		. = "."
		var/datum/op/o = new
		var/r = o[1]
		W("on1 [r]")
		one()
		W("on2")
	proc/opidxset()
		. = "."
		var/datum/op/o = new
		o[1] = 5
		W("on1")
		one()
		W("on2")
	proc/opeq()
		. = "."
		var/datum/op/o = new
		var/r = o ~= 1
		W("on1 [r]")
		one()
		W("on2")
	proc/oppe()
		. = "."
		var/datum/op/o = new
		o += 1
		W("on1 [N(o)]")
		one()
		W("on2")
	proc/deld()
		. = "."
		del(new /datum/nd)
		W("on1")
		one()
		W("on2")
	proc/deld2()
		. = "."
		var/datum/nd2/z = new
		del(z)
		W("on1")
		one()
		W("on2")
	proc/side()
		var/datum/nd/z = new
		z = null
	proc/f_del()
		. = "."
		var/datum/nd/z = new
		z = null
		W("on1")
		var/datum/t/q = new("q")
		W("on2")
		del(q)
		W("on3")
	proc/f_del2()
		. = "."
		var/obj/bare/b = new
		var/datum/nd/z = new
		z = null
		W("on1")
		del(b)
		W("on3")
	proc/f_sleep()
		. = "."
		var/datum/nd/z = new
		z = null
		W("on1")
		spawn(0) W("ready before")
		sleep(3)
		W("on3")
	proc/f_sleep0()
		. = "."
		var/datum/nd/z = new
		z = null
		sleep(-1)
		W("on1")
		sleep(0)
		W("on3")
	proc/f_spawn()
		. = "."
		var/datum/nd/z = new
		z = null
		spawn(-1)
			W("BAD? now")
		W("on1")
		spawn(0) W("BAD later")
		W("on2")
	proc/f_nap()
		. = "."
		var/datum/nd/z = new
		z = null
		Y.nap(3)
		W("on1")
	proc/f_nw()
		. = "."
		var/datum/nd/z = new
		z = null
		Y.nw(3)
		W("on1")
	proc/f_own()
		. = "."
		var/datum/nd/z = new
		z = null
		own()
		W("on1")
	proc/own()
		W("own runs [N(src)]")
		W("own still")
		one()
		W("own on")
	proc/f_src()
		. = "."
		var/datum/nd/z = new
		z = null
		W("src [N(src)] [src ? "true" : "false"] [src == null ? "eq" : "ne"] [istype(src)] [istype(src, /datum/x)] [src == src]")
		var/a = src
		W("a [N(a)] [a == src] [a == null]")
		var/list/l = list(src, a)
		W("l [N(l[1])] [N(l[2])] [l.len]")
		Y.v = src
		W("Y.v [N(Y.v)]")
		W("ref [copytext("\ref[src]", 1, 4)]")
		. = src
		src = Y
		W("now [N(src)] [v]")
		one()
		W("revived?")
	proc/f_ret()
		var/datum/nd/z = new
		z = null
		return src
	proc/f_v()
		. = "."
		var/datum/nd/z = new
		z = null
		v = 5
		W("on1")
	proc/f_v2()
		. = "."
		var/datum/nd/z = new
		z = null
		W("[v]")
		W("on1")
	proc/f_v3()
		. = "."
		var/datum/nd/z = new
		z = null
		W("[src.type]")
		W("on1")
	proc/f_err()
		. = "."
		var/datum/nd/z = new
		z = null
		var/datum/x/q
		q.v = 1
		W("on1")
	proc/f_try()
		. = "."
		try
			var/datum/nd/z = new
			z = null
			W("in try")
			Y.nap(1)
			W("on1")
		catch(var/e)
			W("caught [e]")
		W("on2")
	proc/f_call()
		. = "."
		var/datum/nd/z = new
		z = null
		call(src, "own")()
		W("on1")
	proc/f_dot()
		. = "."
		var/datum/nd/z = new
		z = null
		src.own()
		W("on1")
	proc/f_builtin()
		. = "."
		var/datum/nd/z = new
		z = null
		var/list/l = list(1)
		l.Add(2)
		W("on1")
		var/r = sin(1) + length("a") + rand(1, 1)
		W("on2")
		var/obj/o = new
		W("on3")
		o.Move(locate(1,1,1))
		W("on4")
	proc/f_super()
		. = "."
		var/datum/nd/z = new
		z = null
		. = ..()
		W("on1")
/proc/Z(t)
	world.log << "[t]"
	X = new
	Y = new
	M = new(locate(1,1,1))
	T = locate(2,1,1)
/world/New()
	..()
	new /turf/trap(locate(2,1,1))
	for(var/p in typesof(/datum/x/proc) - list(/datum/x/proc/nap, /datum/x/proc/nw, /datum/x/proc/own, /datum/x/proc/side))
		Z(p)
		var/r = call(X, p)()
		P("", r)
		sleep(5)
	world.log << "end"
	shutdown()
