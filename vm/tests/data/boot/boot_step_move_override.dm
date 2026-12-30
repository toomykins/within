// step() and step_towards() move through the atom's own Move(), and what stands in the way is given to Bump() before
// ..() returns.
/obj/post
	density = 1
/mob/walker
	density = 1
	var/hits = 0
	Move(turf/goal, heading)
		var/asked = "[x],[y] to [goal?.x],[goal?.y] heading [heading]"
		var/before = hits
		. = ..()
		world.log << "[asked]: [. ? "went" : "stayed"], [hits - before] hit"
	Bump(atom/what)
		hits++
		world.log << "  hit [what.type]"

/world/New()
	..()
	maxx = 4
	maxy = 2
	maxz = 1
	var/mob/walker/who = new(locate(1, 1, 1))
	new /obj/post(locate(3, 1, 1))
	world.log << "step: [step(who, EAST)]"
	world.log << "step: [step(who, EAST)]"
	world.log << "towards: [step_towards(who, locate(4, 1, 1))]"
	world.log << "towards: [step_towards(who, locate(2, 2, 1))]"
	world.log << "over the edge: [step(who, NORTH)]"
	world.log << "at [who.x],[who.y] facing [who.dir]"
	del(src)
