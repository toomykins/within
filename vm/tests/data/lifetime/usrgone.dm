// usr after what it names is deleted.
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
/mob/m
/obj/o
/mob/proc/foo()
	return 1
/datum/x
var/mob/m/M
var/obj/o/O
var/datum/x/D
var/u
/proc/rd()
	return usr
/proc/ds(o)
	del(o)
/proc/rest(n)
	sleep(n)
/proc/U(t)
	W("[t] usr [N(usr)] [usr ? "true" : "false"] [usr == null ? "eq" : "ne"] rd [N(rd())] is [istype(usr, /mob)] n [ismob(usr)]")
/mob/m/verb/v()
	f1()
	W("v went on")
/mob/m/verb/v2()
	O.g1()
/mob/m/proc/f1()
	sleep(2)
	U("f1")
/obj/o/proc/g1()
	. = 5
	g2()
	W("g1 usr [N(usr)] src [src]")
/obj/o/proc/g2()
	sleep(2)
	W("g2 usr [N(usr)] src [src]")
	var/r = usr:x
	W("g2 [N(r)]")
/obj/o/proc/g3(o)
	W("g3 usr [N(usr)] [usr == src]")
	ds(o)
	W("g3 usr [N(usr)] [usr ? "true" : "false"] [usr == null ? "eq" : "ne"] [ismob(usr)] rd [N(rd())]")
	usr = null
	W("g3 usr [N(usr)]")
/obj/o/proc/g4()
	usr = D
	W("g4 usr [N(usr)]")
	g3(D)
	W("g4 after usr [N(usr)]")
/obj/o/proc/g5()
	usr = M
	g3(M)
	W("g5 after usr [N(usr)]")
/obj/o/proc/g6()
	usr = M
	spawn(2) W("spawned [N(usr)]")
	spawn() 
		W("spawned 0 [N(usr)]")
		rest(3)
		W("later [N(usr)]")
/obj/o/proc/g7()
	usr = src
	. = "g7."
	rest(2)
	W("BAD g7")
/obj/o/proc/g8()
	usr = D
	rest(2)
	W("g8 [N(usr)]")
/obj/o/proc/g9()
	usr = M
	var/list/L1 = list(M, usr)
	del(M)
	W("g9 [N(usr)] [N(L1[1])] [N(L1[2])] [N(M)]")
	u = usr
	W("g9 [N(u)]")
	var/mob/m/q = new
	W("g9 [N(usr)] [usr == q]")
	usr = q
	W("g9 [N(usr)]")
/obj/o/proc/g10()
	usr = M
	try
		del(M)
		usr << "hi"
		usr:foo()
	catch(var/exception/e)
		W("caught [e.name]")
	usr:foo()
/obj/o/proc/g11()
	usr = locate(1,1,1)
	W("g11 [N(usr)]")
	usr = world
	W("g11 [N(usr)]")
/proc/bye(o)
	del(o)
	W("bye usr [N(usr)]")
/mob/m/proc/b1()
	usr = src
	. = "b1"
	bye(src)
	W("BAD b1")
/world
	maxx = 1
	maxy = 1
	maxz = 1
/proc/Z(t)
	world.log << "[t]"
	if(!M) M = new
	if(!O) O = new
	if(!D) D = new
/world/New()
	..()
	Z("v")
	spawn() 
		usr = M
		O.g1()
	sleep(1); del(M); sleep(5)
	Z("g1, new mob")
	spawn() 
		usr = M
		O.g1()
	sleep(1); del(M); M = new; sleep(5)
	for(var/p in list("g4", "g5", "g6", "g9", "g10", "g11"))
		Z(p)
		call(O, p)()
		sleep(1)
		if(M) del(M)
		sleep(5)
	Z("g7")
	spawn() P("g7", O.g7())
	sleep(1); del(O); sleep(5)
	Z("g8")
	spawn() P("g8", O.g8())
	sleep(1); del(D); sleep(5)
	Z("b1")
	P("b1", M.b1())
	world.log << "end"
	shutdown()
