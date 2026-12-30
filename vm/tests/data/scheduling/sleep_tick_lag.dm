// sleep(world.tick_lag) is one tick at 30 fps, where tick_lag is 0.33 (not an exact number of milliseconds): in double
// arithmetic 0.33f * 100 / 33 is 1.00000004, which a ceiling turns into two ticks.

world
	fps = 30

var/global/gk = 1

/world/New()
	..()
	world.log << "tick_lag=[world.tick_lag] fps=[world.fps]"
	var/t0 = world.time
	for(var/i in 1 to 6)
		sleep(world.tick_lag * gk)
		world.log << "sleep(tick_lag) +[world.time - t0]"
		t0 = world.time
	spawn(world.tick_lag * gk)
		world.log << "spawn(tick_lag) +[world.time - t0]"
	sleep(5)
	del(world)
