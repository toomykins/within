// Made at random: procs that call, wait, delete and spawn.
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
var/list/O = list(null,null,null,null,null,null)
var/fuel = 0
/proc/one()
	return 1
/proc/one2(o)
	del(o)
	return 2
/datum/nd
	var/v
	New(v)
		src.v = v
	Del()
		del(v)
		..()
/world
	tick_lag = 0.2
	maxx = 1
	maxy = 1
	maxz = 1
	loop_checks = 0
/datum/a
/datum/b
/obj/c
/mob/d
/datum/proc/p0(a, b)
	if(fuel-- <= 0) return
	W("/datum p0 [fuel] in [src]")
	for(var/t1 in 1 to 3)
		W("t1 [N(O[t1])]")
		del(src)
	usr = O[6]
	for(var/t4 in 1 to 3)
		W("t4 [N(O[t4])]")
		if(O[3])
			var/t5 = O[3]:p0(src)
			W("t5 got [N(t5)]")
		W("t7 [src] u [N(usr)]")
	sleep(0.4)
	W("t9 [src] u [N(usr)]")
/datum/proc/p1(a, b)
	if(fuel-- <= 0) return
	W("/datum p1 [fuel] in [src]")
	if(O[2]) del(O[2])
	if(O[1])
		var/t11 = O[1]:p1()
		W("t11 got [N(t11)]")
	. = "t13"
	if(O[5]) del(O[5])
/datum/proc/p2(a, b)
	if(fuel-- <= 0) return
	W("/datum p2 [fuel] in [src]")
	usr = O[4]
	sleep(-1)
	W("t17 [src] u [N(usr)]")
	if(O[4]) del(O[4])
/datum/proc/p3(a, b)
	if(fuel-- <= 0) return
	W("/datum p3 [fuel] in [src]")
	if(O[5])
		var/t19 = O[5]:p0(usr)
		W("t19 got [N(t19)]")
	sleep(0.2)
	if(O[4])
		var/t22 = O[4]:p3(new /datum/t("t23"))
		W("t22 got [N(t22)]")
	if(O[3])
		var/t24 = O[3]:p5()
		W("t24 got [N(t24)]")
/datum/proc/p4(a, b)
	if(fuel-- <= 0) return
	W("/datum p4 [fuel] in [src]")
	if(O[6])
		var/t26 = O[6]:p2(O[2], "x")
		W("t26 got [N(t26)]")
	W("t28 [src] u [N(usr)]")
	if(O[1]) del(O[1])
/datum/proc/p5(a, b)
	set waitfor = 0
	if(fuel-- <= 0) return
	W("/datum p5 [fuel] in [src]")
	return "t30"
	if(O[1]) del(O[1])
/datum/a/p0(a, b)
	if(fuel-- <= 0) return
	W("/datum/a p0 [fuel] in [src]")
	for(var/t32 in 1 to 3)
		W("t32 [N(O[t32])]")
		if(O[1])
			var/t33 = O[1]:p3()
			W("t33 got [N(t33)]")
	W("t35 [src] u [N(usr)]")
	O[1] = new /obj/c(null)
	W("t36")
	if(O[6])
		var/t37 = O[6]:p1()
		W("t37 got [N(t37)]")
/datum/a/p2(a, b)
	set waitfor = 0
	if(fuel-- <= 0) return
	W("/datum/a p2 [fuel] in [src]")
	p2(src)
	W("t39")
	try
		var/t41 = O[5]
		if(t41) del(t41)
		W("t41 [N(t41)]")
	catch(var/t40)
		W("t40 caught [istext(t40) ? t40 : "err"]")
		W("t42 [src] u [N(usr)]")
		spawn(0)
			one()
			W("t44")
	sleep(0)
	sleep(0.2)
/datum/a/p3(a, b)
	if(fuel-- <= 0) return
	W("/datum/a p3 [fuel] in [src]")
	if(O[3])
		var/t47 = O[3]:p5(src)
		W("t47 got [N(t47)]")
	p0(src)
	W("t49")
	try
		sleep(-1)
	catch(var/t50)
		W("t50 caught [istext(t50) ? t50 : "err"]")
		if(O[5]) del(O[5])
		var/datum/nd/t53 = new(O[5])
		t53 = null
		W("t53")
	. = ..()
	W("t54 after super")
/datum/a/p4(a, b)
	if(fuel-- <= 0) return
	W("/datum/a p4 [fuel] in [src]")
	. = "t55"
	sleep(-1)
