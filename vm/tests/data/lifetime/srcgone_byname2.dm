// What the procs begun by one that was begun by call(o, "name")() take over from it.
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
/world/Error(e)
	W("Error [e]")
/proc/T(t, v)
	W("[t] [N(v)]")
/datum/nd
	var/v
	New(v)
		src.v = v
	Del()
		del(v)
		..()
/datum/proc/p1(how, b)
	W("base p1 [N(src)] [N(b)]")
	return "base"
/datum/proc/p2(how, b)
	return "base2"
/datum/proc/p3(how, b)
	return "base3"
/datum/proc/p4(how, b)
	return "base4"
/datum/a/p1(how, b)
	if(b != 2)
		. = .(how, 2)
		W("p1 self gave [N(.)]")
		return
	src = null
	. = "dot"
	. = ..()
	W("p1 on [.]")
/datum/a/p2(how, b)
	. = "dot"
	spawn(how - 1)
		src = null
		. = ..()
		W("p2 spawn on [.]")
	W("p2 end [.]")
/datum/a/p3(how, b)
	. = "dot"
	sleep(1)
	src = how ? new /datum/a : null
	. = ..()
	W("p3 on [.]")
/datum/a/p4(how, b)
	var/datum/nd/x = new(src)
	x = null
	W("p4")
	. = "dot"
	. = .(how, 1)
	W("p4 on")
/datum/a/proc/p5(how, b)
	set waitfor = 0
	. = "dot"
	sleep(1)
	src = null
	. = ..()
	W("p5 on [.]")
/datum/a/proc/p6(how, b)
	. = src:p1(how, 2)
	W("p6 on [.]")
/datum/a/proc/p7(how, b)
	var/datum/nd/x = new(src)
	x = null
	for(var/i in 1 to 2)
		try
			. = "dot"
			. = ..()
			W("p7 on [.]")
		catch(var/e)
			W("p7 caught [e]")
	W("p7 after")
/world/New()
	..()
	for(var/how in 0 to 1)
		for(var/i in 1 to 7)
			var/n = "p[i]"
			W("== [how] [n]")
			var/datum/a/a = new
			T("name", call(a, n)(how, 1))
			sleep(3)
			a = new
			T("list", call(a, n)(arglist(list(how, 1))))
			sleep(3)
	world.log << "end"
