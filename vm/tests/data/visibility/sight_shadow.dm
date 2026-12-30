/turf/wall
	density = 1
	opacity = 1
/turf/floor
/world/New()
	world.maxx = 21
	world.maxy = 21
	world.maxz = 1
	for(var/x = 1 to 21)
		for(var/y = 1 to 21)
			new /turf/floor(locate(x, y, 1))
	var/turf/C = locate(11, 11, 1)
	var/list/offs = list(1,0, 2,0, 3,0, 1,1, 2,1, 3,1, 3,2, 2,2, 4,1, 4,2, 4,3, 5,2, 1,2, 1,3, 5,1)
	for(var/i = 1 to offs.len step 2)
		var/a = offs[i]
		var/b = offs[i + 1]
		var/turf/W = locate(11 + a, 11 + b, 1)
		new /turf/wall(W)
		var/list/seen = list()
		for(var/turf/T in oview(7, C))
			seen["[T.x - 11],[T.y - 11]"] = 1
		var/s = ""
		for(var/dy = 7 to -7 step -1)
			var/row = ""
			for(var/dx = -7 to 7)
				var/k = "[dx],[dy]"
				if(dx == a && dy == b)
					row += "W"
				else if(dx == 0 && dy == 0)
					row += "@"
				else if(k in seen)
					row += "."
				else
					row += "x"
			s += row + "\n"
		world.log << "wall [a],[b]\n[copytext(s, 1, length(s))]"
		new /turf/floor(W)
	del(src)
