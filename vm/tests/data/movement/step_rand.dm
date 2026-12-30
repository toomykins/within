// get_step_rand(Ref): the share of draws that went each way, in bands (none < 0.4% < tiny < 5% < low < 25% < half < 75%
// < most), with walls, dense mobs and the map's edge around Ref. "null" counts a draw that found no step. The draws are
// random, so only the band is compared.

/turf/tplain { }
/turf/twall { density = 1 }
/area/ar1 { }
/mob/m1 { density = 1 }
/mob/ghost { density = 0 }

var/global/gn = 20000

/proc/band(f)
	if(f < 0.004) return "none"
	if(f < 0.05) return "tiny"
	if(f < 0.25) return "low"
	if(f < 0.75) return "half"
	return "most"

/proc/hist(mob/M, label)
	var/list/c = list("null" = 0)
	var/atom/start = M.loc
	for(var/i in 1 to gn)
		var/turf/R = get_step_rand(M)
		if(isnull(R))
			c["null"]++
		else
			var/d = "[get_dir(start, R)]"
			c[d] = (c[d] || 0) + 1
	var/s = "[label] dir=[M.dir]:"
	for(var/k in list("null", "1", "2", "4", "8", "5", "6", "9", "10"))
		var/n = c[k] || 0
		s += " [k]=[band(n / gn)]"
	world.log << s

/world/New()
	var/mob/m1/M = new(locate(5, 5, 1))
	for(var/d in list(1, 2, 4, 8, 5, 10))
		M.dir = d
		hist(M, "open")
	M.dir = NORTH
	new /turf/twall(locate(5, 6, 1))
	hist(M, "wall N")
	new /turf/twall(locate(6, 6, 1))
	new /turf/twall(locate(4, 6, 1))
	hist(M, "wall N NE NW")
	M.loc = locate(1, 1, 1)
	M.dir = WEST
	hist(M, "corner SW dir W")
	M.dir = SOUTH
	hist(M, "corner SW dir S")
	M.dir = NORTH
	hist(M, "corner SW dir N")
	M.loc = locate(1, 5, 1)
	M.dir = WEST
	hist(M, "edge W dir W")
	M.dir = NORTHWEST
	hist(M, "edge W dir NW")
	M.loc = locate(9, 9, 1)
	M.dir = EAST
	hist(M, "corner NE dir E")
	M.loc = locate(5, 5, 1)
	var/mob/m1/B1 = new(locate(5, 6, 1))
	del(B1)
	for(var/d in list(1, 2, 4, 8, 5, 10))
		if(d != 1 && d != 2 && d != 4 && d != 8 && d != 5 && d != 10) continue
		var/turf/T = get_step(M, d)
		new /mob/m1(T)
	M.dir = NORTH
	hist(M, "ringed by dense mobs")
	M.density = 0
	hist(M, "ringed, ref not dense")
	del(src)
