// A compiled /world/Error() gets every runtime error on top of the faulting proc, with its usr; ..() writes the
// report, an error inside the handler is logged as is, and an uncaught throw hands over the thrown value. Debug
// info (DEBUG, defined in the .dme) gives the trace its source line and the /exception its file and line.
// Reading a var of text, a number or a resource is an error, not null.
var/calls = 0
/mob/tester
	name = "Tester"

/world/Error(exception/e)
	calls++
	if(!istype(e))
		world.log << "ERR#[calls] not an exception: [e] usr=[usr]"
		return
	world.log << "ERR#[calls] name=\[[e.name]\] file=\[[e.file]\] line=\[[e.line]\] usr=[usr] world=[src == world]"
	world.log << "DESC<<[e.desc]>>"
	if(calls == 2)
		world.log << "calling parent"
		. = ..()
		world.log << "parent returned [.]"
	if(calls == 3)
		var/list/L = null
		L.Add(1)
	return 7

/datum/thing
	var/v
/datum/thing/proc/boom(a)
	var/datum/thing/T = null
	return T.v

/datum/thing/proc/caller2()
	var/r = boom(5)
	world.log << "caller2 resumed r=[r]"
	return 3

/datum/d
	var/line
/proc/rd(datum/d/D, tag)
	world.log << "[tag] -> [D.line]"

/proc/later()
	sleep(1)
	var/datum/thing/T = new
	T.boom(2)
	world.log << "later resumed usr=[usr]"

/world/New()
	..()
	var/datum/thing/T = new
	for(var/k in 1 to 4)
		world.log << "c2 -> [T.caller2()]"
	usr = new /mob/tester
	rd("plain", "text")
	var/n = 5
	rd(n, "num")
	rd('world_error.dme', "rsc")
	world.maxx = 2
	world.maxy = 2
	world.maxz = 1
	usr = new /mob/tester(locate(2, 1, 1))
	rd(n, "on a turf")
	var/obj/O = new(usr)
	usr = O
	rd(n, "in a mob")
	usr = new /datum/d
	rd(n, "datum")
	usr = null
	spawn(0)
		later()
	spawn(2)
		throw EXCEPTION("custom")
	spawn(3)
		throw "plain text"
	spawn(4)
		CRASH("crashmsg")
	spawn(5)
		try
			T.boom(1)
		catch(var/exception/x)
			world.log << "caught [x.name] [x.file] [x.line]"
	spawn(6)
		world.log << "calls=[calls]"
		shutdown()
