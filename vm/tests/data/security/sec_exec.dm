// shell(), call_ext() and the order fcopy() asks about its two paths. shell() with no argument says whether
// shell() may be used at all. A library that is not there still counts as a call_ext().
var/list/N = list("shell", "shell status", "shell none", "shell ok?", "call_ext", "call_ext arglist", "fcopy order",
	"fcopy order, dst inside")
var/sh = "exit 3"
var/lib = "no_such_library_zz"
var/list/A = list("x")

/world/New()
	for(var/i in 1 to N.len)
		spawn(i) op(i)
	spawn(40) del(world)

/proc/op(i)
	var/r
	switch(i)
		if(1)
			r = shell(sh)
		if(2)
			r = shell("true")
		if(3)
			var/none
			r = shell(none)
		if(4)
			r = shell()
		if(5)
			r = call_ext(lib, "f")("x")
		if(6)
			r = call_ext(lib, "f")(arglist(A))
		if(7)
			r = fcopy("../wsx/e.txt", "../wsx/e2.txt")
		if(8)
			r = fcopy("../wsx/e.txt", "inside.txt")
	world.log << "[N[i]] -> [r]"
