// istype(x, /list), and arglist() with a list that was handed to New() and kept in a variable.
var/loud = 1

/datum/errand
	var/list/kept
	New(list/given, times = 2)
		world.log << "New: list [istype(given, /list)], length [length(given)], times [times]"
		if(istype(given, /list))
			kept = given
	proc/errand(who, what, how = "slowly")
		world.log << "nobody runs this"
	fetch
		errand(who, what, how = "slowly")
			world.log << "[who] fetches [what] [how]"
	proc/start()
		errand(arglist(kept))
		spawn(1)
			errand(arglist(kept))
			world.log << "again after a tick"

/obj/parcel
	name = "parcel"

/world/New()
	for(var/value in list(list(), list(1), "text", 4, /list, new /obj/parcel, null))
		world.log << "[isnull(value) ? "null" : value]: [istype(value, /list)]"
	var/obj/parcel/box = new
	var/datum/errand/fetch/one = new(list("Ann", box))
	one.start()
	var/datum/errand/fetch/two = new(list("how" = "fast", "who" = "Bob", "what" = box), loud)
	two.start()
	var/datum/errand/fetch/none = new
	world.log << "kept nothing: [isnull(none.kept)]"
	sleep(3)
	del(src)
