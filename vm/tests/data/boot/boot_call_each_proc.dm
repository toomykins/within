// The paths typesof(/type/proc) gives are what call(object, path)() runs. The object is in a global before its own
// New() is over, and what the procs write to it and to other globals is there afterwards.
var/datum/clock/hall
var/list/chimes

/datum/clock
	var/hour
	var/list/marks
	New()
		hall = src
		var/done = 0
		for(var/part in typesof(/datum/clock/proc))
			world.log << "[part]: a datum [istype(part, /datum)], a path [ispath(part)]"
			done += call(src, part)(done)
		world.log << "New ends with [done]"

/datum/clock/proc/set_hour(before)
	hour = 4 + before
	return 1

/datum/clock/proc/cut_marks(before)
	marks = list("I", "II", "III")
	world.log << "marks [hall.marks.len], [before] before"
	return 10

/datum/clock/proc/ring(before)
	chimes = list()
	for(var/n in 1 to hall.hour)
		chimes += "dong"
	return 100

/world/New()
	world.log << "no clock yet: [isnull(hall)] [isnull(hall?.hour)]"
	new /datum/clock
	world.log << "hour [hall.hour], marks [hall.marks?.len], chimes [chimes?.len]"
	del(src)
