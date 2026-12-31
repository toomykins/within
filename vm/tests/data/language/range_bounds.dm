// for(i = lo to hi step s) with bounds and steps that are no numbers: each is `bad number` before the first iteration, the
// proc ends, and what it held goes in the order that Del() shows. Then the numbers a loop goes through.
/proc/up(lo, hi)
	var/h = 0
	for(var/i = lo to hi)
		h++
		if(h > 20) break
	return "[h]"
/proc/st(lo, hi, s)
	var/h = 0
	for(var/i = lo to hi step s)
		h++
		if(h > 20) break
	return "[h]"
/proc/chg(hi)
	var/h = 0
	for(var/i = 1 to hi)
		h++
		if(i == 2) i = null
		if(h > 20) break
	return "[h]"
/proc/say(t)
	world.log << t
/datum/n
	var/name
	var/datum/n/kid
/datum/n/New(n, k)
	name = n
	kid = k
/datum/n/Del()
	say("  Del [name] [refcount(src)]")
	..()
/proc/mk(n)
	return new /datum/n(n)
/world/Error(exception/e)
	say("ERROR [e.name]")
/proc/lo(a, hi)
	var/x = new /datum/n("local")
	for(var/i = mk("lower") to hi)
		say("body")
	return "end"
/proc/hi(a, l)
	var/x = new /datum/n("local")
	for(var/i = l to mk("upper"))
		say("body")
	return "end"
/proc/two(a)
	var/x = new /datum/n("local")
	for(var/i = mk("lower") to mk("upper"))
		say("body")
	return "end"
/proc/three(a)
	var/x = new /datum/n("local")
	for(var/i = mk("lower") to mk("upper") step (mk("step")))
		say("body")
	return "end"
/proc/stp(a)
	var/x = new /datum/n("local")
	for(var/i = 1 to 3 step (mk("step")))
		say("body")
	return "end"
/proc/stphi(a)
	var/x = new /datum/n("local")
	for(var/i = 1 to mk("upper") step 1)
		say("body")
	return "end"
/proc/stplo(a)
	var/x = new /datum/n("local")
	for(var/i = mk("lower") to 3 step 1)
		say("body")
	return "end"
/proc/reg(datum/n/a)
	var/x = new /datum/n("local")
	for(var/i = a.kid to mk("upper"))
		say("body")
	return "end"
/proc/inner(a)
	var/x = new /datum/n("local")
	for(var/o in list(new /datum/n("in list")))
		for(var/i = 1 to mk("upper"))
			say("body")
	return "end"
/proc/caught(a, mode)
	var/i = "before"
	var/x = new /datum/n("local")
	try
		switch(mode)
			if(1)
				for(i = mk("lower") to 3)
					say("body")
			if(2)
				for(i = 1 to mk("upper"))
					say("body")
			if(3)
				for(i = mk("lower") to mk("upper") step (mk("step")))
					say("body")
			if(4)
				for(i = 1 to 3 step 0)
					say("body")
			if(5)
				for(i = 1 to 3 step (mk("step")))
					say("body")
	catch(var/exception/e)
		say("  caught [e.name] i=[i]")
	say("  after i=[i]")
	return "end"
/proc/fine(l, h)
	var/t = ""
	var/k = 0
	for(var/i = l to h)
		t += " [num2text(i, 9)]"
		if(++k > 4) break
	return t
/proc/fines(l, h, s)
	var/t = ""
	var/k = 0
	var/i = "x"
	for(i = l to h step s)
		t += " [num2text(i, 9)]"
		if(++k > 4) break
	return "[t] end [num2text(i,9)]"
/proc/obj_i(datum/n/o, h)
	for(o.name = 1 to h)
		say("  name [o.name]")
	return "[o.name]"
/proc/nul_i(datum/n/o, h)
	for(o.name = 1 to h)
		say("body")
	return "done"
/proc/keeps()
	. = 9
	for(var/i = 1 to null)
		say("body")
/proc/kinds()
	var/list/v = list(0, 3, null, "7", list(1), src, /datum, "")
	var/list/n = list("0", "3", "null", "text", "list", "world", "path", "empty")
	for(var/k = 1 to v.len)
		say("lo [n[k]]: [up(v[k], 3)]")
		say("hi [n[k]]: [up(1, v[k])]")
		say("steplo [n[k]]: [st(v[k], 3, 1)]")
		say("stephi [n[k]]: [st(1, v[k], 1)]")
		say("step [n[k]]: [st(1, 3, v[k])]")
	say("both [up(null, null)]")
	say("chg [chg(3)]")
	say("keeps [keeps()]")
/proc/order()
	for(var/p in list(/proc/lo, /proc/hi))
		say("[p]")
		say(" = [call(p)(new /datum/n("arg"), 3)]")
	for(var/p in list(/proc/two, /proc/three, /proc/stp, /proc/stphi, /proc/stplo, /proc/inner))
		say("[p]")
		say(" = [call(p)(new /datum/n("arg"))]")
	say("reg")
	say(" = [reg(new /datum/n("arg", new /datum/n("arg's kid")))]")
	for(var/m = 1 to 5)
		say("caught [m]")
		say(" = [caught(new /datum/n("arg"), m)]")
	var/inf = text2num("inf")
	var/nan = text2num("nan")
	say("inf [inf] nan [nan]")
	var/list/v = list(list(1,3), list(0.1, 2.5), list(16777215,16777220), list(16777216,16777216), list(1, inf), list(inf, inf), list(-inf, 1), list(nan, 3), list(1, nan), list(3,1), list(-2, 0), list(0.3, 0.3), list(1.7, 1.7), list(0.0001,0.0001), list(100000.1, 100000.1), list(33.3,34.3))
	for(var/list/l in v)
		say("[num2text(l[1],9)] to [num2text(l[2],9)]:[fine(l[1], l[2])]")
	var/list/w = list(list(1,3,1), list(1,3,0), list(3,1,0), list(1,1,0), list(3,1,-1), list(0,1,0.3), list(1,3,-1), list(1,3,nan), list(1,3,inf), list(1, inf, inf), list(nan,3,1), list(1,nan,1), list(0.1,0.1,0.1), list(0.3,0.9,0.1), list(3,1,-0.7), list(16777216,16777219,1), list(1,3,-0.0), list(-1,-3,-1))
	for(var/list/l in w)
		say("[num2text(l[1],9)] to [num2text(l[2],9)] step [num2text(l[3],9)]:[fines(l[1], l[2], l[3])]")
	say("field [obj_i(new /datum/n("f"), 2)]")
	say("null field ok bound [nul_i(null, 2)]")
	say("null field bad bound [nul_i(null, null)]")
	say("null field empty [nul_i(null, 0)]")
/world/New()
	..()
	kinds()
	order()
	del(world)
