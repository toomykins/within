// `a?.b = v` and its kin with a null `a`, in loops whose count is kept on the stack: nothing may stay there.
#define W(t) world.log << "  [world.time] [t]"
#define N(v) (isnull(v) ? "null" : "[v]")
/datum/k
	var/datum/k/o
	var/f = 1
	var/list/l = list("k" = 1)
	proc/p()
		return 1
/proc/D(o)
	del(o)
	return 1
/proc/one()
	return 1
/obj/bar
/proc/after(obj/bar/b, n)
	for(var/i = 1 to n)
		b?.icon_state = "prog_[i]"
		sleep(1)
		W("tick [i]")
	return 1
/proc/gone(datum/k/u)
	for(var/i in 1 to 3)
		u.o = new
		u.o?.f += D(u.o)
		W("h [i]")
/proc/gone2(datum/k/u)
	for(var/i in 1 to 3)
		u.o = new
		u.o?.f += D(u.o) + u.o?.f
		W("i [i]")
/world/New()
	..()
	var/datum/k/u = new
	for(var/i in 1 to 3)
		u.o?.f += u.p()
		W("a [i]")
	for(var/i in 1 to 3)
		u.o?.f += 1
		W("b [i]")
	for(var/i in 1 to 3)
		u.o?.f = one()
		W("c [i]")
	for(var/i in 1 to 3)
		u.o?.f++
		W("d [i]")
	for(var/i in 1 to 3)
		u.o?.l["k"] += one()
		W("e [i]")
	for(var/i in 1 to 3)
		u.o?.f ||= one()
		W("f [i]")
	for(var/i in 1 to 3)
		one(u.o?.p())
		W("g [i]")
	gone(u)
	gone2(u)
	for(var/i in 1 to 3)
		u.o = i == 2 ? null : new /datum/k
		u.o?.f += one()
		W("j [i] [N(u.o?.f)]")
	for(var/i in list(1, 2, 3))
		u.o = null
		u.o?.f += one()
		W("k [i]")
	W("bar")
	after(new /obj/bar(null), 4)
	W("no bar")
	after(null, 4)
	world.log << "end"
