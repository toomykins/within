// A pointer that leads back to itself: each use of it ends in a runtime error.
/datum/proc/foo()

/proc/looped()
	var/p
	var/q = &p
	p = &q
	return p

/proc/test(which)
	try
		var/datum/D = looped()
		var/list/L = D
		switch(which)
			if(1) world.log << "read [D.tag]"
			if(2) D.tag = "x"
			if(3) world.log << "element [L[1]]"
			if(4) L[1] = 5
			if(5) D.foo()
			if(6) call(D, "foo")()
		world.log << "[which] went on"
	catch(var/exception/E)
		world.log << "[which] [E.name]"

/proc/self(which)
	try
		var/p
		p = &p
		var/datum/D = p
		var/list/L = p
		switch(which)
			if(1) world.log << "read [D.tag]"
			if(2) D.tag = "x"
			if(3) world.log << "element [L[1]]"
			if(4) L[1] = 5
			if(5) D.foo()
			if(6) call(D, "foo")()
		world.log << "[which] went on"
	catch(var/exception/E)
		world.log << "[which] [E.name]"

/world/New()
	..()
	for(var/i in 1 to 6)
		test(i)
		self(i)
	shutdown()
