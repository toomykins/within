// Procs of objects with a Del() of their own, New() that waits, and more statements.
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
/world
	maxx = 2
	maxy = 1
	maxz = 1
/obj/m
	New(l, a)
		..()
/proc/one()
	return 1
/proc/gnap(n)
	. = "gnap."
	sleep(n)
	W("gnap went on")
	return "g"
/datum/nd
	Del()
		if(X) del(X)
		..()
/datum/op/proc/operator+(o)
	return 7
/obj/in1/proc/f4()
	. = "f4."
	var/b = loc
	sleep(1)
	del(b)
	W("BAD f4 loc [N(loc)] src [N(src)]")
/obj/box
/datum/d1
	var/slow = 0
	Del()
		W("Del begins")
		if(slow) sleep(slow)
		W("Del goes on")
		..()
	proc/f()
		. = "f."
		var/a = src
		del(a)
		W("f went on [N(src)]")
		one()
		W("f went on 2 [N(src)]")
		sleep(4)
		W("f went on 3 [N(src)]")
	proc/f2()
		. = "f2."
		del(src)
		W("f2 went on")
	proc/f3()
		. = "f3."
		f()
		W("f3 went on")
/datum/slow2
	New(n)
		. = "newdot"
		if(n == 1) one()
		Y.nap(3)
		W("New went on")
/datum/x
	var/n = "x"
	proc/nap(n)
		. = "nap."
		sleep(n)
		W("nap went on")
		return "napped"
	proc/nap3(n, id)
		. = "nap[id]."
		sleep(n)
		W("nap3 went on")
	proc/F()
		var/datum/nd/z = new
		z = null
	proc/s1()
		. = "s."
		var/datum/nd/z = new
		z = null
		step(M, EAST)
		W("on1")
		walk(M, 0)
		W("on2")
	proc/s2()
		. = "s."
		var/datum/nd/z = new
		z = null
		var/a = sin(1) + length("a") + rand(1, 1) + abs(-1) + text2num("5") + findtext("a", "a")
		W("on1")
		var/list/l = splittext("a,b", ",")
		l = list(1,2) + l
		W("on2")
		l = typesof(/datum/x) + a
		for(var/i in range(1, M)) if(isturf(i)) W("t")
		W("on3")
		M.dir = NORTH
		M.loc = null
		W("on4")
		l = view(1, M)
		l = sortTextlike(l)
		W("on5")
	proc/s3()
		. = "s."
		var/datum/op/o = new
		var/datum/nd/z = new
		z = null
		var/r = o + 1
		W("on1 [r]")
	proc/s4()
		. = "s."
		var/datum/nd/z = new
		z = null
		src = null
		one()
		W("on1")
		sleep(1)
		W("on2")
	proc/s5()
		. = "s."
		var/datum/nd/z = new
		z = null
		world.log << "  out"
		var/list/l = list(3)
		l[1] = 2
		l += 5
		l -= 5
		l.len++
		W("on1")
		if(isnull(locate(/datum/x) in l)) W("on2")
		animate(M, pixel_x = 5, time = 2)
		W("on3")
		flick("a", M)
		W("on4")
		W("on5")
	proc/s6()
		. = "s."
		var/datum/nd/z = new
		z = null
		W("a [json_encode(list(1))] [md5("a")]")
		var/regex/R = regex("a")
		W("on1")
		R.Find("a")
		W("on2")
	proc/s7()
		. = "s."
		var/datum/nd/z = new
		z = null
		M.Move(null)
		W("on1")
	proc/s8()
		. = "s."
		var/datum/nd/z = new
		z = null
		var/image/i = image(null, M)
		W("on1")
		var/list/l = new
		W("on2 [l.len]")
/proc/sortTextlike(l)
	return l
/proc/Z(t)
	world.log << "[t]"
	X = new
	Y = new
	M = new(locate(1,1,1))
	Y.n = "y"
/world/New()
	..()
	for(var/s in list(0, 2, 6))
		for(var/p in list("f", "f2", "f3"))
			Z("[p] with a Del, [s]")
			var/datum/d1/o = new
			o.slow = s
			P(p, call(o, p)())
			W("o [N(o)]")
			sleep(10)
			W("o [N(o)]")
	Z("several tasks of one src")
	for(var/i in 1 to 5)
		spawn() P("nap3", X.nap3(8 - i, i))
	spawn() P("nap3", X.nap3(8, 6))
	spawn() P("nap3", X.nap3(3, 7))
	sleep(1); del(X); W("deleted"); sleep(8)
	Z("box")
	var/obj/box/b = new
	var/obj/in1/o = new(b)
	P("f4", o.f4())
	for(var/i in 1 to 2)
		Z("slow New [i]")
		spawn()
			var/v = new /datum/slow2(i)
			W("new [N(v)]")
		sleep(1)
		for(var/datum/slow2/s) del(s)
		W("deleted")
		sleep(5)
	for(var/p in list("s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8"))
		Z(p)
		P(p, call(X, p)())
		sleep(4)
	Z("call")
	var/r = call(/proc/gnap)(2)
	P("call path", r)
	sleep(3)
	r = call(X, "nap")(2)
	P("call obj name", r)
	sleep(3)
	r = call(X, /datum/x/proc/nap)(2)
	P("call obj path", r)
	sleep(3)
	r = call(X, /datum/x::nap())(2)
	P("call obj ref", r)
	sleep(3)
	call(/proc/gnap)(2)
	W("statement")
	sleep(3)
	world.log << "end"
	shutdown()
