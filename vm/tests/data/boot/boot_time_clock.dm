


world
	loop_checks = 0
var/g = 0
/proc/L(msg)
	world.log << "[msg]"
/proc/tod()
	return world.timeofday
/proc/blockfor(ds)
	var/r0 = world.timeofday
	while(world.timeofday - r0 < ds)
		var/i = 0
		while(i < 5000)
			i++
/world/New()
	..()
	g = 1
	var/t0 = world.time
	var/w0 = world.timeofday
	var/rt0 = world.realtime
	blockfor(10 * g)
	L("1s block in New: world.time moved [world.time - t0], timeofday moved [world.timeofday - w0 >= 10]")
	L("timeofday is a day offset: [world.timeofday >= 0 && world.timeofday < 864000] realtime is the date: [rt0 > 8000000000]")
	L("timeofday has 1/16 ds steps: [world.timeofday * 16 == round(world.timeofday * 16)]")
	L("tick_usage before the first tick: [world.tick_usage > 1000000000000]")
	spawn(g - 1)
		early()
/proc/early()
	// A spawn(0) runs before the first tick.
	L("spawn(0) in New: time [world.time] usage huge [world.tick_usage > 1000000000000]")
	blockfor(10 * g)
	L("1s block in a spawn(0): time [world.time]")
	sleep(g)
	L("sleep(1) after the blocked boot: time [world.time] usage reset [world.tick_usage < 5]")
	sleep(g)
	L("sleep(1): time [world.time]")
	var/t0 = world.time
	for(var/n in 1 to 1000)
		sleep(g - 1)
	L("1000 sleep(0) once ticking: time moved [world.time - t0]")
	// An overrun is one tick, not the wall time it took.
	t0 = world.time
	var/w0 = world.timeofday
	blockfor(10 * g)
	sleep(g)
	sleep(g)
	sleep(g)
	L("1s block then 3 sleeps: time moved [world.time - t0] timeofday moved at least 10 [world.timeofday - w0 >= 10]")
	del(world)