/datum/b/p1(a, b)
	set waitfor = 0
	if(fuel-- <= 0) return
	W("/datum/b p1 [fuel] in [src]")
	sleep(0.2)
	W("t58 [src] u [N(usr)]")
	sleep(0.4)
/datum/b/p2(a, b)
	if(fuel-- <= 0) return
	W("/datum/b p2 [fuel] in [src]")
	sleep(0.6)
	sleep(-1)
/datum/b/p4(a, b)
	if(fuel-- <= 0) return
	W("/datum/b p4 [fuel] in [src]")
	if(O[1]) del(O[1])
	return src
	spawn(0.2)
		sleep(0.6)
		return one()
		if(O[1])
			var/t67 = O[1]:p1()
			W("t67 got [N(t67)]")
	. = ..()
	W("t69 after super")
/obj/c/p3(a, b)
	if(fuel-- <= 0) return
	W("/obj/c p3 [fuel] in [src]")
	usr = O[6]
	if(O[4])
		var/t71 = O[4]:p1(new /datum/t("t72"))
		W("t71 got [N(t71)]")
/mob/d/p0(a, b)
	if(fuel-- <= 0) return
	W("/mob/d p0 [fuel] in [src]")
	var/datum/nd/t73 = new(O[2])
	t73 = null
	W("t73")
	if(O[3])
		var/t74 = call(O[3], /datum/proc/p4)()
		W("t74 got [N(t74)]")
	. = ..()
	W("t76 after super")
/mob/d/p2(a, b)
	set waitfor = 0
	if(fuel-- <= 0) return
	W("/mob/d p2 [fuel] in [src]")
	return src
	del(src)
	W("t79 [src] u [N(usr)]")
	. = "t80"
/mob/d/p3(a, b)
	set waitfor = 0
	if(fuel-- <= 0) return
	W("/mob/d p3 [fuel] in [src]")
	W("t81 [src] u [N(usr)]")
	sleep(0)
	. = ..()
	W("t83 after super")
/obj/c/New(a, b)
	if(fuel-- <= 0) return
	W("new [fuel]")
	W("t84 [src] u [N(usr)]")
	O[4] = new /obj/c(null)
	W("t85")
