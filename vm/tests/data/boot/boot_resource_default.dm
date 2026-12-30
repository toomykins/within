/obj/o
	var/r = 'boot_res_a.txt'
	var/icon/i = 'boot_res_b.dmi'
	var/s = 'boot_res_a.txt'
/obj/o/sub
	r = 'boot_res_c.txt'
/proc/show(v)
	world.log << "[isnull(v)] [isfile(v)] [v]"
/world/New()
	var/obj/o/O = new()
	var/obj/o/sub/S = new()
	show(O.r)
	show(O.s)
	show(S.r)
	show(O.i)
	show('boot_res_a.txt')
	world.log << "eq [O.r == 'boot_res_a.txt'] [O.r == O.s] [S.r == 'boot_res_c.txt'] [S.r == O.r]"
	world.log << "init [isnull(initial(O.r))] [initial(S.r)]"
	del(src)
