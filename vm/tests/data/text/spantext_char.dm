/proc/say(x)
	world.log << x

/proc/sp(id, h, s, st)
	say("[id] [st]: span=[spantext(h, s, st)] non=[nonspantext(h, s, st)] spc=[spantext_char(h, s, st)] nonc=[nonspantext_char(h, s, st)]")

/world/New()
	var/list/hs = list("aébcd", "abécd", "abcé", "éabc", "中abc", "a中bc", "ab中", "aééb")
	var/list/ss = list("abcd", "aé", "é", "ébcd", "zz", "中", "a中")
	var/n = 0
	for(var/h in hs)
		for(var/s in ss)
			say("== [json_encode(h)] [json_encode(s)]")
			for(var/st in list(1, 2, 3, 4, 5, 6, 7))
				sp("c[n++]", h, s, st)
	del(world)
