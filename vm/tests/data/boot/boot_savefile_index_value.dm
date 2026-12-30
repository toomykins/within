// F[key] of a /savefile as a plain value: in text, in a condition, as an argument, and what is not there.
var/slot = "score"

/proc/twice(n)
	return n * 2

/world/New()
	..()
	var/savefile/notes = new
	world.log << "missing: [isnull(notes[slot])]"
	world.log << notes[slot]
	notes[slot] << 21
	notes["[slot]/names"] << list("Ann", "Bob")
	notes["odd \[2]"] << "brackets"
	world.log << "text [notes[slot]], argument [twice(notes[slot])], [notes[slot] > 20 ? "high" : "low"]"
	world.log << notes["odd \[2]"]
	var/list/names = notes["[slot]/names"]
	world.log << "list [length(names)]: [names[2]]"
	var/nothing = "unset"
	notes["odd \[3]"] >> nothing
	world.log << "read: [isnull(nothing) ? "null" : nothing]"
	del(src)
