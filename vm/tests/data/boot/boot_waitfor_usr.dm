// usr is the caller's in what it calls: new, a plain proc, a proc that does not wait (waitfor = 0) before and after it
// sleeps, and an override of one that calls ..().
/mob/visitor

/datum/desk
	var/opened_by
	New(...)
		opened_by = usr
		world.log << "New: [usr], [args.len] arguments"
	proc/knock(how)
		set waitfor = 0
		world.log << "knock [how]: [usr]"
		sleep(1)
		world.log << "knock [how], later: [usr]"

/datum/desk/front
	knock(how)
		world.log << "front knock: [usr], opened by [opened_by]"
		..("[how] and softly")
		world.log << "front knock over: [usr]"

/proc/look()
	return "[usr]"

/world/New()
	..()
	world.log << "nobody: [isnull(usr)]"
	var/mob/visitor/guest = new
	guest.name = "Ann"
	usr = guest
	var/datum/desk/plain = new(1, 2)
	var/untyped = new /datum/desk/front("a", "b", "c")
	world.log << "look: [look()]"
	plain.knock("twice")
	world.log << "after: [look()]"
	untyped:knock("once")
	world.log << "after: [look()]"
	sleep(3)
	del(src)
