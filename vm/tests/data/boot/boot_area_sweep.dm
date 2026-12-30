// Thousands of turfs change areas through the areas' contents, also while a loop walks the area they leave.
#define WIDE 70
#define HIGH 60
/area/odd
/area/even
	var/arrivals = 0

/world/New()
	..()
	maxx = WIDE
	maxy = HIGH
	maxz = 1
	var/area/odd/odd = new
	var/area/even/even = new
	for(var/n = 0, n < WIDE * HIGH, n++)
		var/turf/tile = locate(n % WIDE + 1, round(n / WIDE) + 1, 1)
		if((tile.x + tile.y) % 2)
			odd.contents += tile
		else
			even.contents += tile
	world.log << "checkerboard: [odd.contents.len] and [even.contents.len]"
	for(var/turf/tile in odd)
		odd.contents.Remove(tile)
		even.contents.Add(tile)
		even.arrivals++
	world.log << "swept: [odd.contents.len] and [even.contents.len], [even.arrivals] moved"
	var/strays = 0
	for(var/turf/tile in block(locate(1, 1, 1), locate(WIDE, HIGH, 1)))
		strays += (tile.loc != even)
	world.log << "strays: [strays]"
	del(src)
