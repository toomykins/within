// The next use of a variable after the call that lost its object.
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
/obj/c
	var/v = 5
	proc/wait()
		sleep(2)
		return 1
	proc/other()
		W("other runs in [src], deleted src null? [isnull(src)]")
/mob/m
	var/v = 5
	proc/wait()
		sleep(2)
		return 1
	proc/other()
		W("other runs in [src], deleted src null? [isnull(src)]")
/proc/later(datum/o)
	set waitfor = 0
	sleep(1)
	del(o)
var/X
var/obj/c/G
/datum/h
	var/obj/c/f
	proc/runit()
		later(f)
		f.wait()
		X = f.v
		W("field [X]")
/proc/argc(obj/c/A)
	later(A)
	A.wait()
	X = A.v
	W("argc [X]")
/proc/argm(mob/m/A)
	later(A)
	A.wait()
	A.other()
	W("argm")
/proc/argc2(obj/c/A)
	later(A)
	A.wait()
	A.v -= 3
	W("argc2 wrote")
/proc/locm()
	var/mob/m/A = new(null)
	later(A)
	A.wait()
	A.other()
	W("locm")
/proc/locm2()
	var/mob/m/A = new(null)
	later(A)
	A.wait()
	A.v -= 3
	W("locm2 wrote")
/proc/glob()
	G = new(null)
	later(G)
	G.wait()
	X = G.v
	W("glob [X]")
/proc/gap()
	var/mob/m/A = new(null)
	later(A)
	A.wait()
	var/q = 3
	q++
	A.other()
	W("gap")
/proc/forin()
	var/list/l = list(new /mob/m(null), new /mob/m(null))
	for(var/mob/m/A in l)
		later(A)
		A.wait()
		A.other()
		W("forin")
/world/New()
	..()
	for(var/p in list("locm","locm2","glob","gap","forin"))
		W(p)
		call("/proc/[p]")()
		sleep(5)
	W("args")
	spawn() argc(new /obj/c(null))
	sleep(5)
	spawn() argm(new /mob/m(null))
	sleep(5)
	spawn() argc2(new /obj/c(null))
	sleep(5)
	var/datum/h/h = new
	h.f = new(null)
	spawn() h.runit()
	sleep(5)
	world.log << "end"
