

var/gn = 0
var/gm = 600000
var/glimit = 3000000
/proc/lp(n)
	var/i = 0
	while(i < n)
		i++
		gn++
/proc/each_proc_under_the_limit()
	lp(gm)
	lp(gm)
	world.log << "calls done gn=[gn]"
/proc/spin()
	while(gn < glimit)
		gn++
	world.log << "spin done"
/proc/observe()
	world.log << "observer ran while spin is looping: [gn > 1048575 && gn < glimit]"
/world/New()
	..()
	world.log << "start"
	each_proc_under_the_limit()
	spawn(0) observe()
	spin()
	world.log << "New done"
