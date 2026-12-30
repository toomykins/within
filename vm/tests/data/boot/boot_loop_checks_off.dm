// A world compiled with loop_checks = 0 reads 0 and never logs the notice.
var/gn = 0
/world
	loop_checks = 0

/proc/spin()
	while(gn < 3000000)
		gn++

/world/New()
	..()
	world.log << "loop_checks=[world.loop_checks]"
	spin()
	world.log << "spin done gn=[gn]"
	del(world)
