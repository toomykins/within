/proc/say(x)
	world.log << x

/proc/sp(id, h, s, st)
	say("[id] span=[spantext(h, s, st)] non=[nonspantext(h, s, st)] spc=[spantext_char(h, s, st)] nonc=[nonspantext_char(h, s, st)]")

/proc/sp2(id, h, s)
	say("[id] span=[spantext(h, s)] non=[nonspantext(h, s)] spc=[spantext_char(h, s)] nonc=[nonspantext_char(h, s)]")

/world/New()
	var/list/hs = list("hello world", "héllo", "", "aabbcc", "AaBb", "café中 x", "  lead", "x")
	var/list/ss = list("hel", "hé", "", "ab", "ab", "é", " ", "xyz", "lo wr")
	var/n = 0
	for(var/h in hs)
		for(var/s in ss)
			sp2("a[n++]", h, s)
			for(var/st in list(1, 2, 3, 0, -1, -2, 100, -100, 1.5, 2.9, null, "x"))
				sp("b[n++]", h, s, st)
	say("special")
	sp2("n1", null, "a")
	sp2("n2", "abc", null)
	sp2("n3", 5, "5")
	sp2("n4", "55", 5)
	del(world)
