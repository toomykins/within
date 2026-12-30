var/gl
/datum/other
	var/x = 1
	proc/Exited(a)
		world.log << "other Exited"
/obj/a
	var/datum/other/oth
	var/list/L
	proc/Moved(a)
		world.log << "Moved on [type] a=[a]"
	proc/Health()
		world.log << "Health on [type]"
		return 0
	proc/Run()
		world.log << "Run on [type]"
		return 5
	proc/doit(datum/other/o)
		o.Exited(src)
		Moved(1)
		var/q = o.x
		if(!Health())
			world.log << "unhealthy"
		if(Run() <= 0)
			world.log << "run<=0"
		world.log << "q [q]"
	proc/dolist()
		var/list/k = list(1, 2)
		var/n = k.len
		k.Add(3)
		Moved(2)
		var/r = Run()
		world.log << "n [n] r [r]"
/world/New()
	var/obj/a/A = new()
	A.doit(new /datum/other())
	A.dolist()
	del(src)
