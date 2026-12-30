var/gn
var/gm = "mob"
/proc/t1()
	var/a = winget(gn, "map", "size")
	world.log << "winget null -> [a]"
/proc/t2()
	winset(gn, "map", "size=1x1")
	world.log << "winset null ok"
/proc/t3()
	var/b = alert(gn, "m", "t", "a")
	world.log << "alert null -> [b]"
/proc/t4()
	var/c = input(gn, "m") as text
	world.log << "input null -> [c]"
/proc/t5()
	var/d = winexists(gn, "map")
	world.log << "winexists null -> [d]"
/proc/t6()
	var/e = winget(world, "map", "size")
	world.log << "winget world -> [e]"
/proc/t7()
	var/f = winget(new /mob, "map", "size")
	world.log << "winget clientless mob -> [f]"
/proc/t8()
	var/g = winexists(new /mob, "map")
	world.log << "winexists clientless mob -> [g]"
/proc/t9()
	world << browse_rsc(null, "x")
	world.log << "browse_rsc null ok"
/proc/t10()
	var/g = winget(gm, "map", "size")
	world.log << "winget text -> [g]"
/proc/t11()
	var/h = alert("only message")
	world.log << "alert text -> [h]"
/proc/t12()
	var/h = alert(5, "m")
	world.log << "alert num -> [h]"
/proc/t13()
	world << output(null, "a.b")
	world << link(5)
	world.log << "link num ok"
/proc/t14()
	world << link("x")
	world.log << "link world ok"
/proc/t15()
	winset(new /mob, "map", "size=1x1")
	world.log << "winset mob ok"
/proc/t16()
	winset(world, "map", "size=1x1")
	world.log << "winset world ok"
/proc/t17()
	var/mob/m = new
	m << browse("x")
	m << link("x")
	m << output("a", "b.c")
	m << browse_rsc('ui_no_player.dm')
	world.log << "clientless mob outputs ok"
/proc/t18()
	gn << browse("x")
	world.log << "null browse ok"
/proc/t19()
	gn << output("a", "b.c")
	world.log << "null output ok"
/proc/t20()
	var/i = input(new /mob, "m") as text
	world.log << "input clientless mob -> [i]"
/proc/t21()
	var/i = alert(new /mob, "m", "t", "Yes", "No")
	world.log << "alert clientless mob -> [i]"
/proc/t22()
	winclone(gn, "window", "pp")
	world.log << "winclone null ok"
/proc/t23()
	winshow(gn, "pp", 1)
	world.log << "winshow null ok"
world/New()
	..()
	spawn(1)
		t1()
		t2()
		t3()
		t4()
		t5()
		t6()
		t7()
		t8()
		t9()
		t10()
		t11()
		t12()
		t13()
		t14()
		t15()
		t16()
		t17()
		t18()
		t19()
		t20()
		t21()
		t22()
		t23()
