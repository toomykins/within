

var/BIGN = 2000000000
var/OK = 1000

/proc/say(x)
	world.log << x

/world/New()
	say("start")
	var/list/K = list(1, 2, 3)
	K.len = BIGN
	say("grown -> [K.len]")
	var/list/L = list()
	L.len = OK
	say("ok -> [L.len]")
	L.len = BIGN
	say("again -> [L.len]")
	var/list/M = new/list(OK)
	say("new ok -> [M.len]")
	spawn(0) m2()
	sleep(2)
	var/list/P = list(1, 2, 3)
	P.len = 2
	say("shrunk -> [P.len]")
	say("end")
	del(world)

/proc/m2()
	var/list/M = new/list(BIGN)
	say("new big -> [M.len]")
