// A bare call means src, whatever the statement before it used as its object: a call through a variable, a store to
// another object's field, a `?.` call, or a condition that assigns.
/datum/bell
	var/tone = "low"
	var/datum/bell/next
	proc/ring(who)
		world.log << "[tone] bell, rung by [who]"
	proc/ready()
		return tone != "cracked"

/datum/ringer
	var/tone = "ringer"
	var/pulls = 0
	proc/ring(who)
		world.log << "WRONG: [who]"
	proc/pull()
		pulls++
		return pulls
	proc/work(datum/bell/start)
		var/datum/bell/at = start
		while(at && pull() < 9)
			at.tone = "[at.tone]+"
			rest()
			if(at.ready() && pull())
				at.ring(tone)
			at?.next?.ring("the neighbour")
			rest()
			var/datum/bell/after
			if((after = at.next) && pull())
				at = after
				rest()
				continue
			at = null
		world.log << "[pulls] pulls"
	proc/rest()
		world.log << "[tone] rests after [pulls]"

// where there is no src: a list's element grows, then an object is written to and called
var/yes = 1
/proc/tour(list/bells)
	var/list/heard = list("whole" = 0, "cracked" = 0)
	for(var/n in 1 to bells.len)
		var/datum/bell/at = bells[n]
		at.tone = (n % 2) ? "warm" : "cracked"
		if(at.ready() == yes)
			at.ring("the tour")
			heard["whole"] += n
		else
			heard["cracked"] += n
	world.log << "whole [heard["whole"]], cracked [heard["cracked"]]"

/world/New()
	..()
	var/datum/bell/one = new
	one.next = new
	one.next.tone = "high"
	var/datum/ringer/person = new
	person.work(one)
	person.work(null)
	tour(list(one, new /datum/bell, one.next))
	del(src)
