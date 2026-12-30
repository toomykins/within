// Arithmetic and text edges that took the process down: x % -1 with the 64-bit minimum, and splicetext with bounds that
// are far outside the text.
var/BIGP = 1e30
var/BIGN = -1e30
var/M1 = -1
var/I32 = -2147483648
var/T = 7

/proc/say(x)
	world.log << x

/proc/tryit(label, v)
	say("[label]: [v]")

/world/New()
	say("start")
	tryit("bign%-1", BIGN % M1)
	tryit("7%-1", T % M1)
	tryit("-7%-1", -T % M1)
	var/s = "abc"
	var/a = 10
	var/b = 12
	var/c = -5
	var/d = 1
	var/e = 5
	tryit("splice 10,12", splicetext(s, a, b, "x"))
	tryit("splice 4,4", splicetext(s, 4, 4, "x"))
	tryit("splice 5,12", splicetext(s, e, b, "x"))
	tryit("splice -5,1", splicetext(s, c, d, "x"))
	tryit("splice 1,5", splicetext(s, d, e, "x"))
	tryit("splice 1,big", splicetext(s, d, BIGP, "x"))
	tryit("splice -big,2", splicetext(s, BIGN, 2, "x"))
	tryit("splice big,big", splicetext(s, BIGP, BIGP, "x"))
	tryit("splice -big,-big", splicetext(s, BIGN, BIGN, "x"))
	tryit("copytext big", copytext(s, BIGP, BIGP))
	tryit("copytext -big", copytext(s, BIGN, 2))
	spawn(0) tryit("splice 10,1", splicetext(s, a, d, "x"))
	spawn(0) tryit("int_min%-1", I32 % M1)
	sleep(5)
	say("end")
	del(world)
