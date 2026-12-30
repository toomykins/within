

var/g0 = 0
var/wit = 0
/proc/L(msg)
	world.log << "[msg]"
/proc/chunk()
	var/i = 0
	while(i < 20000)
		i++
/proc/spinto(T)
	while(world.tick_usage < T)
		chunk()
/proc/witness()
	wit++
/proc/bump()
	return world.tick_usage
/world/New()
	..()
	g0 = 1

	L("boot usage huge: [world.tick_usage > 1000000000000]")
	spawn(g0)
		main()
/proc/main()
	L("first tick starts near zero: [world.tick_usage < 5]")
	var/u0 = world.tick_usage
	spinto(150)
	var/u1 = world.tick_usage
	L("spin passes 100, uncapped: [u1 >= 150] rises: [u1 > u0]")
	var/t0 = world.time
	sleep(g0)
	L("next tick: time +1 [world.time - t0 == 1] usage reset [world.tick_usage < 5]")
	// An overrun is not made up: one tick, however long it ran.
	t0 = world.time
	spinto(500)
	sleep(g0)
	L("after a 500 percent tick: time +1 [world.time - t0 == 1] usage reset [world.tick_usage < 5]")
	// Same work, half the tick_lag: twice the usage.
	var/a = 0
	var/b = 0
	var/tl = world.tick_lag
	sleep(g0)
	for(var/n in 1 to 40)
		chunk()
	a = world.tick_usage
	world.tick_lag = tl / 2
	L("tick_lag write reads back: [world.tick_lag == tl / 2] fps: [world.fps]")
	sleep(g0)
	sleep(g0)
	for(var/n in 1 to 40)
		chunk()
	b = world.tick_usage
	L("half the tick_lag, about twice the usage: [b > a * 1.5 && b < a * 2.6]")
	world.fps = 10 * g0
	L("fps write sets tick_lag: [world.tick_lag] fps: [world.fps]")
	sleep(g0)
	// sleep(-1) never yields: not at zero usage, not at 400; a ready spawn(0) and a due sleeper stay unrun.
	for(var/T in list(0, 400))
		sleep(g0)
		wit = 0
		t0 = world.time
		spawn(g0 - 1)
			witness()
		spinto(T)
		sleep(-1)
		L("sleep(-1) at [T]: witness ran [wit] dtime [world.time - t0]")
		sleep(g0 - 1)
		L("sleep(0) then runs the witness: [wit]")
	// The MC's pattern: yield when over a limit, so a long job is cut into ticks.
	sleep(g0)
	t0 = world.time
	var/cuts = 0
	for(var/k in 1 to 6)
		spinto(60)
		if(world.tick_usage > 50)
			cuts++
			sleep(world.tick_lag)
	L("a CHECK_TICK-style loop cut into ticks: [cuts] cuts, [world.time - t0 >= 6] ticks")
	// world.cpu is the mean final usage of the last 16 ticks: the heavy ticks above are in it.
	L("cpu sees the load: [world.cpu > 20]")
	// A thing that blocks the thread for a whole tick and more is one tick of usage, then a normal tick.
	del(world)