/world/New()
	..()
	world.log << "round 0"
	fuel = 0
	O[1] = new /mob/d(null)
	O[2] = new /datum/a(null)
	O[3] = new /obj/c(null)
	O[4] = new /datum/a(null)
	O[5] = new /datum/a(null)
	O[6] = new /obj/c(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r0.0 ends [N(O[1]:p4())]")
	spawn(0) if(O[2]) W("r0.1 ends [N(O[2]:p2())]")
	spawn(0) if(O[3]) W("r0.2 ends [N(O[3]:p3())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 1"
	fuel = 0
	O[1] = new /obj/c(null)
	O[2] = new /obj/c(null)
	O[3] = new /datum/b(null)
	O[4] = new /datum/b(null)
	O[5] = new /mob/d(null)
	O[6] = new /obj/c(null)
	fuel = 50
	spawn(0) if(O[1]) W("r1.0 ends [N(O[1]:p2())]")
	spawn(0) if(O[2]) W("r1.1 ends [N(O[2]:p2())]")
	spawn(0.2) if(O[3]) W("r1.2 ends [N(O[3]:p2())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 2"
	fuel = 0
	O[1] = new /datum/b(null)
	O[2] = new /obj/c(null)
	O[3] = new /obj/c(null)
	O[4] = new /obj/c(null)
	O[5] = new /mob/d(null)
	O[6] = new /datum/a(null)
	fuel = 50
	spawn(0) if(O[1]) W("r2.0 ends [N(O[1]:p5())]")
	spawn(0) if(O[2]) W("r2.1 ends [N(O[2]:p3())]")
	spawn(0) if(O[3]) W("r2.2 ends [N(O[3]:p5())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 3"
	fuel = 0
	O[1] = new /obj/c(null)
	O[2] = new /datum/b(null)
	O[3] = new /datum/a(null)
	O[4] = new /datum/b(null)
	O[5] = new /datum/a(null)
	O[6] = new /datum/a(null)
	fuel = 50
	spawn(0) if(O[1]) W("r3.0 ends [N(O[1]:p5())]")
	spawn(0) if(O[2]) W("r3.1 ends [N(O[2]:p2())]")
	spawn(0.2) if(O[3]) W("r3.2 ends [N(O[3]:p4())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 4"
	fuel = 0
	O[1] = new /obj/c(null)
	O[2] = new /mob/d(null)
	O[3] = new /obj/c(null)
	O[4] = new /datum/b(null)
	O[5] = new /mob/d(null)
	O[6] = new /obj/c(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r4.0 ends [N(O[1]:p4())]")
	spawn(0) if(O[2]) W("r4.1 ends [N(O[2]:p2())]")
	spawn(0.2) if(O[3]) W("r4.2 ends [N(O[3]:p2())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 5"
	fuel = 0
	O[1] = new /datum/b(null)
	O[2] = new /mob/d(null)
	O[3] = new /datum/b(null)
	O[4] = new /datum/a(null)
	O[5] = new /datum/a(null)
	O[6] = new /datum/b(null)
	fuel = 50
	spawn(0) if(O[1]) W("r5.0 ends [N(O[1]:p3())]")
	spawn(0.2) if(O[2]) W("r5.1 ends [N(O[2]:p3())]")
	spawn(0.2) if(O[3]) W("r5.2 ends [N(O[3]:p4())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 6"
	fuel = 0
	O[1] = new /datum/a(null)
	O[2] = new /obj/c(null)
	O[3] = new /datum/a(null)
	O[4] = new /datum/a(null)
	O[5] = new /datum/a(null)
	O[6] = new /mob/d(null)
	fuel = 50
	spawn(0) if(O[1]) W("r6.0 ends [N(O[1]:p4())]")
	spawn(0) if(O[2]) W("r6.1 ends [N(O[2]:p1())]")
	spawn(0.2) if(O[3]) W("r6.2 ends [N(O[3]:p3())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 7"
	fuel = 0
	O[1] = new /datum/a(null)
	O[2] = new /obj/c(null)
	O[3] = new /obj/c(null)
	O[4] = new /obj/c(null)
	O[5] = new /obj/c(null)
	O[6] = new /obj/c(null)
	fuel = 50
	spawn(0) if(O[1]) W("r7.0 ends [N(O[1]:p5())]")
	spawn(0.2) if(O[2]) W("r7.1 ends [N(O[2]:p0())]")
	spawn(0.2) if(O[3]) W("r7.2 ends [N(O[3]:p4())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 8"
	fuel = 0
	O[1] = new /datum/b(null)
	O[2] = new /datum/a(null)
	O[3] = new /obj/c(null)
	O[4] = new /mob/d(null)
	O[5] = new /datum/b(null)
	O[6] = new /datum/a(null)
	fuel = 50
	spawn(0) if(O[1]) W("r8.0 ends [N(O[1]:p2())]")
	spawn(0) if(O[2]) W("r8.1 ends [N(O[2]:p5())]")
	spawn(0) if(O[3]) W("r8.2 ends [N(O[3]:p5())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 9"
	fuel = 0
	O[1] = new /datum/a(null)
	O[2] = new /datum/a(null)
	O[3] = new /datum/b(null)
	O[4] = new /mob/d(null)
	O[5] = new /obj/c(null)
	O[6] = new /mob/d(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r9.0 ends [N(O[1]:p5())]")
	spawn(0) if(O[2]) W("r9.1 ends [N(O[2]:p3())]")
	spawn(0) if(O[3]) W("r9.2 ends [N(O[3]:p0())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 10"
	fuel = 0
	O[1] = new /obj/c(null)
	O[2] = new /datum/b(null)
	O[3] = new /datum/a(null)
	O[4] = new /mob/d(null)
	O[5] = new /datum/b(null)
	O[6] = new /mob/d(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r10.0 ends [N(O[1]:p1())]")
	spawn(0) if(O[2]) W("r10.1 ends [N(O[2]:p1())]")
	spawn(0) if(O[3]) W("r10.2 ends [N(O[3]:p1())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 11"
	fuel = 0
	O[1] = new /datum/a(null)
	O[2] = new /obj/c(null)
	O[3] = new /datum/b(null)
	O[4] = new /datum/a(null)
	O[5] = new /mob/d(null)
	O[6] = new /obj/c(null)
	fuel = 50
	spawn(0) if(O[1]) W("r11.0 ends [N(O[1]:p2())]")
	spawn(0.2) if(O[2]) W("r11.1 ends [N(O[2]:p3())]")
	spawn(0.2) if(O[3]) W("r11.2 ends [N(O[3]:p3())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "end"
	shutdown()
