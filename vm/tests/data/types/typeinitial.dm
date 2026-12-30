/datum/base
	var/k1
	var/k2 = "bn"
	var/list/k3 = list(1)
/datum/base/sub
	k1 = "S1"
	k2 = "S2"

/datum/holder
	var/datum/base/rel = null
	var/a
	var/b
	var/c
	var/d

// `d ||= rel::k1`: the right side moves the receiver register, and the bare store must still name src.
/datum/holder/proc/go()
	a = rel::k1
	b = src.rel::k1
	var/datum/base/loc_t = rel
	c = loc_t::k1
	d ||= rel::k1
	world.log << "a=[a] b=[b] c=[c] d=[d] k2=[rel::k2] pa=[rel:k1]"

/datum/holder/h1
	rel = /datum/base/sub

/proc/t1(t)
	var/r = t:k1
	world.log << "t:k1=[r]"
/proc/t2(t)
	world.log << "t:k2=[t:k2] [t:name] [t:type] [t:parent_type]"
/proc/t3(t)
	world.log << "len=[length(t:k3)] same=[t:k3 == t:k3]"
/proc/t4(t)
	t:k1 = "W"
	world.log << "after write [t:k1]"

/world/New()
	var/datum/holder/h = new /datum/holder/h1
	h.go()
	t1(/datum/base/sub)
	t1(/datum/base)
	t2(/datum/base/sub)
	t3(/datum/base/sub)
	t4(/datum/base/sub)
	t1(/datum/base/sub)
	del(src)
