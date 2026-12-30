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
	cf("rx0", "\\b", "g", "\n", 6)
	cf("rx1", "\\b", "g", "a\n", 6)
	cf("rx2", "\\b", "g", "\na", 6)
	cf("rx3", "\\b", "g", "a\nb", 6)
	cf("rx4", "\\b", "g", ".\n", 6)
	cf("rx5", "\\b", "g", "\n.", 6)
	cf("rx6", "\\b", "g", ".\n.", 6)
	cf("rx7", "\\b", "g", "\n\n", 6)
	cf("rx8", "\\b", "g", ".\n\n", 6)
	cf("rx9", "\\b", "g", "[ascii2text(13)]", 6)
	cf("rx10", "\\b", "g", "a[ascii2text(13)]", 6)
	cf("rx11", "\\b", "g", "[ascii2text(13)]a", 6)
	cf("rx12", "\\b", "g", ".[ascii2text(13)].", 6)
	cf("rx13", "\\b", "g", " \n ", 6)
	cf("rx14", "\\b", "g", "a\n\nb", 6)
	cf("rx15", "\\b", "g", "\n\na", 6)
	cf("rx16", "\\b", "g", "ab", 6)
	cf("rx17", "\\b", "g", "a b", 6)
	cf("rx18", "\\b", "g", "", 6)
	cf("rx19", "\\B", "g", "\n", 6)
	cf("rx20", "\\B", "g", "a\n", 6)
	cf("rx21", "\\B", "g", "\na", 6)
	cf("rx22", "\\B", "g", "a\nb", 6)
	cf("rx23", "\\B", "g", ".\n", 6)
	cf("rx24", "\\B", "g", "\n.", 6)
	cf("rx25", "\\B", "g", ".\n.", 6)
	cf("rx26", "\\B", "g", "\n\n", 6)
	cf("rx27", "\\B", "g", ".\n\n", 6)
	cf("rx28", "\\B", "g", "[ascii2text(13)]", 6)
	cf("rx29", "\\B", "g", "a[ascii2text(13)]", 6)
	cf("rx30", "\\B", "g", "[ascii2text(13)]a", 6)
	cf("rx31", "\\B", "g", ".[ascii2text(13)].", 6)
	cf("rx32", "\\B", "g", " \n ", 6)
	cf("rx33", "\\B", "g", "a\n\nb", 6)
	cf("rx34", "\\B", "g", "\n\na", 6)
	cf("rx35", "\\B", "g", "ab", 6)
	cf("rx36", "\\B", "g", "a b", 6)
	cf("rx37", "\\B", "g", "", 6)
	cf("rx38", "\\b", "gm", "\n", 6)
	cf("rx39", "\\b", "gm", "a\n", 6)
	cf("rx40", "\\b", "gm", "\na", 6)
	cf("rx41", "\\b", "gm", "a\nb", 6)
	cf("rx42", "\\b", "gm", ".\n", 6)
	cf("rx43", "\\b", "gm", "\n.", 6)
	cf("rx44", "\\b", "gm", ".\n.", 6)
	cf("rx45", "\\b", "gm", "\n\n", 6)
	cf("rx46", "\\b", "gm", ".\n\n", 6)
	cf("rx47", "\\b", "gm", "[ascii2text(13)]", 6)
	cf("rx48", "\\b", "gm", "a[ascii2text(13)]", 6)
	cf("rx49", "\\b", "gm", "[ascii2text(13)]a", 6)
/proc/part1()
	cf("rx50", "\\b", "gm", ".[ascii2text(13)].", 6)
	cf("rx51", "\\b", "gm", " \n ", 6)
	cf("rx52", "\\b", "gm", "a\n\nb", 6)
	cf("rx53", "\\b", "gm", "\n\na", 6)
	cf("rx54", "\\b", "gm", "ab", 6)
	cf("rx55", "\\b", "gm", "a b", 6)
	cf("rx56", "\\b", "gm", "", 6)
	cf("rx57", "\\B", "gm", "\n", 6)
	cf("rx58", "\\B", "gm", "a\n", 6)
	cf("rx59", "\\B", "gm", "\na", 6)
	cf("rx60", "\\B", "gm", "a\nb", 6)
	cf("rx61", "\\B", "gm", ".\n", 6)
	cf("rx62", "\\B", "gm", "\n.", 6)
	cf("rx63", "\\B", "gm", ".\n.", 6)
	cf("rx64", "\\B", "gm", "\n\n", 6)
	cf("rx65", "\\B", "gm", ".\n\n", 6)
	cf("rx66", "\\B", "gm", "[ascii2text(13)]", 6)
	cf("rx67", "\\B", "gm", "a[ascii2text(13)]", 6)
	cf("rx68", "\\B", "gm", "[ascii2text(13)]a", 6)
	cf("rx69", "\\B", "gm", ".[ascii2text(13)].", 6)
	cf("rx70", "\\B", "gm", " \n ", 6)
	cf("rx71", "\\B", "gm", "a\n\nb", 6)
	cf("rx72", "\\B", "gm", "\n\na", 6)
	cf("rx73", "\\B", "gm", "ab", 6)
	cf("rx74", "\\B", "gm", "a b", 6)
	cf("rx75", "\\B", "gm", "", 6)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
