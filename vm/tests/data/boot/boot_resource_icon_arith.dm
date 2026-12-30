var/g = "#ff00ff"
var/gn = 2
var/gz = 0
var/gs = "hello"
var/gnull = null
/image/im
/proc/show(v)
	world.log << "null=[isnull(v)] file=[isfile(v)] icon=[isicon(v)] text=[v]"
/proc/t1()
	var/f = 'boot_res_b.dmi'
	f += gn
	world.log << "not reached 1"
/proc/t2()
	var/f = 'boot_res_b.dmi'
	f -= gs
	world.log << "not reached 2"
/proc/t3()
	var/f = 'boot_res_b.dmi'
	f /= gz
	world.log << "not reached 3"
/proc/t4()
	var/f = 'boot_res_b.dmi'
	f |= gnull
	world.log << "not reached 4"
/proc/t5()
	var/f = 'boot_res_b.dmi'
	var/x = f / gs
	world.log << "not reached 5"
/proc/t6()
	var/f = 'boot_res_b.dmi'
	f %= gn
	world.log << "not reached 6"
/proc/t7()
	var/f = 'boot_res_a.txt'
	f += g
	world.log << "not reached 7"
/world/New()
	world.log << "isicon dmi [isicon('boot_res_b.dmi')] txt [isicon('boot_res_a.txt')] file dmi [isfile('boot_res_b.dmi')] [isfile("boot_res_b.dmi")]"
	var/f = 'boot_res_b.dmi'
	var/a = f + g
	show(a)
	var/b = f + g
	world.log << "a==b [a == b] a==f [a == f]"
	show(f * gn)
	show(f / gn)
	show(f - g)
	show(f & g)
	show(f | g)
	show(f * g)
	var/image/I = new()
	I.icon = f
	I.icon += g
	world.log << "I.icon [isnull(I.icon)] [isicon(I.icon)]"
	I.icon *= gn
	world.log << "I.icon [isnull(I.icon)] [isicon(I.icon)]"
	var/c = a + g
	show(c)
	t1()
	t2()
	t3()
	t4()
	t5()
	t6()
	t7()
	del(src)
