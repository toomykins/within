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

// regex(a, b[, c]) as a proc: a numeric last argument selects an operation (REGEX_QUOTE is regex(a, 1))
/proc/cqt(id, a, b)
	try
		var/r = regex(a, b)
		say("[id] [rshow(r)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cqt3(id, a, b, c)
	try
		var/r = regex(a, b, c)
		say("[id] [rshow(r)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cqt0(id)
	try
		var/r = regex()
		say("[id] [rshow(r)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cqt1(id, a)
	try
		var/r = regex(a)
		say("[id] [rshow(r)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

// a result in the form a JSON encoder shows it: byte-exact even where the text is not valid UTF-8
/proc/hexs(s)
	return json_encode(s)

/proc/cb2(id, pat, flags, text)
	try
		var/regex/R = new /regex(pat, flags)
		var/r = R.Replace(text, "<$0|$1>")
		say("[id] r=[hexs(r)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cnw0(id)
	try
		var/regex/R = new /regex()
		say("[id] [rshow(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cnw1(id, a)
	try
		var/regex/R = new /regex(a)
		say("[id] [rshow(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/cnw3(id, a, b, c)
	try
		var/regex/R = new /regex(a, b, c)
		say("[id] [rshow(R)]")
	catch(var/exception/e)
		say("[id] ERR [e.name]")

/proc/rshow(r)
	if(istype(r, /regex))
		var/regex/R = r
		return "obj name=[j(R.name)] flags=[j(R.flags)]"
	return "val [j(r)] text=[istext(r)] null=[isnull(r)]"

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
	cb2("rx0", "x*", "g", "é")
	cb2("rx1", "x*", "g", "中")
	cb2("rx2", "x*", "g", "😀")
	cb2("rx3", "x*", "g", "aé")
	cb2("rx4", "x*", "g", "éa")
	cb2("rx5", "x*", "g", "aéb")
	cb2("rx6", "x*", "g", "éé")
	cb2("rx7", "x*", "g", "中文")
	cb2("rx8", "x*", "g", "¿中文")
	cb2("rx9", "x*", "g", "ab")
	cb2("rx10", "", "g", "é")
	cb2("rx11", "", "g", "中")
	cb2("rx12", "", "g", "😀")
	cb2("rx13", "", "g", "aé")
	cb2("rx14", "", "g", "éa")
	cb2("rx15", "", "g", "aéb")
	cb2("rx16", "", "g", "éé")
	cb2("rx17", "", "g", "中文")
	cb2("rx18", "", "g", "¿中文")
	cb2("rx19", "", "g", "ab")
	cb2("rx20", "\\b", "g", "é")
	cb2("rx21", "\\b", "g", "中")
	cb2("rx22", "\\b", "g", "😀")
	cb2("rx23", "\\b", "g", "aé")
	cb2("rx24", "\\b", "g", "éa")
	cb2("rx25", "\\b", "g", "aéb")
	cb2("rx26", "\\b", "g", "éé")
	cb2("rx27", "\\b", "g", "中文")
	cb2("rx28", "\\b", "g", "¿中文")
	cb2("rx29", "\\b", "g", "ab")
	cb2("rx30", "(?=.)", "g", "é")
	cb2("rx31", "(?=.)", "g", "中")
	cb2("rx32", "(?=.)", "g", "😀")
	cb2("rx33", "(?=.)", "g", "aé")
	cb2("rx34", "(?=.)", "g", "éa")
	cb2("rx35", "(?=.)", "g", "aéb")
	cb2("rx36", "(?=.)", "g", "éé")
	cb2("rx37", "(?=.)", "g", "中文")
	cb2("rx38", "(?=.)", "g", "¿中文")
	cb2("rx39", "(?=.)", "g", "ab")
	cb2("rx40", ".??", "g", "é")
	cb2("rx41", ".??", "g", "中")
	cb2("rx42", ".??", "g", "😀")
	cb2("rx43", ".??", "g", "aé")
	cb2("rx44", ".??", "g", "éa")
	cb2("rx45", ".??", "g", "aéb")
	cb2("rx46", ".??", "g", "éé")
	cb2("rx47", ".??", "g", "中文")
	cb2("rx48", ".??", "g", "¿中文")
	cb2("rx49", ".??", "g", "ab")
/world/New()
	say("start")
	part0()
	say("end")
	del(world)
