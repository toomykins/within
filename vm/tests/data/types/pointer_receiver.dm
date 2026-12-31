// The receiver register after an address is taken: &a.v leaves a in it, as reading a.v does.
/proc/say(t)
	world.log << t
/datum/a
	var/v = 1
	var/w = 2
	var/datum/a/kid
	var/list/l
/datum/a/proc/own()
	var/p = &v
	*p = 12
	return "[v] [w] [src.w]"
/datum/a/proc/other(datum/a/o)
	var/p = &o.v
	*p = 13
	return "[o.v] [w] [v]"
/datum/icon2
	var/pv
	var/name = "ic"
/datum/m
	var/datum/icon2/thr
	var/other = 4
	var/datum/m/deep
/datum/hud
	var/datum/m/mymob
/datum/hud/proc/setup()
	mymob.thr = new /datum/icon2
	mymob.thr.pv = &mymob.thr
	mymob.thr.name = "x"
	return "[mymob.thr.name] [mymob.other]"

/proc/k1(datum/a/o)
	var/p = &o.w
	*p = 12
	return "[o.v]"
/proc/k2(datum/a/o)
	var/x = 1
	var/p = &x
	*p = 12
	return "[o.v] [x]"
/proc/k3(datum/a/o)
	var/p = &o.v
	*p = 12
	var/t = o.v
	return "[t]"
/proc/k4(datum/a/o)
	var/p = &o.v
	*p = 12
	o.w = 7
	return "[o.w]"
/proc/k5(datum/a/o)
	var/p = &o.v
	var/t = *p
	return "[t] [o.w]"
/proc/k6(datum/a/o)
	var/p = &o.v
	*p = 12
	say("  between")
	return "[o.v]"
/proc/k7(datum/a/o)
	var/p = &o.v
	o.v += 2
	*p += 3
	o.v++
	*p = *p + o.v
	return "[o.v] [*p]"
/proc/k8(datum/a/o)
	var/p = &o.v
	return "[isnull(p)] [o.w]"
/proc/k9(datum/a/o)
	var/p = &o.v
	return "[isnull(p)] [length(o.l)] [o.kid?.v]"
/proc/two(datum/a/o, datum/a/b)
	b = new
	b.v = 100
	var/p = &o.v
	var/q = &b.v
	*p = *q
	*q = *p + b.w
	return "[o.v] [b.v] [o.w]"
/proc/chain(datum/a/o)
	var/p = &o.kid.v
	*p = 5
	return "[o.kid.v] [o.v]"
/proc/chain2(datum/a/o)
	var/p = &o.kid.v
	var/q = &o.kid.w
	*p = *q
	return "[o.kid.v] [o.w]"
/proc/elem(datum/a/o)
	var/i = 2
	var/p = &o.l[i]
	*p = 9
	return "[o.l[2]] [o.v]"
/proc/elem2(datum/a/o)
	var/list/l = o.l
	var/p = &l[1]
	l[1] = 8
	*p += 1
	return "[l[1]] [l[2]] [o.l[1]]"
/proc/later(datum/a/o)
	var/p = &o.v
	var/t = o.w
	o = new /datum/a
	o.v = 50
	*p = 60
	return "[o.v] [*p] [t]"
/proc/n1(datum/m/o)
	var/p = &o.thr
	return "[isnull(p)]"
/proc/n2(datum/m/o)
	var/p = &o.deep.other
	return "[*p] [o.other]"
/proc/n3(datum/m/o)
	var/x = "[*(&o.other)] [o.other]"
	return x
/proc/take(p, q)
	return "[*p] [*q]"
/proc/n4(datum/m/o)
	return take(&o.other, &o.other) + "[o.other]"
/proc/n5(datum/m/o)
	return take(&o.other, &o.deep.other) + "[o.other]"
/proc/set_to(p, v)
	*p = v
/proc/n6(datum/m/o)
	set_to(&o.other, 11)
	set_to(&o.deep.other, 12)
	return "[o.other] [o.deep.other]"
/proc/null1(datum/a/o)
	var/p = &o.v
	return "[o.w] [isnull(p)]"
/proc/null2(datum/a/o)
	var/p = &o.v
	o.w = 4
	return "[isnull(p)]"
/datum/a/proc/null3(datum/a/o)
	var/p = &o.v
	return "[o.w] [isnull(p)]"
/datum/a/proc/null4(datum/a/o)
	var/p = &o.v
	return "[w] [o?.w] [isnull(p)]"
/datum/a/proc/null5(datum/a/o)
	var/p = &o.v
	*p = 4
	return "[w]"

/proc/ask(p, o, on)
	try
		say("[p] [isnull(o) ? "null" : "it"]: [on ? call(on, p)(o) : call(p)(o)]")
	catch(var/exception/e)
		say("[p] [isnull(o) ? "null" : "it"]: ERROR [e.name]")

/proc/an_a()
	var/datum/a/o = new
	o.kid = new
	o.l = list(3, 4)
	return o

/world/New()
	..()
	for(var/s in list(/proc/k1, /proc/k2, /proc/k3, /proc/k4, /proc/k5, /proc/k6, /proc/k7, /proc/k8, /proc/k9, /proc/two, /proc/chain, /proc/chain2, /proc/elem, /proc/elem2, /proc/later, /proc/null1, /proc/null2))
		ask(s, an_a())
		ask(s, null)
	for(var/s in list("own", "other", "null3", "null4", "null5"))
		ask(s, an_a(), an_a())
		ask(s, null, an_a())
	var/datum/hud/h = new
	h.mymob = new
	h.mymob.deep = new
	h.mymob.deep.other = 9
	try
		say("hud [h.setup()]")
	catch(var/exception/e0)
		say("hud ERROR [e0.name]")
	for(var/s in list(/proc/n1, /proc/n2, /proc/n3, /proc/n4, /proc/n5, /proc/n6))
		ask(s, h.mymob)
		ask(s, null)
	del(world)
