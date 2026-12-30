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
	cbm("rx0", "(?<=", "a", ")x", 1)
	cbm("rx1", "(?<!", "\[ab]", ")x", 1)
	cbm("rx2", "(?<=", "a", ")x", 2)
	cbm("rx3", "(?<!", "\[ab]", ")x", 2)
	cbm("rx4", "(?<=", "a", ")x", 10)
	cbm("rx5", "(?<!", "\[ab]", ")x", 10)
	cbm("rx6", "(?<=", "a", ")x", 50)
	cbm("rx7", "(?<!", "\[ab]", ")x", 50)
	cbm("rx8", "(?<=", "a", ")x", 100)
	cbm("rx9", "(?<!", "\[ab]", ")x", 100)
	cbm("rx10", "(?<=", "a", ")x", 126)
	cbm("rx11", "(?<!", "\[ab]", ")x", 126)
	cbm("rx12", "(?<=", "a", ")x", 127)
	cbm("rx13", "(?<!", "\[ab]", ")x", 127)
	cbm("rx14", "(?<=", "a", ")x", 128)
	cbm("rx15", "(?<!", "\[ab]", ")x", 128)
	cbm("rx16", "(?<=", "a", ")x", 129)
	cbm("rx17", "(?<!", "\[ab]", ")x", 129)
	cbm("rx18", "(?<=", "a", ")x", 200)
	cbm("rx19", "(?<!", "\[ab]", ")x", 200)
	cbm("rx20", "(?<=", "a", ")x", 254)
	cbm("rx21", "(?<!", "\[ab]", ")x", 254)
	cbm("rx22", "(?<=", "a", ")x", 255)
	cbm("rx23", "(?<!", "\[ab]", ")x", 255)
	cbm("rx24", "(?<=", "a", ")x", 256)
	cbm("rx25", "(?<!", "\[ab]", ")x", 256)
	cbm("rx26", "(?<=", "a", ")x", 257)
	cbm("rx27", "(?<!", "\[ab]", ")x", 257)
	cbm("rx28", "(?<=", "a", ")x", 300)
	cbm("rx29", "(?<!", "\[ab]", ")x", 300)
	cbm("rx30", "(?<=", "a", ")x", 500)
	cbm("rx31", "(?<!", "\[ab]", ")x", 500)
	cbm("rx32", "(?<=", "a", ")x", 1000)
	cbm("rx33", "(?<!", "\[ab]", ")x", 1000)
	cbm("rx34", "(?<=", "a", ")x", 5000)
	cbm("rx35", "(?<!", "\[ab]", ")x", 5000)
	cbm("rx36", "(?<=", "a", ")x", 32000)
	cbm("rx37", "(?<!", "\[ab]", ")x", 32000)
	cbm("rx38", "(?<=", "(a)", ")x", 1)
	cbm("rx39", "(?<=", "(a)", ")x", 2)
	cbm("rx40", "(?<=", "(a)", ")x", 5)
	cbm("rx41", "(?<=", "(a)", ")x", 10)
	cbm("rx42", "(?<=", "(a)", ")x", 50)
	cbm("rx43", "(?<=", "(a)", ")x", 100)
	cbm("rx44", "(?<=", "(a)", ")x", 200)
	cbm("rx45", "(?<=", "(a)", ")x", 300)
/world/New()
	say("start")
	part0()
	say("end")
	del(world)
