// sleep()/spawn() turn a delay in deciseconds into ticks by floor(float(d) * float(100 / tick_ms)), minimum one,
// and not by a ceiling. Every delay from 0 to 3 in steps of 0.001 and the multiples of the tick lag with a
// hair added or taken off, read back from lists so the compiler cannot fold them. Printed: the tick count where it
// changes, and for the multiples of the tick lag.
world/tick_lag = SR_TL
var/list/ds = list()
var/list/lbl = list()
var/list/res_sleep = list()
var/list/res_spawn = list()
var/pending = 0
var/t0 = 0
proc/add(d, l)
	ds += d
	lbl += l
proc/one_sleep(i)
	sleep(ds[i])
	res_sleep[i] = round((world.time - t0) / world.tick_lag + 0.5)
	pending--
proc/one_spawn(i)
	spawn(ds[i])
		res_spawn[i] = round((world.time - t0) / world.tick_lag + 0.5)
		pending--
/world/New()
	var/tl = world.tick_lag
	for(var/i in 0 to 3000)
		add(i/1000, "m[i]")
	for(var/k in 1 to 12)
		var/e = k*tl
		add(e, "k[k]")
		add(e*1.000001, "k[k]+")
		add(e*0.999999, "k[k]-")
		add(e+0.5*tl, "k[k]+half")
		add(e-0.5*tl, "k[k]-half")
	for(var/i in 1 to 3)
		add(-i/10, "n[i]")
	for(var/i in 1 to ds.len)
		res_sleep += null
		res_spawn += null
	pending = ds.len * 2
	sleep(5)
	t0 = world.time
	for(var/i in 1 to ds.len)
		spawn(0) one_sleep(i)
		one_spawn(i)
	var/n = 0
	while(pending > 0 && n < 1000)
		sleep(1)
		n++
	world.log << "tick_lag=[world.tick_lag] pending=[pending]"
	var/prev = -1
	for(var/i in 1 to ds.len)
		var/l = lbl[i]
		var/changed = (res_sleep[i] != prev || res_spawn[i] != res_sleep[i])
		prev = res_sleep[i]
		if(changed || copytext(l, 1, 2) != "m")
			world.log << "[l] d=[ds[i]] sleep=[res_sleep[i]] spawn=[res_spawn[i]]"
	del(world)
