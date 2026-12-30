/proc/say(x)
	world.log << x

/proc/j(x)
	return json_encode(x)

/proc/show(regex/R)
	return "idx=[j(R.index)] next=[j(R.next)] match=[j(R.match)] group=[j(R.group)] text=[j(R.text)]"

// construct only: groups materialise on a match, so report the construction outcome and nothing else
/proc/cc(id, pat, flags)
	try
		var/regex/R = new /regex(pat, flags)
		say("[id] ok name=[j(R.name)] flags=[j(R.flags)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

// Find up to n times (the g walk), whole-string window
/proc/cf(id, pat, flags, text, n)
	try
		var/regex/R = new /regex(pat, flags)
		for(var/k in 1 to n)
			var/r = R.Find(text)
			say("[id] f[k]=[r] [show(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

// Find with a Start/End window
/proc/cw(id, pat, flags, text, start, end)
	try
		var/regex/R = new /regex(pat, flags)
		var/r = R.Find(text, start, end)
		say("[id] w=[r] [show(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

// Replace
/proc/cr(id, pat, flags, text, rep, start, end)
	try
		var/regex/R = new /regex(pat, flags)
		var/r = R.Replace(text, rep, start, end)
		say("[id] r=[j(r)] [show(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

// the builtins that take a regex needle
/proc/ct(id, pat, flags, text, rep)
	try
		var/regex/R = new /regex(pat, flags)
		var/a = findtext(text, R)
		var/b = replacetext(text, R, rep)
		var/c = splittext(text, R)
		var/d = findtext_char(text, R)
		var/e2 = replacetext_char(text, R, rep)
		say("[id] ft=[a] rt=[j(b)] sp=[j(c)] ftc=[d] rtc=[j(e2)] [show(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

var/gA
var/gB
/proc/cm(id, a, b)
	gA = a
	gB = b
	try
		var/m = gA % gB
		var/f = 0
		var/mm = gA %% gB
		say("[id] [a] % [b] = [m] fmod=[f] %%=[mm]")
	catch(var/exception/e)
		say("[id] [a] % [b] ERR [e.name]")

/proc/cb(id, a, b, c, n)
	var/pa = a
	var/pc = c
	var/p = ""
	for(var/i in 1 to n)
		p += pa
	p += b
	for(var/i in 1 to n)
		p += pc
	try
		var/regex/R = new /regex(p)
		say("[id] ok len=[length(p)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cs(id, pat, flags, text, start, end, inc)
	try
		var/regex/R = new /regex(pat, flags)
		var/c = splittext(text, R, start, end, inc)
		var/a = findtext(text, R, start, end)
		var/f = findtextEx(text, R, start, end)
		say("[id] sp=[j(c)] ft=[a] fx=[f] [show(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cq(id, pat, flags, text)
	try
		var/regex/R = new /regex(pat, flags)
		for(var/k in 1 to 3)
			var/r = R.Find_char(text)
			say("[id] fc[k]=[r] [show(R)]")
		var/r2 = R.Replace_char(text, "<$0>", 2)
		say("[id] rc=[j(r2)] [show(R)]")
		var/r3 = R.Replace_char(text, "-", 1, 3)
		say("[id] rc2=[j(r3)] [show(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cx(id, pat, flags)
	try
		var/regex/R = new /regex(pat, flags)
		var/n = 5
		var/l = list(1,2)
		say("[id] num=[findtext(n, R)] null=[findtext(null, R)] list=[findtext(l, R)] rnum=[j(replacetext(n, R, "z"))] rnull=[j(replacetext(null, R, "z"))] snum=[j(splittext(n, R))] [show(R)]")
		say("[id] rep-null=[j(replacetext("abc", R, null))] rep-num=[j(replacetext("abc", R, 7))]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cbk(m, g1, g2, g3)
	return "<[length(args)]:[j(m)]|[j(g1)]|[j(g2)]|[j(g3)]>"

/proc/ccb(id, pat, flags, text)
	try
		var/regex/R = new /regex(pat, flags)
		var/r = replacetext(text, R, /proc/cbk)
		var/r2 = R.Replace(text, /proc/cbk)
		say("[id] cb=[j(r)] cb2=[j(r2)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cwc(id, pat, flags, text, start, end)
	try
		var/regex/R = new /regex(pat, flags)
		var/r = R.Find_char(text, start, end)
		var/a = findtext_char(text, R, start, end)
		say("[id] fc=[r] ftc=[a] [show(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cn2(id, pat, unit, n)
	try
		var/regex/R = new /regex(pat)
		var/text = rep2(unit, 2 ** n) + "!"
		var/r = R.Find(text)
		say("[id] n=[n] len=[length(text)] r=[r] m=[length(R.match)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/rep2(s, n)
	var/o = s
	while(length(o) < n)
		o += o
	return copytext(o, 1, n + 1)

/proc/cn(id, pat, unit, n)
	try
		var/regex/R = new /regex(pat)
		var/text = rep2(unit, n)
		var/r = R.Find(text)
		say("[id] n=[n] r=[r] len=[length(R.match)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cbm(id, a, b, c, n)
	var/p = a
	for(var/i in 1 to n)
		p += b
	p += c
	try
		var/regex/R = new /regex(p)
		say("[id] ok n=[n]")
	catch(var/exception/e)
		say("[id] n=[n] ERR [e.name]")

/proc/cp(id, pat, flags, text, rep)
	try
		var/regex/R = new /regex(pat, flags)
		var/r = replacetext(text, R, rep)
		say("[id] rt=[j(r)] [show(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/part0()
	cs("rx0", "\[^a]{2}", "", "xx\n\nbc", 1, 0, 0)
	cs("rx1", "\[^a]{2}", "", "xx\n\nbc", 1, 0, 1)
	cs("rx2", "\[^a]{2}", "", "xxyy", 1, 0, 0)
	cs("rx3", "\[^a]{2}", "", "xxyy", 1, 0, 1)
	cs("rx4", "\[^a]{2}", "", "xx\nyy", 1, 0, 0)
	cs("rx5", "\[^a]{2}", "", "xx\nyy", 1, 0, 1)
	cs("rx6", "xx|\\n\\n|bc", "", "xx\n\nbc", 1, 0, 0)
	cs("rx7", "xx|\\n\\n|bc", "", "xx\n\nbc", 1, 0, 1)
	cs("rx8", "xx|\\n\\n|bc", "", "xxyy", 1, 0, 0)
	cs("rx9", "xx|\\n\\n|bc", "", "xxyy", 1, 0, 1)
	cs("rx10", "xx|\\n\\n|bc", "", "xx\nyy", 1, 0, 0)
	cs("rx11", "xx|\\n\\n|bc", "", "xx\nyy", 1, 0, 1)
	cs("rx12", "\[^a]\[^a]", "", "xx\n\nbc", 1, 0, 0)
	cs("rx13", "\[^a]\[^a]", "", "xx\n\nbc", 1, 0, 1)
	cs("rx14", "\[^a]\[^a]", "", "xxyy", 1, 0, 0)
	cs("rx15", "\[^a]\[^a]", "", "xxyy", 1, 0, 1)
	cs("rx16", "\[^a]\[^a]", "", "xx\nyy", 1, 0, 0)
	cs("rx17", "\[^a]\[^a]", "", "xx\nyy", 1, 0, 1)
	cs("rx18", ".{2}", "", "xx\n\nbc", 1, 0, 0)
	cs("rx19", ".{2}", "", "xx\n\nbc", 1, 0, 1)
	cs("rx20", ".{2}", "", "xxyy", 1, 0, 0)
	cs("rx21", ".{2}", "", "xxyy", 1, 0, 1)
	cs("rx22", ".{2}", "", "xx\nyy", 1, 0, 0)
	cs("rx23", ".{2}", "", "xx\nyy", 1, 0, 1)
	cs("rx24", "..", "", "xx\n\nbc", 1, 0, 0)
	cs("rx25", "..", "", "xx\n\nbc", 1, 0, 1)
	cs("rx26", "..", "", "xxyy", 1, 0, 0)
	cs("rx27", "..", "", "xxyy", 1, 0, 1)
	cs("rx28", "..", "", "xx\nyy", 1, 0, 0)
	cs("rx29", "..", "", "xx\nyy", 1, 0, 1)
	cs("rx30", "\[^a]{2}", "m", "xx\n\nbc", 1, 0, 0)
	cs("rx31", "\[^a]{2}", "m", "xx\n\nbc", 1, 0, 1)
	cs("rx32", "\[^a]{2}", "m", "xxyy", 1, 0, 0)
	cs("rx33", "\[^a]{2}", "m", "xxyy", 1, 0, 1)
	cs("rx34", "\[^a]{2}", "m", "xx\nyy", 1, 0, 0)
	cs("rx35", "\[^a]{2}", "m", "xx\nyy", 1, 0, 1)
	cs("rx36", "xx|\\n\\n|bc", "m", "xx\n\nbc", 1, 0, 0)
	cs("rx37", "xx|\\n\\n|bc", "m", "xx\n\nbc", 1, 0, 1)
	cs("rx38", "xx|\\n\\n|bc", "m", "xxyy", 1, 0, 0)
	cs("rx39", "xx|\\n\\n|bc", "m", "xxyy", 1, 0, 1)
	cs("rx40", "xx|\\n\\n|bc", "m", "xx\nyy", 1, 0, 0)
	cs("rx41", "xx|\\n\\n|bc", "m", "xx\nyy", 1, 0, 1)
	cs("rx42", "\[^a]\[^a]", "m", "xx\n\nbc", 1, 0, 0)
	cs("rx43", "\[^a]\[^a]", "m", "xx\n\nbc", 1, 0, 1)
	cs("rx44", "\[^a]\[^a]", "m", "xxyy", 1, 0, 0)
	cs("rx45", "\[^a]\[^a]", "m", "xxyy", 1, 0, 1)
	cs("rx46", "\[^a]\[^a]", "m", "xx\nyy", 1, 0, 0)
	cs("rx47", "\[^a]\[^a]", "m", "xx\nyy", 1, 0, 1)
	cs("rx48", ".{2}", "m", "xx\n\nbc", 1, 0, 0)
	cs("rx49", ".{2}", "m", "xx\n\nbc", 1, 0, 1)
/proc/part1()
	cs("rx50", ".{2}", "m", "xxyy", 1, 0, 0)
	cs("rx51", ".{2}", "m", "xxyy", 1, 0, 1)
	cs("rx52", ".{2}", "m", "xx\nyy", 1, 0, 0)
	cs("rx53", ".{2}", "m", "xx\nyy", 1, 0, 1)
	cs("rx54", "..", "m", "xx\n\nbc", 1, 0, 0)
	cs("rx55", "..", "m", "xx\n\nbc", 1, 0, 1)
	cs("rx56", "..", "m", "xxyy", 1, 0, 0)
	cs("rx57", "..", "m", "xxyy", 1, 0, 1)
	cs("rx58", "..", "m", "xx\nyy", 1, 0, 0)
	cs("rx59", "..", "m", "xx\nyy", 1, 0, 1)
	cs("rx60", "\[^a]{2}", "g", "xx\n\nbc", 1, 0, 0)
	cs("rx61", "\[^a]{2}", "g", "xx\n\nbc", 1, 0, 1)
	cs("rx62", "\[^a]{2}", "g", "xxyy", 1, 0, 0)
	cs("rx63", "\[^a]{2}", "g", "xxyy", 1, 0, 1)
	cs("rx64", "\[^a]{2}", "g", "xx\nyy", 1, 0, 0)
	cs("rx65", "\[^a]{2}", "g", "xx\nyy", 1, 0, 1)
	cs("rx66", "xx|\\n\\n|bc", "g", "xx\n\nbc", 1, 0, 0)
	cs("rx67", "xx|\\n\\n|bc", "g", "xx\n\nbc", 1, 0, 1)
	cs("rx68", "xx|\\n\\n|bc", "g", "xxyy", 1, 0, 0)
	cs("rx69", "xx|\\n\\n|bc", "g", "xxyy", 1, 0, 1)
	cs("rx70", "xx|\\n\\n|bc", "g", "xx\nyy", 1, 0, 0)
	cs("rx71", "xx|\\n\\n|bc", "g", "xx\nyy", 1, 0, 1)
	cs("rx72", "\[^a]\[^a]", "g", "xx\n\nbc", 1, 0, 0)
	cs("rx73", "\[^a]\[^a]", "g", "xx\n\nbc", 1, 0, 1)
	cs("rx74", "\[^a]\[^a]", "g", "xxyy", 1, 0, 0)
	cs("rx75", "\[^a]\[^a]", "g", "xxyy", 1, 0, 1)
	cs("rx76", "\[^a]\[^a]", "g", "xx\nyy", 1, 0, 0)
	cs("rx77", "\[^a]\[^a]", "g", "xx\nyy", 1, 0, 1)
	cs("rx78", ".{2}", "g", "xx\n\nbc", 1, 0, 0)
	cs("rx79", ".{2}", "g", "xx\n\nbc", 1, 0, 1)
	cs("rx80", ".{2}", "g", "xxyy", 1, 0, 0)
	cs("rx81", ".{2}", "g", "xxyy", 1, 0, 1)
	cs("rx82", ".{2}", "g", "xx\nyy", 1, 0, 0)
	cs("rx83", ".{2}", "g", "xx\nyy", 1, 0, 1)
	cs("rx84", "..", "g", "xx\n\nbc", 1, 0, 0)
	cs("rx85", "..", "g", "xx\n\nbc", 1, 0, 1)
	cs("rx86", "..", "g", "xxyy", 1, 0, 0)
	cs("rx87", "..", "g", "xxyy", 1, 0, 1)
	cs("rx88", "..", "g", "xx\nyy", 1, 0, 0)
	cs("rx89", "..", "g", "xx\nyy", 1, 0, 1)
	cs("rx90", "\[^a]{2}", "i", "xx\n\nbc", 1, 0, 0)
	cs("rx91", "\[^a]{2}", "i", "xx\n\nbc", 1, 0, 1)
	cs("rx92", "\[^a]{2}", "i", "xxyy", 1, 0, 0)
	cs("rx93", "\[^a]{2}", "i", "xxyy", 1, 0, 1)
	cs("rx94", "\[^a]{2}", "i", "xx\nyy", 1, 0, 0)
	cs("rx95", "\[^a]{2}", "i", "xx\nyy", 1, 0, 1)
	cs("rx96", "xx|\\n\\n|bc", "i", "xx\n\nbc", 1, 0, 0)
	cs("rx97", "xx|\\n\\n|bc", "i", "xx\n\nbc", 1, 0, 1)
	cs("rx98", "xx|\\n\\n|bc", "i", "xxyy", 1, 0, 0)
	cs("rx99", "xx|\\n\\n|bc", "i", "xxyy", 1, 0, 1)
/proc/part2()
	cs("rx100", "xx|\\n\\n|bc", "i", "xx\nyy", 1, 0, 0)
	cs("rx101", "xx|\\n\\n|bc", "i", "xx\nyy", 1, 0, 1)
	cs("rx102", "\[^a]\[^a]", "i", "xx\n\nbc", 1, 0, 0)
	cs("rx103", "\[^a]\[^a]", "i", "xx\n\nbc", 1, 0, 1)
	cs("rx104", "\[^a]\[^a]", "i", "xxyy", 1, 0, 0)
	cs("rx105", "\[^a]\[^a]", "i", "xxyy", 1, 0, 1)
	cs("rx106", "\[^a]\[^a]", "i", "xx\nyy", 1, 0, 0)
	cs("rx107", "\[^a]\[^a]", "i", "xx\nyy", 1, 0, 1)
	cs("rx108", ".{2}", "i", "xx\n\nbc", 1, 0, 0)
	cs("rx109", ".{2}", "i", "xx\n\nbc", 1, 0, 1)
	cs("rx110", ".{2}", "i", "xxyy", 1, 0, 0)
	cs("rx111", ".{2}", "i", "xxyy", 1, 0, 1)
	cs("rx112", ".{2}", "i", "xx\nyy", 1, 0, 0)
	cs("rx113", ".{2}", "i", "xx\nyy", 1, 0, 1)
	cs("rx114", "..", "i", "xx\n\nbc", 1, 0, 0)
	cs("rx115", "..", "i", "xx\n\nbc", 1, 0, 1)
	cs("rx116", "..", "i", "xxyy", 1, 0, 0)
	cs("rx117", "..", "i", "xxyy", 1, 0, 1)
	cs("rx118", "..", "i", "xx\nyy", 1, 0, 0)
	cs("rx119", "..", "i", "xx\nyy", 1, 0, 1)
/world/New()
	say("start")
	part0()
	part1()
	part2()
	say("end")
	del(world)
