// An area's contents take turfs and what stands on them: Add() moves a turf into the area with its occupants, and
// puts a loose movable on the area's first turf. A 5 by 2 board is split between two areas.
/area/north_side
/area/south_side
/obj/pebble

var/area/north_side/up
var/area/south_side/down

/proc/tell(what)
	var/list/lines = list()
	for(var/area/side in list(up, down))
		var/ground = 0
		for(var/thing in side.contents)
			ground += isturf(thing)
		lines += "[side.type]: [ground] of [length(side.contents)]"
	world.log << "[what] | [lines[1]] | [lines[2]]"

/proc/spot(atom/movable/what)
	return "[what.x],[what.y] in [what.loc.loc.type]"

/world/New()
	..()
	maxx = 5
	maxy = 2
	maxz = 1
	up = new
	down = new
	tell("nothing given out")
	for(var/turf/ground in block(locate(1, 1, 1), locate(5, 2, 1)))
		up.contents.Add(ground)
	tell("all to one")
	var/obj/pebble/first = new(locate(2, 1, 1))
	var/obj/pebble/second = new(locate(5, 2, 1))
	tell("two pebbles")
	for(var/column in 1 to 5)
		var/turf/ground = locate(column, 1, 1)
		up.contents.Remove(ground)
		down.contents.Add(ground)
	tell("bottom row given away")
	world.log << "first [spot(first)], second [spot(second)]"
	second.loc = locate(4, 1, 1)
	tell("second walked over")
	up.contents.Add(second)
	world.log << "second put back: [spot(second)]"
	tell("second put back")
	up.contents.Add(second)
	world.log << "put where it is: [spot(second)]"
	down.contents.Add(second)
	world.log << "put in the other: [spot(second)]"
	del(src)
