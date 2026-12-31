// What a proc still holds when an error or a return ends it goes in this order: the loops it is in, its locals, its operands,
// the receiver register, usr, src, the arguments and the return value. An error's caller gets the return value.
/proc/say(t)
	world.log << t
/datum/n
	var/name
	var/datum/n/kid
/datum/n/New(n, k)
	name = n
	kid = k
/datum/n/Del()
	say("  Del [name]")
	..()
/world/Error(exception/e)
	say("  ERROR [e.name]")
/proc/mk(n)
	return new /datum/n(n)
/proc/f3(a, b, c)
	return 1
/proc/one()
	return 1
/proc/register(a)
	var/x = mk("local")
	var/datum/n/c = mk("register")
	var/t = c.name
	c = null
	return f3(mk("op1"), mk("op2"), t / 0)
/proc/in_loops(a)
	var/x = mk("local")
	for(var/o in list(mk("in list")))
		for(var/p in list(mk("in list 2")))
			return f3(mk("op1"), mk("op2"), one() / 0)
/proc/out_of_loops(a)
	var/x = mk("local")
	for(var/o in list(mk("in list")))
		for(var/p in list(mk("in list 2")))
			return 5
/proc/with_dot(a)
	. = mk("dot")
	var/x = mk("local")
	return f3(mk("op1"), one() / 0)
/proc/with_all(a)
	. = mk("dot")
	var/x = mk("local")
	src = mk("src")
	usr = mk("usr")
	return f3(mk("op1"), one() / 0)
/proc/args_set(a)
	var/x = mk("local")
	args[1] = mk("into args")
	usr = mk("usr")
	return 5
/datum/n/proc/member(a)
	var/x = mk("local")
	return f3(mk("op1"), one() / 0)
/proc/three_loops(a)
	var/x = mk("local")
	for(var/i in list(mk("1a"), mk("1b"), mk("1c")))
		for(var/j in list(mk("2a"), mk("2b"), mk("2c")))
			for(var/k in list(mk("3a"), mk("3b"), mk("3c")))
				return "three"
/proc/four_loops(a)
	var/x = mk("local")
	for(var/i in list(mk("1a"), mk("1b"), mk("1c")))
		for(var/j in list(mk("2a"), mk("2b"), mk("2c")))
			for(var/k in list(mk("3a"), mk("3b"), mk("3c")))
				for(var/l in list(mk("4a"), mk("4b"), mk("4c")))
					return "four"
/proc/range_loop(a)
	var/x = mk("local")
	for(var/i in list(mk("1a"), mk("1b"), mk("1c")))
		for(var/j = 1 to 3)
			for(var/k in list(mk("3a"), mk("3b"), mk("3c")))
				return "range"
/proc/index_register(a)
	var/datum/n/r = mk("register")
	var/t = r.name
	r = null
	var/list/l = list("a" = 1)
	l[mk("index")] ||= 5
	l = null
	usr = mk("usr")
	return "idx"
/proc/left_registers(a)
	src = mk("src")
	usr = mk("usr")
	. = mk("dot")
	var/datum/n/x = mk("regd")
	var/t = x.name
	x = null
	var/y
	y = mk("last")
/proc/left_args(a)
	src = mk("src")
	usr = mk("usr")
	. = mk("dot")
	var/datum/n/x = mk("regd")
	var/t = x.name
	x = null
	var/y = args
	y[1] = mk("replaced arg")
	y = mk("last")
/proc/everything(a, b)
	src = mk("src")
	usr = mk("usr")
	. = mk("dot")
	var/datum/n/x = mk("regd")
	var/t = x.name
	x = null
	var/list/l = list(1)
	l[mk("idx")] = 5
	for(var/o in list(mk("in 1"), mk("in 2")))
		for(var/q in list(mk("in 3"), mk("in 4")))
			var/y = mk("last")
			f3(mk("op1"), mk("op2"), one() / 0)
/proc/returns_one(a, b)
	src = mk("src")
	usr = mk("usr")
	. = mk("dot")
	var/list/l = list(mk("e1"), mk("e2"), mk("e3"))
	var/z = mk("z")
	for(var/o in l)
		l = null
		return mk("returned")
/proc/stored(a)
	src = mk("src")
	usr = mk("usr")
	. = mk("dot")
	var/datum/n/h = mk("h")
	h.kid = mk("stored last")
/proc/stored_then_error(a)
	src = mk("src")
	usr = mk("usr")
	. = mk("dot")
	var/datum/n/h = mk("h")
	h.kid = mk("stored last")
	return f3(1, 2, one() / 0)
/proc/r1()
	. = 5
	return one() / 0
/proc/r2()
	. = 5
	r1()
	. += 1
	var/datum/n/z
	z.name = 3
/proc/r3()
	return one() / 0
/datum/k/New()
	. = 5
	var/x = one() / 0
/datum/n/proc/r5()
	. = 6
	return one() / 0
/datum/n/s/r5()
	. = ..()
	. += 1
	one() / 0
	return 100
/proc/r6()
	set waitfor = 0
	. = 9
	sleep(1)
	. = 10
	return one() / 0
/proc/r7()
	. = 9
	sleep(1)
	. = 10
	return one() / 0
/proc/r9()
	. = 5
	return r1() + null
/proc/go(p)
	say("[p]")
	say(" = [call(p)(mk("arg"), mk("arg2"))]")
/world/New()
	..()
	for(var/p in list(/proc/register, /proc/in_loops, /proc/out_of_loops, /proc/with_dot, /proc/with_all, /proc/args_set, /proc/left_registers, /proc/left_args, /proc/everything, /proc/returns_one, /proc/three_loops, /proc/four_loops, /proc/range_loop, /proc/index_register, /proc/stored, /proc/stored_then_error))
		go(p)
	say("member")
	say(" = [(new /datum/n("recv")).member(mk("arg"))]")
	for(var/p in list(/proc/r1, /proc/r2, /proc/r3, /proc/r6, /proc/r7, /proc/r9))
		var/v = call(p)()
		say("[p] = [isnull(v) ? "null" : v]")
	var/direct = r1()
	say("direct [direct]")
	var/datum/n/s/s = new
	say("r5 [s.r5()]")
	var/k = new /datum/k
	say("[k]")
	del(world)
