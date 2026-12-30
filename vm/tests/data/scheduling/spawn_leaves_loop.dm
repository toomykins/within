// `break` and `continue` in a spawned block that leave a loop around the spawn().
var/n = 0
/proc/brk()
	for(var/a = 1 to 3)
		spawn(0)
			world.log << "brk [a]"
			if(a < 9) break
			world.log << "not here"
		world.log << "brk loop [a]"
	world.log << "brk after"
/proc/cont()
	for(var/a = 1 to 3)
		spawn(0)
			if(++n > 40) return
			world.log << "cont [a]"
			if(a < 9) continue
			world.log << "not here"
		world.log << "cont loop [a]"
	world.log << "cont after"
/proc/cont2()
	for(var/a = 1 to 5 step 2)
		spawn(0)
			if(++n > 40) return
			world.log << "cont2 [a]"
			if(a < 9) continue
			world.log << "not here"
		world.log << "cont2 loop [a]"
	world.log << "cont2 after"
/proc/nest()
	. = 7
	var/x = 5
	for(var/a = 1 to 2)
		for(var/b = 1 to 2)
			spawn(0)
				if(++n > 40) return
				world.log << "nest [a] [b] [x]"
				if(a < 9) continue
			world.log << "nest loop [a] [b]"
	world.log << "nest after"
/proc/lst()
	for(var/a in list("p", "q", "r"))
		spawn(0)
			if(++n > 40) return
			world.log << "lst [a]"
			if(a) continue
	world.log << "lst after"
/proc/mix()
	for(var/a = 1 to 2)
		for(var/k in list("a", "b"))
			spawn(1)
				world.log << "mix [a] [k]"
				if(k == "a") continue
				world.log << "mix past [a] [k]"
				break
/world/New()
	..()
	brk()
	sleep(2)
	n = 0
	cont()
	sleep(2)
	n = 0
	cont2()
	sleep(2)
	n = 0
	nest()
	sleep(2)
	n = 0
	lst()
	sleep(2)
	mix()
	sleep(5)
	world.log << "done"
	shutdown()
