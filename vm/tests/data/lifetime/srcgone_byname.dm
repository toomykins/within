// `..()` and `.()` without a src, in a proc begun by call(o, "name")() and in one that was not.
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
/datum/nd
	var/v
	New(v)
		src.v = v
	Del()
		del(v)
		..()
#define LOSE(how) if(how) { var/datum/nd/x = new(src); x = null } else src = null
/datum/proc/p1(how, b)
	W("base p1 [N(src)] [N(b)]")
	return "base"
/datum/proc/p2(how, b)
	W("base p2 [N(src)] [N(b)]")
	return "base"
/datum/proc/p3(how, b)
	return "base"
/datum/proc/p4(how, b)
	W("base p4")
	return "base"
/datum/proc/p7(how, b)
	set waitfor = 0
	return "base"
/datum/proc/p8(how, b)
	return "base"
/datum/a/p1(how, b)
	LOSE(how)
	. = "dot"
	. = ..()
	W("p1 on [.]")
/datum/a/p2(how, b)
	LOSE(how)
	. = "dot"
	. = ..(1, 2)
	W("p2 on [.]")
/datum/a/p3(how, b)
	if(b == 2) return "again"
	LOSE(how)
	. = "dot"
	. = .(1, 2)
	W("p3 on [.]")
/datum/a/p4(how, b)
	LOSE(how)
	. = "dot"
	. = ..(b = 3)
	W("p4 on [.]")
/datum/a/proc/p5(how, b)
	LOSE(how)
	. = "dot"
	. = ..()
	W("p5 on [.]")
/datum/a/proc/p6(how, b)
	if(b == 2) return "again"
	LOSE(how)
	. = "dot"
	b = 2
	. = .()
	W("p6 on [.]")
/datum/a/p7(how, b)
	set waitfor = 0
	LOSE(how)
	. = "dot"
	. = ..()
	W("p7 on [.]")
/datum/a/p8(how, b)
	LOSE(how)
	. = "dot"
	. = ..(arglist(list(1, 2)))
	W("p8 on [.]")
/datum/a/proc/p9(how, b)
	LOSE(how)
	. = "dot"
	. = src.p1()
	W("p9 on [.]")
/datum/a/proc/p10(how, b)
	LOSE(how)
	. = "dot"
	try
		. = ..()
		W("p10 try on [.]")
	catch(var/e)
		W("p10 caught [e]")
	W("p10 on [.]")
/datum/a/c
/datum/a/c/p1(how, b)
	. = ..()
	W("c.p1 on [.] [N(src)]")
/datum/a/c/p2(how, b)
	. = ..(how, b)
	W("c.p2 on [.] [N(src)]")
/datum/a/c/p3(how, b)
	. = ..()
	W("c.p3 on [.] [N(src)]")
/world/Error(e)
	W("Error [e]")
/proc/T(t, v)
	W("[t] [N(v)]")
/world/New()
	..()
	for(var/ty in list(/datum/a, /datum/a/c))
		sleep(1)
		for(var/how in 0 to 1)
			for(var/i in 1 to 10)
				var/n = "p[i]"
				var/datum/a/a
				W("== [ty] [how] [n]")
				a = new ty
				T("name", call(a, n)(how, 1))
				a = new ty
				T("list", call(a, n)(arglist(list(how, 1))))
				a = new ty
				T("colon", a:p1(how, 1))
		W("path")
		var/datum/a/a = new ty
		T("path", call(a, /datum/a/proc/p5)(0, 1))
		a = new ty
		T("path", call(a, /datum/a/p1)(0, 1))
		a = new ty
		T("path", call(a, /datum/a/p1)(arglist(list(0, 1))))
		a = new ty
		T("path", call(a, /datum/a/p1)(arglist(list(1, 1))))
	world.log << "end"
