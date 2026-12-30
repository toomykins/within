// `list[key] += n` leaves nothing behind that a bare call after it could take for its object.
var/list/score = list()

/datum/player
	var/name = "Ann"
	var/points = 3
	proc/say(what)
		world.log << "[name]: [what]"
	proc/play(datum/player/other)
		score[other.name] += points
		say("gave [other.name] [points]")
		score[name] -= other.points
		say("paid [other.points]")
		var/list/mine = list("a" = 1)
		mine["a"] *= 5
		mine["b"] = other.points
		say("holds [mine["a"]] and [mine["b"]]")

// the same after a store through a parameter, where there is no src
/proc/fine(datum/player/who, much)
	score[who.name] -= much
	who.points = much + 1
	who.say("fined [much], next time [who.points]")
	score["bank"] += much
	who.say("the bank holds [score["bank"]]")

/world/New()
	var/datum/player/ann = new
	var/datum/player/bob = new
	bob.name = "Bob"
	bob.points = 8
	ann.play(bob)
	bob.play(ann)
	fine(bob, ann.points - 1)
	for(var/who in score)
		world.log << "[who] [score[who]]"
	del(src)
