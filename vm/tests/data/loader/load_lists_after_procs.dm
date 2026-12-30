// A type with procs of its own, then one whose vars start as associative lists.
/datum/seed
	var/kind = "oat"
	proc/grow()
		return "[kind] field"
	proc/called()
		return "one [kind]"

/datum/barn
	var/list/sacks = list("rye" = "dry rye")
	var/list/costs = list("oat" = 3, "rye" = 5)
	proc/called()
		return "the barn"
	proc/store(list/load)
		for(var/datum/seed/what in load)
			sacks[what.kind] ||= what.grow()
			var/line = "[costs[what.kind]] for [what.called()]"
			world.log << "[line], [sacks[what.kind]] in [called()]"
			costs[what.kind] ||= 1
			costs[what.kind] += sacks.len
			tell(what.kind)
	proc/tell(kind)
		world.log << "  [kind] is now [costs[kind]]"

/world/New()
	var/datum/barn/barn = new
	var/datum/seed/oat = new
	var/datum/seed/rye = new
	rye.kind = "rye"
	var/datum/seed/hop = new
	hop.kind = "hop"
	barn.store(list(oat, rye, oat, hop, rye, hop))
