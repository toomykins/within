var/p = "boot_res_a.txt"
var/q = "boot_nope.txt"
/world/New()
	var/f = file(p)
	world.log << "[isfile(f)] [f] [isnull(f)] [istext(f)]"
	var/g = file(q)
	world.log << "[isfile(g)] [g] [isnull(g)]"
	world.log << "[isfile(p)]"
	del(src)
