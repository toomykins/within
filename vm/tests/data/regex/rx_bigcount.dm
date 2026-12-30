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
	cn("rx0", "a{65536}", "a", 70000)
	cn("rx1", "a{65536}", "a", 300)
	cn("rx2", "a{65537}", "a", 70000)
	cn("rx3", "a{65537}", "a", 300)
	cn("rx4", "a{32768}", "a", 70000)
	cn("rx5", "a{32768}", "a", 300)
	cn("rx6", "a{32767}", "a", 70000)
	cn("rx7", "a{32767}", "a", 300)
	cn("rx8", "a{256}", "a", 70000)
	cn("rx9", "a{256}", "a", 300)
	cn("rx10", "a{257}", "a", 70000)
	cn("rx11", "a{257}", "a", 300)
	cn("rx12", "a{300}", "a", 70000)
	cn("rx13", "a{300}", "a", 300)
	cn("rx14", "a{1000}", "a", 70000)
	cn("rx15", "a{1000}", "a", 300)
	cn("rx16", "a{70000}", "a", 70000)
	cn("rx17", "a{70000}", "a", 300)
	cn("rx18", "a{99999999999}", "a", 70000)
	cn("rx19", "a{99999999999}", "a", 300)
	cn("rx20", "a{4294967296}", "a", 70000)
	cn("rx21", "a{4294967296}", "a", 300)
	cn("rx22", "a{4294967297}", "a", 70000)
	cn("rx23", "a{4294967297}", "a", 300)
	cn("rx24", "a{2147483648}", "a", 70000)
	cn("rx25", "a{2147483648}", "a", 300)
	cn("rx26", "a{2147483647}", "a", 70000)
	cn("rx27", "a{2147483647}", "a", 300)
	cn("rx28", "a{1,65537}", "a", 70000)
	cn("rx29", "a{1,65537}", "a", 300)
	cn("rx30", "a{0,65537}", "a", 70000)
	cn("rx31", "a{0,65537}", "a", 300)
	cn("rx32", "a{0,100000}", "a", 70000)
	cn("rx33", "a{0,100000}", "a", 300)
	cn("rx34", "a{0,4294967297}", "a", 70000)
	cn("rx35", "a{0,4294967297}", "a", 300)
	cn("rx36", "a{65537,}", "a", 70000)
	cn("rx37", "a{65537,}", "a", 300)
	cn("rx38", "a{1,2147483648}", "a", 70000)
	cn("rx39", "a{1,2147483648}", "a", 300)
	cn("rx40", "(?:ab){300}", "a", 70000)
	cn("rx41", "(?:ab){300}", "a", 300)
	cn("rx42", "(?:ab){0,300}", "a", 70000)
	cn("rx43", "(?:ab){0,300}", "a", 300)
	cn("rx44", "a{255,}", "a", 70000)
	cn("rx45", "a{255,}", "a", 300)
	cn("rx46", "a{256,}", "a", 70000)
	cn("rx47", "a{256,}", "a", 300)
	cn("rx48", "a{0,255}", "a", 70000)
	cn("rx49", "a{0,255}", "a", 300)
/proc/part1()
	cn("rx50", "a{0,256}", "a", 70000)
	cn("rx51", "a{0,256}", "a", 300)
	cn("rx52", "a{0,257}", "a", 70000)
	cn("rx53", "a{0,257}", "a", 300)
	cn("rx54", "a{1,255}", "a", 70000)
	cn("rx55", "a{1,255}", "a", 300)
	cn("rx56", "a{1,256}", "a", 70000)
	cn("rx57", "a{1,256}", "a", 300)
	cn("rx58", "a{2,300}", "a", 70000)
	cn("rx59", "a{2,300}", "a", 300)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
