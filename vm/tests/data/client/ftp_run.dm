// ftp() and run() output: 0x08 pops (target, file, name), 0x09 pops (target, file). Neither has a client to send to
// here, so what is observable is which argument types are a file.

var/global/gn = "a.txt"
var/global/gnm = "named"
var/global/glo = 0
var/global/ghi = 1
var/global/gk = 1

/proc/pp()
	return 1

/mob/m1
/datum/dd

/world/New()
	var/mob/m1/M = new
	var/f = file(gn)
	var/list/cases = list("null", "num", "str", "list", "path", "icon", "rsc", "mob", "datum", "file", "savefile", "regex", "image", "world", "sound", "obj", "alist", "matrix", "database", "exception", "proc", "vector", "anon", "missing")
	var/list/vals = list(null, 12, gn, list(1), /mob, new /icon('a1.dmi'), 'a1.dmi', M, new /datum/dd, f, new /savefile("/tmp/within_ftp_probe.sav"), regex("a"), image('a1.dmi'), world, sound('a1.dmi'), new /obj, alist(), matrix(), new /database, new /exception("x"), /proc/pp, vector(1, 2, 3), new /datum/dd, file("nosuch.xyz"))
	for(var/i in 1 to cases.len)
		try
			M << ftp(vals[i])
			world.log << "ftp [cases[i]] ok"
		catch(var/e)
			world.log << "ftp [cases[i]] ERR [e:name]"
		try
			M << run(vals[i])
			world.log << "run [cases[i]] ok"
		catch(var/e2)
			world.log << "run [cases[i]] ERR [e2:name]"
		try
			M << ftp(f, vals[i])
			world.log << "ftpname [cases[i]] ok"
		catch(var/e3)
			world.log << "ftpname [cases[i]] ERR [e3:name]"
	null << ftp(f)
	null << run(f)
	world << ftp(f)
	world << run(f)
	world.log << "targets ok"
	del(src)
