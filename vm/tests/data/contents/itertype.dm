// for(var/T/x) with no `in` for what is not an atom: every datum of the type, or every client. Counts come from globals.
/datum/a
	var/nr
	New(n)
		nr = n
/datum/a/b
/obj/thing
/var/list/keep = list()

/proc/both()
	return "[count(1)] [count(2)]"

/proc/count(k)
	. = 0
	if(k == 1)
		for(var/datum/a/X)
			.++
	else
		for(var/datum/a/b/X)
			.++

/world/New()
	keep += new /datum/a(1)
	keep += new /datum/a/b(2)
	keep += new /datum/a(3)
	keep += new /obj/thing(null)
	world.log << "all and subtype: [both()]"
	var/order = ""
	for(var/datum/a/X)
		order += "[X.nr] "
	world.log << "order: [order]"
	var/n = 0
	for(var/client/C)
		n++
	world.log << "clients: [n]"
	n = 0
	for(var/datum/a/X)
		n++
		if(n < 5)
			keep += new /datum/a(10 + n)
	world.log << "made inside: [n]"
	n = 0
	for(var/datum/a/X)
		n++
		if(X.nr == 1)
			for(var/datum/a/Y in keep)
				if(Y.nr == 3)
					keep -= Y
					del(Y)
	world.log << "deleted inside: [n]"
	var/atoms = 0
	for(var/datum/D)
		if(istype(D, /atom))
			atoms++
	world.log << "atoms among datums: [atoms]"
	del(world)
