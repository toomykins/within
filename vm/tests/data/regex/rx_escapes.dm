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
	cc("rx0", "(?<=(?:ab))", null)
	cc("rx1", "(?<=a(?:b))", null)
	cc("rx2", "(?<=(?:a)(?:b))", null)
	cc("rx3", "(?<=\\bfoo)", null)
	cc("rx4", "(?<=(?<=a))", null)
	cc("rx5", "(?<=(?<!a)b)", null)
	cc("rx6", "(?<=a\\b)", null)
	cc("rx7", "(?<=\[ab]\[cd])", null)
	cc("rx8", "(?<=(ab)(cd))", null)
	cc("rx9", "(?<=a.)", null)
	cc("rx10", "(?<=\\d\\s)", null)
	cc("rx11", "(?<=a\\Zb)", null)
	cc("rx12", "(?<=(?:a))", null)
	cc("rx13", "(?<=((a)))", null)
	cc("rx14", "(?<=(a)(b))", null)
	cc("rx15", "(?<!(?:ab))", null)
	cc("rx16", "(?<=a{1})", null)
	cc("rx17", "(?<=a?)", null)
	cc("rx18", "(?<=x|)", null)
	cc("rx19", "\[\\x00-\\x08]", null)
	cc("rx20", "\[a\\x00]", null)
	cc("rx21", "\[\\x00a]", null)
	cc("rx22", "\[a-\\x00]", null)
	cc("rx23", "\[\\x01-\\x00]", null)
	cc("rx24", "\[^\\x00]", null)
	cc("rx25", "\[\\x00-\\x00]", null)
	cc("rx26", "\[\\u0000-\\u0008]", null)
	cc("rx27", "\[\\u0000]", null)
	cc("rx28", "\[\\x00-]", null)
	cc("rx29", "\[\\0-\\x08]", null)
	cc("rx30", "\\x00a", null)
	cc("rx31", "a\\u0000", null)
	cc("rx32", "\[\\U000000-\\U000008]", null)
	cc("rx33", "\[\\U000000]", null)
	cc("rx34", "\[\\U000001]", null)
	cc("rx35", "\\U000001", null)
	cc("rx36", "\\U0000411", null)
	cc("rx37", "\[\\x{41}]", null)
	cc("rx38", "\\x{41}", null)
	cc("rx39", "\[\\x4]", null)
	cc("rx40", "\[\\xg0]", null)
	cc("rx41", "\[\\u12]", null)
	cc("rx42", "\[\\x41-\\x40]", null)
	cc("rx43", "\[\\x41-]", null)
	cc("rx44", "\[a-\\x41]", null)
	cc("rx45", "\[\\s-a]", null)
	cc("rx46", "\[\\s-\\d]", null)
	cc("rx47", "\[a-b-c]", null)
	cc("rx48", "\[a--]", null)
	cc("rx49", "\[--]", null)
/proc/part1()
	cc("rx50", "\[-]", null)
	cc("rx51", "\[^-]", null)
	cc("rx52", "\[]-a]", null)
	cc("rx53", "\[a\\]", null)
	cc("rx54", "\[\\\\]", null)
	cc("rx55", "a{1,x}", null)
	cc("rx56", "a{x}", null)
	cc("rx57", "a{1x}", null)
	cc("rx58", "a{1,2x}", null)
	cc("rx59", "a{", null)
	cc("rx60", "a{1", null)
	cc("rx61", "a{1,", null)
	cc("rx62", "a{ 1 }", null)
	cc("rx63", "a{+1}", null)
	cc("rx64", "a{1,+2}", null)
	cc("rx65", "a{- 1}", null)
	cc("rx66", "a{0x10}", null)
	cc("rx67", "a{1e2}", null)
	cc("rx68", "a{9999999999999999999999}", null)
	cc("rx69", "a{1,9999999999999999999999}", null)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
