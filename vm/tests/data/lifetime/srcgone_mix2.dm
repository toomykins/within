// Made at random: the same with throw and catch.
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
	W("t1 [src] u [N(usr)]")
	W("t2 [src] u [N(usr)]")
/datum/proc/p1(a, b)
	if(fuel-- <= 0) return
	W("/datum p1 [fuel] in [src]")
	W("t3 [src] u [N(usr)]")
	. = "t4"
	O[6] = new /mob/d(null)
	W("t5")
/datum/proc/p2(a, b)
	if(fuel-- <= 0) return
	W("/datum p2 [fuel] in [src]")
	for(var/t6 in list(O[2], O[5], src))
		W("t6 [N(t6)]")
		usr = O[4]
	O[3] = new /datum/a(null)
	W("t8")
/datum/proc/p3(a, b)
	if(fuel-- <= 0) return
	W("/datum p3 [fuel] in [src]")
	var/t9 = O[4]
	if(t9) del(t9)
	W("t9 [N(t9)]")
	p1(src)
	W("t10")
	W("t11 [src] u [N(usr)]")
	W("t12 [src] u [N(usr)]")
	del(src)
/datum/proc/p4(a, b)
	if(fuel-- <= 0) return
	W("/datum p4 [fuel] in [src]")
	O[3] = new /datum/b(null)
	W("t14")
	if(O[6])
		var/t15 = call(O[6], "p4")(usr)
		W("t15 got [N(t15)]")
	if(O[2])
		var/t17 = O[2]:p1(1)
		W("t17 got [N(t17)]")
	try
		spawn(0.2)
			usr = O[5]
			sleep(0.6)
			var/t23 = O[6]
			if(t23) del(t23)
			W("t23 [N(t23)]")
		usr = O[6]
	catch(var/t19)
		W("t19 caught [istext(t19) ? t19 : "err"]")
		try
			. = "t26"
			if(O[5]) del(O[5])
		catch(var/t25)
			W("t25 caught [istext(t25) ? t25 : "err"]")
			W("t28")
			if(O[3]) del(O[3])
			W("t30 [src] u [N(usr)]")
		var/list/t31 = list(O[2], src)
		one2(O[2])
		W("t31 [N(t31[1])] [N(t31[2])]")
	if(fuel%2) throw "t32"
/datum/proc/p5(a, b)
	if(fuel-- <= 0) return
	W("/datum p5 [fuel] in [src]")
	var/datum/nd/t33 = new(O[1])
	t33 = null
	W("t33")
	if(O[6]) del(O[6])
	sleep(0.2)
	. = "t36"
/datum/a/p0(a, b)
	if(fuel-- <= 0) return
	W("/datum/a p0 [fuel] in [src]")
	if(O[4]) del(O[4])
	try
		return one()
		if(O[3])
			var/t40 = O[3]:p4(O[2], "x")
			W("t40 got [N(t40)]")
	catch(var/t38)
		W("t38 caught [istext(t38) ? t38 : "err"]")
		if(O[4])
			var/t42 = O[4]:p0(O[2], "x")
			W("t42 got [N(t42)]")
		usr = O[6]
	for(var/t45 in list(O[1], O[4], src))
		W("t45 [N(t45)]")
		W("t46 [src] u [N(usr)]")
		sleep(0.4)
	W("t48 [src] u [N(usr)]")
/datum/a/p2(a, b)
	if(fuel-- <= 0) return
	W("/datum/a p2 [fuel] in [src]")
	if(O[5]) del(O[5])
	if(O[2])
		var/t50 = call(O[2], "p5")(usr)
		W("t50 got [N(t50)]")
	var/list/t52 = list(O[2], src)
	one2(O[3])
	W("t52 [N(t52[1])] [N(t52[2])]")
	. = ..()
	W("t53 after super")
/datum/a/p3(a, b)
	if(fuel-- <= 0) return
	W("/datum/a p3 [fuel] in [src]")
	one()
	W("t54")
	sleep(0.2)
	W("t56 [src] u [N(usr)]")
	. = ..()
	W("t57 after super")
/datum/b/p2(a, b)
	if(fuel-- <= 0) return
	W("/datum/b p2 [fuel] in [src]")
	usr = O[1]
	try
		usr = O[6]
		spawn(0.4)
			if(O[1]) del(O[1])
			W("t63")
			W("t64 [src] u [N(usr)]")
		O[2] = new /obj/c(null)
		W("t65")
	catch(var/t59)
		W("t59 caught [istext(t59) ? t59 : "err"]")
		if(O[5])
			var/t66 = O[5]:p3(new /datum/t("t67"))
			W("t66 got [N(t66)]")
		try
			if(O[3])
				var/t69 = O[3]:p3(1)
				W("t69 got [N(t69)]")
			if(O[1])
				var/t71 = O[1]:p4(1)
				W("t71 got [N(t71)]")
			if(O[4])
				var/t73 = O[4]:p1()
				W("t73 got [N(t73)]")
		catch(var/t68)
			W("t68 caught [istext(t68) ? t68 : "err"]")
			if(O[2])
				var/t75 = O[2]:p4()
				W("t75 got [N(t75)]")
			sleep(0.2)
		W("t78 [src] u [N(usr)]")
	. = ..()
	W("t79 after super")
