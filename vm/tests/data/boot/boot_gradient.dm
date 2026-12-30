var/R = "#ff0000"
var/G = "#00ff00"
var/B = "#0000ff"
var/W = "#ffffff"
var/K = "#000000"
var/Bad = "zzz"
var/Nm = "red"
var/RA = "#ff000080"
var/g0 = 0
var/g1 = 1
var/g5 = 0.5
var/g25 = 0.25
var/g75 = 0.75
var/g10 = 10
var/g3 = 3
var/gn = null
var/gs = "0.5"
var/gloop = "loop"
var/gspace = "space"

/proc/say(label, v)
	world.log << "[label]: [v]"

/proc/t(label, v)
	say(label, v)

/proc/try1(label, a, b, c)
	try
		say(label, gradient(a, b, c))
	catch(var/exception/e)
		say(label, "ERR [e.name]")

/proc/try2(label, a, b, c, d, e2)
	try
		say(label, gradient(a, b, c, d, e2))
	catch(var/exception/e)
		say(label, "ERR [e.name]")

/proc/tryl(label, list/L, idx)
	try
		say(label, gradient(L, idx))
	catch(var/exception/e)
		say(label, "ERR [e.name]")

/proc/trynamed(label, a, b, sp, idx)
	try
		say(label, gradient(a, b, space = sp, index = idx))
	catch(var/exception/e)
		say(label, "ERR [e.name]")

/proc/trynamed2(label, a, b, idx)
	try
		say(label, gradient(a, b, index = idx))
	catch(var/exception/e)
		say(label, "ERR [e.name]")

/proc/trylast(label, a, b, idx, sp)
	try
		say(label, gradient(a, b, idx, space = sp))
	catch(var/exception/e)
		say(label, "ERR [e.name]")

/world/New()
	try1("rb .5", R, B, g5)
	try1("rb 0", R, B, g0)
	try1("rb 1", R, B, g1)
	try1("rb .25", R, B, g25)
	try1("rb .75", R, B, g75)
	try1("rw .5", R, W, g5)
	try1("name", Nm, B, g5)
	try1("bad color", Bad, B, g5)
	try1("alpha", RA, B, g5)
	try1("null mid", R, gn, g5)
	try1("idx str", R, B, gs)
	try1("idx null", R, B, gn)
	try1("one stop", R, g5, g5)
	try2("rgbw", R, G, B, W, g25)
	try2("rgbw .5", R, G, B, W, g5)
	try2("pos", g0, R, g10, B, g5)
	try2("pos 5", g0, R, g10, B, 5)
	try2("pos loop", g0, R, g1, gloop, g75)
	try2("loop 1.25", R, B, gloop, g1, 1.25)
	try2("loop 2.5", R, B, gloop, g1, 2.5)
	tryl("list rb", list(R, B), g5)
	tryl("list rgb", list(R, G, B), g75)
	tryl("list hsv", list("space" = 1, R, B), g5)
	tryl("list hsl", list("space" = 2, R, B), g5)
	tryl("list hcy", list("space" = 3, R, B), g5)
	tryl("list hsv g", list("space" = 1, G, K), g25)
	tryl("list hcy g", list("space" = 3, G, G), g5)
	tryl("list hsv k", list("space" = 1, R, K), g5)
	tryl("list hsl w", list("space" = 2, K, W), g5)
	tryl("list empty", list(), g5)
	tryl("list idx str", list(R, B), gs)
	tryl("nested", list(list(R, B)), g5)
	trynamed("named hsv", R, B, g1, g5)
	trynamed("named hsl", R, B, 2, g5)
	trynamed("named hcy", G, W, 3, g5)
	trynamed("named rgb", R, B, g0, g5)
	trynamed2("named idx", R, B, g5)
	trynamed2("named idx str", R, B, gs)
	trylast("last named", R, B, g5, g1)
	say("end", "done")
	del(src)
