var/gs = "/a/proc"
/a
	proc/p1()
	proc/p2()
	verb/v1()
	var/x
/a/proc/zz()
/b
	parent_type = /a
	proc/p3()
	p1()
/c/proc/pc()
/proc/gp()
/proc/tests(list/L, lbl)
	var/s = ""
	for(var/I in L)
		s += "[I] "
	world.log << "[lbl] ([L.len]): [s]"
	if(0)
		var/I = L[1]
/world/New()
	tests(typesof(/a/proc), "a/proc")
	tests(typesof(/b/proc), "b/proc")
	tests(typesof(/a/verb), "a/verb")
	tests(typesof(/a), "a")
	tests(typesof(/c/proc), "c/proc")
	tests(typesof(gs), "str a/proc")
	tests(typesof(/b/proc, /a/verb), "multi")
	tests(typesof("/b/proc"), "str b/proc")
	var/a/o = new /b()
	tests(typesof(o.type), "b type")
	var/p = /a/proc/p2
	call(o, p)()
	call(o, "p3")()
	world.log << "p is [p]"
	del(src)