/datum/b/p4(a, b)
	if(fuel-- <= 0) return
	W("/datum/b p4 [fuel] in [src]")
	W("t80 [src] u [N(usr)]")
	W("t81 [src] u [N(usr)]")
	if(O[3])
		var/t82 = O[3]:p3(usr)
		W("t82 got [N(t82)]")
/obj/c/p2(a, b)
	if(fuel-- <= 0) return
	W("/obj/c p2 [fuel] in [src]")
	if(O[5]) del(O[5])
	var/t85 = O[3]
	if(t85) del(t85)
	W("t85 [N(t85)]")
	sleep(0)
	sleep(0.6)
/mob/d/p2(a, b)
	if(fuel-- <= 0) return
	W("/mob/d p2 [fuel] in [src]")
	if(O[4])
		var/t88 = O[4]:p2(O[2], "x")
		W("t88 got [N(t88)]")
	W("t90 [src] u [N(usr)]")
	W("t91 [src] u [N(usr)]")
	for(var/t92 in list(O[4], O[5], src))
		W("t92 [N(t92)]")
		W("t93 [src] u [N(usr)]")
		W("t94 [src] u [N(usr)]")
		sleep(0.2)
	. = ..()
	W("t96 after super")
/mob/d/p4(a, b)
	if(fuel-- <= 0) return
	W("/mob/d p4 [fuel] in [src]")
	. = "t97"
	sleep(0)
	if(O[3])
		var/t99 = O[3]:p5()
		W("t99 got [N(t99)]")
	. = ..()
	W("t101 after super")
/mob/d/p5(a, b)
	if(fuel-- <= 0) return
	W("/mob/d p5 [fuel] in [src]")
	var/datum/nd/t102 = new(O[6])
	t102 = null
	W("t102")
	if(O[6])
		var/t103 = O[6]:p4(usr)
		W("t103 got [N(t103)]")
	if(O[5])
		var/t105 = O[5]:p0(O[2], "x")
		W("t105 got [N(t105)]")
	. = ..()
	W("t107 after super")
/datum/a/New(a, b)
	if(fuel-- <= 0) return
	W("new [fuel]")
	p1(src)
	W("t108")
/mob/d/New(a, b)
	if(fuel-- <= 0) return
	W("new [fuel]")
	if(O[2])
		var/t109 = O[2]:p3(new /datum/t("t110"))
		W("t109 got [N(t109)]")
	try
		if(O[2]) del(O[2])
		if(O[5]) del(O[5])
		O[1] = new /datum/a(null)
		W("t114")
	catch(var/t111)
		W("t111 caught [istext(t111) ? t111 : "err"]")
		W("t115 [src] u [N(usr)]")
		sleep(0)
		usr = O[1]
