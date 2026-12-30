// `list[key] ||= other.make()` calls make() only when the entry is empty. Whether it ran or was skipped, what follows
// uses the right object: a call on the one whose field was the key of a lookup, a bare call on src.
/datum/fruit
	var/label = "plum"
	proc/cook()
		return "[label] jam"
	proc/title()
		return "a [label]"

/datum/shelf
	var/list/jars = list()
	var/list/prices = list()
	proc/title()
		return "the shelf"
	proc/stock(list/basket)
		for(var/datum/fruit/what in basket)
			jars[what.label] ||= what.cook()
			var/offer = "[prices[what.label]] for [what.title()]"
			world.log << "[offer], [jars[what.label]] on [title()]"
			prices[what.label] ||= 1
			prices[what.label] += jars.len
			say(what.label)
	proc/say(label)
		world.log << "  [label] is now [prices[label]]"

/world/New()
	var/datum/shelf/shelf = new
	var/datum/fruit/plum = new
	var/datum/fruit/pear = new
	pear.label = "pear"
	var/datum/fruit/fig = new
	fig.label = "fig"
	shelf.jars["pear"] = "old pear jam"
	shelf.prices["plum"] = 3
	shelf.prices["pear"] = 5
	shelf.stock(list(plum, pear, plum, fig, pear, fig))
	del(src)
