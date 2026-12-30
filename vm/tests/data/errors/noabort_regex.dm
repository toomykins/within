

var/N = 17

/proc/say(x)
	world.log << x

/world/New()
	say("start")
	var/s = "ab"
	for(var/i in 1 to N)
		s += s
	var/regex/R = regex("(a|b)*")
	say("star [R.Find(s)] [length(R.match)]")
	var/regex/R2 = regex("(a|b)*c")
	say("starc [R2.Find(s + "c")] [length(R2.match)]")
	say("end")
	del(world)