/world/New()
	..()
	world.log << "round 0"
	fuel = 0
	O[1] = new /obj/c(null)
	O[2] = new /datum/a(null)
	O[3] = new /obj/c(null)
	O[4] = new /datum/b(null)
	O[5] = new /datum/a(null)
	O[6] = new /datum/a(null)
	fuel = 50
	spawn(0) if(O[1]) W("r0.0 ends [N(O[1]:p3())]")
	spawn(0.2) if(O[2]) W("r0.1 ends [N(O[2]:p2())]")
	spawn(0.2) if(O[3]) W("r0.2 ends [N(O[3]:p4())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 1"
	fuel = 0
	O[1] = new /datum/a(null)
	O[2] = new /obj/c(null)
	O[3] = new /datum/a(null)
	O[4] = new /datum/a(null)
	O[5] = new /datum/a(null)
	O[6] = new /mob/d(null)
	fuel = 50
	spawn(0) if(O[1]) W("r1.0 ends [N(O[1]:p3())]")
	spawn(0) if(O[2]) W("r1.1 ends [N(O[2]:p2())]")
	spawn(0.2) if(O[3]) W("r1.2 ends [N(O[3]:p0())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 2"
	fuel = 0
	O[1] = new /datum/b(null)
	O[2] = new /datum/b(null)
	O[3] = new /datum/b(null)
	O[4] = new /datum/b(null)
	O[5] = new /datum/b(null)
	O[6] = new /obj/c(null)
	fuel = 50
	spawn(0) if(O[1]) W("r2.0 ends [N(O[1]:p2())]")
	spawn(0) if(O[2]) W("r2.1 ends [N(O[2]:p5())]")
	spawn(0) if(O[3]) W("r2.2 ends [N(O[3]:p2())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 3"
	fuel = 0
	O[1] = new /datum/a(null)
	O[2] = new /datum/a(null)
	O[3] = new /datum/a(null)
	O[4] = new /datum/a(null)
	O[5] = new /datum/b(null)
	O[6] = new /datum/a(null)
	fuel = 50
	spawn(0) if(O[1]) W("r3.0 ends [N(O[1]:p5())]")
	spawn(0) if(O[2]) W("r3.1 ends [N(O[2]:p0())]")
	spawn(0) if(O[3]) W("r3.2 ends [N(O[3]:p2())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 4"
	fuel = 0
	O[1] = new /datum/a(null)
	O[2] = new /obj/c(null)
	O[3] = new /datum/a(null)
	O[4] = new /datum/b(null)
	O[5] = new /obj/c(null)
	O[6] = new /mob/d(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r4.0 ends [N(O[1]:p2())]")
	spawn(0.2) if(O[2]) W("r4.1 ends [N(O[2]:p0())]")
	spawn(0.2) if(O[3]) W("r4.2 ends [N(O[3]:p3())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 5"
	fuel = 0
	O[1] = new /obj/c(null)
	O[2] = new /mob/d(null)
	O[3] = new /mob/d(null)
	O[4] = new /datum/a(null)
	O[5] = new /obj/c(null)
	O[6] = new /obj/c(null)
	fuel = 50
	spawn(0) if(O[1]) W("r5.0 ends [N(O[1]:p1())]")
	spawn(0) if(O[2]) W("r5.1 ends [N(O[2]:p4())]")
	spawn(0.2) if(O[3]) W("r5.2 ends [N(O[3]:p2())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 6"
	fuel = 0
	O[1] = new /mob/d(null)
	O[2] = new /datum/b(null)
	O[3] = new /obj/c(null)
	O[4] = new /obj/c(null)
	O[5] = new /obj/c(null)
	O[6] = new /datum/a(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r6.0 ends [N(O[1]:p5())]")
	spawn(0) if(O[2]) W("r6.1 ends [N(O[2]:p1())]")
	spawn(0.2) if(O[3]) W("r6.2 ends [N(O[3]:p4())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 7"
	fuel = 0
	O[1] = new /mob/d(null)
	O[2] = new /datum/a(null)
	O[3] = new /datum/a(null)
	O[4] = new /datum/a(null)
	O[5] = new /datum/b(null)
	O[6] = new /obj/c(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r7.0 ends [N(O[1]:p5())]")
	spawn(0.2) if(O[2]) W("r7.1 ends [N(O[2]:p2())]")
	spawn(0) if(O[3]) W("r7.2 ends [N(O[3]:p0())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 8"
	fuel = 0
	O[1] = new /mob/d(null)
	O[2] = new /mob/d(null)
	O[3] = new /datum/b(null)
	O[4] = new /datum/b(null)
	O[5] = new /mob/d(null)
	O[6] = new /datum/b(null)
	fuel = 50
	spawn(0) if(O[1]) W("r8.0 ends [N(O[1]:p1())]")
	spawn(0) if(O[2]) W("r8.1 ends [N(O[2]:p3())]")
	spawn(0.2) if(O[3]) W("r8.2 ends [N(O[3]:p1())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 9"
	fuel = 0
	O[1] = new /datum/b(null)
	O[2] = new /datum/b(null)
	O[3] = new /mob/d(null)
	O[4] = new /obj/c(null)
	O[5] = new /datum/b(null)
	O[6] = new /datum/b(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r9.0 ends [N(O[1]:p0())]")
	spawn(0) if(O[2]) W("r9.1 ends [N(O[2]:p5())]")
	spawn(0) if(O[3]) W("r9.2 ends [N(O[3]:p3())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 10"
	fuel = 0
	O[1] = new /datum/b(null)
	O[2] = new /datum/b(null)
	O[3] = new /datum/a(null)
	O[4] = new /mob/d(null)
	O[5] = new /mob/d(null)
	O[6] = new /mob/d(null)
	fuel = 50
	spawn(0) if(O[1]) W("r10.0 ends [N(O[1]:p3())]")
	spawn(0) if(O[2]) W("r10.1 ends [N(O[2]:p2())]")
	spawn(0) if(O[3]) W("r10.2 ends [N(O[3]:p0())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "round 11"
	fuel = 0
	O[1] = new /obj/c(null)
	O[2] = new /datum/a(null)
	O[3] = new /datum/b(null)
	O[4] = new /datum/a(null)
	O[5] = new /datum/b(null)
	O[6] = new /datum/b(null)
	fuel = 50
	spawn(0.2) if(O[1]) W("r11.0 ends [N(O[1]:p4())]")
	spawn(0.2) if(O[2]) W("r11.1 ends [N(O[2]:p4())]")
	spawn(0.2) if(O[3]) W("r11.2 ends [N(O[3]:p0())]")
	sleep(3)
	fuel = 0
	sleep(2)
	W("[N(O[1])] [N(O[2])] [N(O[3])] [N(O[4])] [N(O[5])] [N(O[6])]")
	world.log << "end"
	shutdown()
