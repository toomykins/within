// One call site that meets receivers of many types: an override, an inherited proc, a verb of the same name, a proc of
// one type only, a built-in one, and none.
/proc/say(t)
	world.log << t

/datum/base/proc/act(a, b)
	return "base act [a] [b] [type]"
/datum/base/inherits
/datum/base/inherits/deeper
/datum/base/overrides/act(a)
	return "override [a] then [..()]"
/datum/base/overrides/deeper
/datum/base/overrides/twice/act(a, b, c)
	return "twice [c] [..(b, a)]"
/datum/base/redefines
/datum/base/redefines/act()
	return "first body"
/datum/base/redefines/act()
	return "second body, [..()]"
/datum/verbed
	var/n = 1
/datum/verbed/verb/act(a as text, b as text)
	return "verb act [a] [b]"
/datum/without
/datum/named/proc/do_it()
	return "do_it"
/datum/adds
	var/list/got = list()
/datum/adds/proc/Add(a, b)
	got += a
	return "own Add [length(got)] [b]"
/datum/adds/proc/Find(a)
	return "own Find [a]"
/datum/nowait/proc/act(a)
	set waitfor = 0
	. = "early [a]"
	sleep(1)
	return "late"
/obj/thing/proc/act(a, b, c, d, e, f, g, h, i, j)
	return "obj act [a] [b] [c] [d] [e] [f] [g] [h] [i] [j]"
/mob/thing/verb/act(a as text)
	return "mob verb [a]"

/proc/do_act(datum/base/o, a, b)
	return o.act(a, b)
/proc/do_act0(datum/base/o)
	return o.act()
/proc/do_act10(datum/base/o)
	return o.act(1, 2, 3, 4, 5, 6, 7, 8, 9, 10)
/proc/do_act_args(datum/base/o, ...)
	return o.act(arglist(args.Copy(2)))
/proc/do_act_named(datum/base/o)
	return o.act(b = "bee", a = "ay")
/proc/do_do_it(datum/named/o)
	return o.do_it()
/proc/do_add(list/o, x)
	return o.Add(x)
/proc/do_find(list/o, x)
	return o.Find(x)
/datum/base/proc/bare(x)
	return act(x)
/datum/base/proc/with_src(x)
	return src.act(x)
/proc/count_args()
	return length(args)
/proc/plain(a, b = "dflt")
	return "[a]/[b]/[length(args)]"

/proc/label(o)
	if(isnull(o)) return "null"
	if(istext(o)) return "text"
	if(isnum(o)) return "number"
	if(ispath(o)) return "path"
	if(istype(o, /list)) return "list"
	if(o == world) return "world"
	var/datum/d = o
	return "[d.type]"

/proc/ask(site, o, a, b)
	try
		var/r = call(site)(o, a, b)
		say("  [label(o)]: [isnull(r) ? "null" : r]")
	catch(var/exception/e)
		say("  [label(o)]: ERROR [e.name]")

/world/New()
	..()
	var/list/all = list(new /datum/base, new /datum/base/inherits, new /datum/base/inherits/deeper,
		new /datum/base/overrides, new /datum/base/overrides/deeper, new /datum/base/overrides/twice,
		new /datum/base/redefines, new /datum/verbed, new /datum/without, new /datum/named, new /datum/adds, new /datum/nowait,
		new /obj/thing, new /mob/thing, new /regex("a"), list("p", "q"), null, "text", 3, world, /datum/base)
	say("uncaught")
	do_act(null, 1, 2)
	do_act(all[9], 1, 2)
	for(var/pass in 1 to 2)
		for(var/site in list(/proc/do_act, /proc/do_act0, /proc/do_act10, /proc/do_act_args, /proc/do_act_named,
				/proc/do_do_it, /proc/do_add, /proc/do_find))
			say("pass [pass] [site]")
			for(var/o in all)
				ask(site, o, "p", "q")
	say("through src")
	for(var/pass in 1 to 2)
		for(var/n in 1 to 7)
			var/datum/base/b = all[n]
			say("  [b.bare(n)]; [b.with_src(n)]")
	say("argument counts")
	say("[plain()] [plain(1)] [plain(1, 2)] [plain(1, 2, 3)] [plain(null, null)]")
	say("[count_args()] [count_args(1, 2, 3, 4, 5, 6, 7, 8)] [count_args(1, 2, 3, 4, 5, 6, 7, 8, 9)] [count_args(null)]")
	say("done")
	del(world)
