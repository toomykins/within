// The id table holds 2^24 objects.

var/list/keep
var/N = 17000000

/proc/say(x)
	world.log << x

/world/New()
	say("start")
	spawn(0) fill()
	sleep(2)
	say("alive after, kept [keep.len > 16000000 ? "many" : "few"]")
	keep = null
	say("end")
	del(world)

/proc/fill()
	set background = 1
	keep = list()
	for(var/i in 1 to N)
		keep += new /datum
	say("not reached")
