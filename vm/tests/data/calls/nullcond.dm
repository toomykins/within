/datum/n
	var/name2 = "n"
	var/list/lk = null
	var/datum/n/other

/datum/n/proc/ident(x)
	return "[name2]:[x]"

/datum/n/proc/who()
	return name2

/proc/t1(datum/n/a, datum/n/b)
	var/r = a?.ident(b.name2)
	world.log << "t1 [r]"

/proc/t2(datum/n/a, datum/n/b)
	var/r = a?.ident(b?.name2)
	world.log << "t2 [r]"

/proc/t3(datum/n/a, datum/n/b)
	var/r = a?.other?.who()
	world.log << "t3 [r]"

/proc/t4(datum/n/a, datum/n/b, key)
	var/r = a.lk?[key]
	var/s = b.who()
	world.log << "t4 [isnull(r) ? "null" : r] [s]"

/proc/t5(datum/n/a, datum/n/b, key)
	var/r = a.lk?[key]
	var/s = a.name2
	var/t = b.who()
	world.log << "t5 [isnull(r) ? "null" : r] [s] [t]"

/proc/t6(datum/n/a, datum/n/b, key)
	if(!a.lk?[key])
		var/t = b.who()
		world.log << "t6 miss [t]"
	else
		world.log << "t6 hit"

/world/New()
	var/datum/n/a = new
	var/datum/n/b = new
	b.name2 = "bb"
	a.other = b
	a.lk = list("k" = 5)
	t1(a, b)
	t2(a, b)
	t3(a, b)
	t4(a, b, "k")
	t4(a, b, "z")
	t5(a, b, "k")
	t6(a, b, "z")
	t6(a, b, "k")
	a.lk = null
	t4(a, b, "k")
	t5(a, b, "k")
	t6(a, b, "k")
	del(src)
