// What a src that is gone reads as.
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
var/obj/x/X
var/datum/y/Y
/world
	maxx = 2
	maxy = 1
	maxz = 1
/datum/nd
	Del()
		if(X) del(X)
		if(Y) del(Y)
		..()
/datum/y
	var/v
	var/s = "s"
	proc/r1()
		var/datum/nd/z = new
		z = null
		W("s [s]")
	proc/r2()
		var/datum/nd/z = new
		z = null
		s = "t"
		W("on")
	proc/r3()
		var/datum/nd/z = new
		z = null
		return "[type]"
	proc/r4()
		var/datum/nd/z = new
		z = null
		W("[vars.len]")
	proc/r5()
		var/datum/nd/z = new
		z = null
		W("[src:s] [json_encode(src)]")
	proc/r6()
		var/datum/nd/z = new
		z = null
		var/list/l = list()
		l[src] = 1
		W("[l.len] [l[src]] [src in l] [length(src)] [istext(src)] [isnum(src)] [isobj(src)] [src ? 1 : 0] [!src] [src == null] [src != Y]")
		return hascall(src, "r1")
	proc/r7()
		var/datum/nd/z = new
		z = null
		s += "x"
		W("on")
	proc/r8()
		var/datum/nd/z = new
		z = null
		src.v++
		W("on")
	proc/r9()
		var/datum/nd/z = new
		z = null
		var/a = src
		W("[a:s]")
	proc/r10()
		var/datum/nd/z = new
		z = null
		call(src, "r1")()
	proc/r11()
		var/datum/nd/z = new
		z = null
		r1()
	proc/r12()
		var/datum/nd/z = new
		z = null
		return issaved(s) + 1
	proc/r13()
		var/datum/nd/z = new
		z = null
		return initial(s)
	proc/r14()
		var/datum/nd/z = new
		z = null
		var/a = src
		del(a)
		W("deleted again")
		return istype(src, /datum/y)
	proc/r15()
		var/datum/nd/z = new
		z = null
		return args.len + src
	proc/r16()
		var/datum/nd/z = new
		z = null
		v["a"] = 1
/obj/x
	var/s = "s"
	proc/r1()
		var/datum/nd/z = new
		z = null
		W("s [s]")
	proc/r2()
		var/datum/nd/z = new
		z = null
		W("loc [loc]")
	proc/r3()
		var/datum/nd/z = new
		z = null
		loc = null
		W("on")
	proc/r4()
		var/datum/nd/z = new
		z = null
		W("[name]")
	proc/r5()
		var/datum/nd/z = new
		z = null
		W("[src] \the [src] [src.loc] [x]")
	proc/r6()
		var/datum/nd/z = new
		z = null
		W("[isobj(src)] [ismovable(src)] [istype(src)] [isloc(src)] [get_dist(src, locate(1,1,1))] [get_turf2(src)]")
	proc/r7()
		var/datum/nd/z = new
		z = null
		for(var/a in range(1, src)) W("in range")
		for(var/a in src) W("in src")
		for(var/a in view(1, src)) W("in view")
		W("done")
	proc/r8()
		var/datum/nd/z = new
		z = null
		for(var/a in contents) W("in contents")
		W("done")
	proc/r9()
		var/datum/nd/z = new
		z = null
		icon_state = "x"
		W("on")
	proc/r10()
		var/datum/nd/z = new
		z = null
		src << "x"
		W("on")
		walk(src, 0)
		W("on2")
	proc/r11()
		var/datum/nd/z = new
		z = null
		for(var/a in src.contents) W("in contents")
		W("done")
/proc/get_turf2(a)
	return "called"
/world/New()
	..()
	for(var/k in list(/datum/y, /obj/x))
		for(var/i in 1 to 16)
			var/n = "r[i]"
			if(k == /datum/y) Y = new
			else X = new(locate(1,1,1))
			var/datum/o = Y || X
			if(!hascall(o, n)) continue
			world.log << "[k] [n]"
			spawn(0) W("tick")
			var/r = call(o, n)()
			W("got [N(r)]")
			sleep(1)
	world.log << "end"
	shutdown()
