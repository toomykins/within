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
	cr("rx0", "\\Z(?! ?|é\[a-c])\\s*?", "m", "", "$1-$2", 1, 0)
	cr("rx1", "c*", "", "babxebccbab", "", 1, 0)
	cf("rx2", "(?<=\[ab]{1,2}?){2}A{1,2}\\l*?|\[^\\d]{1,2}?\\B{,2}", "g", "bbé\nc1cA\n", 3)
	cr("rx3", "\\b{2}", "m", "abAbbxA.", "X", 1, 0)
	cf("rx4", "bc??^^+", "i", "", 3)
	cf("rx5", "(\\n(?=ab+?^{0,2}\\W|\[^a])+a*${2})\\2{0,2}\\Z", "i", "", 3)
	cr("rx6", "\\s{2}\\w", "m", "1", "X", 1, 0)
	cf("rx7", "\\W+?${1,2}?|A{1,2}?1??", "", "b.", 3)
	cf("rx8", "\\D\[^\\d]{1,2}(?!\\.|^*?\[0-9]{2}\\L*?)*?|^b+?", "i", " .ab1", 3)
	cf("rx9", "$\[^a]{1,2}?\[ab]{1,2}?", "m", "", 3)
	cf("rx10", "\\d\\L{1,2}?ab{2}|\\Z{,2}\\Z\\D+", "", "", 3)
	cr("rx11", "\\W{1,2}?^*\\S(?<=\\S{2,}|(\\b+?\\S^{,2}){2,}\[0-9]*)", "gm", "aba", "", 1, 0)
	cs("rx12", "(?!\\b{1,2}?|\[\\w ]){,2}.{,2}", "m", "e .xAeeAe", 1, 0, 1)
	cr("rx13", "\\S{2,}(?=((?<=\\W{1,2}\\S{,2}\\w{0,2}|ab{0,2}\\L{1,2}){1,2}(?!b{0,2}x\[^a]\[\\w ]|\[^ab ]{0,2}\[0-9]{1,2}?)\\l{2,}\[\\w ])\[^a]\\s{,2}|é+?\\S\[^\\d]*?)+", "", "xbcx", "", 1, 0)
	cf("rx14", "\\l+?b+?(\[a-c]{,2}(?<!\\1{0,2}\\.?\\B?\\S{0,2})*|\[^ab ]{2,}\\D\\d{0,2})??", "gi", "aAcc", 3)
	cf("rx15", "\\B{2}", "g", "1ca", 3)
	cf("rx16", "\[0-9]?", "gm", "", 3)
	cr("rx17", "(?!\\.??|\\A{2}\\n*)*|\[0-9]{2,}\[0-9]*\[^\\d]", "gm", ".bc.bc baac", "X", 1, 0)
	cr("rx18", "\\2\\1*?a{,2}\[0-9]", "", "xbx .  ", "$1-$2", 1, 0)
	cf("rx19", ".{1,2}?x\\L\\B+?", "gi", "ababca", 3)
	cf("rx20", "\\w?x??A\\2?", "", "axAbéAx", 3)
	cs("rx21", "(\[^ab ]{1,2}(?<!$*?\\n{0,2}(\\Z??é{1,2}\\s{2}\\B{0,2}|a??|.{1,2})+?|x*)+?){1,2}ab", "gi", "ee .ba", 1, 0, 1)
	cf("rx22", "\\S??\\2*(?=\[^ab ]+?\[a-c]??\\Z|.?){1,2}?bc{2}", "i", "cé  bc", 3)
	cr("rx23", "$+?", "", "", "$1-$2", 1, 0)
	cr("rx24", "\[^\\d]?\\B$*\[^\\d]?|\\A{0,2}", "gi", "\nxaca\n.", "$1-$2", 1, 0)
	cf("rx25", "(?=\[a-c]\\WAc|\\.*){2,}\\s(?!\[^a](?:\\b*?\[a-c]*?(?=\\L{1,2}?éab{1,2}|${0,2}x\\L??)?\[^a]+?|\[^a]{1,2}? * ?(?! +\\b){2}|\[^\\d]{,2}c??\\A{1,2}){2}|^{2,})\[ab]{0,2}", "gm", "\nba.", 3)
	cf("rx26", "bc?1\[a-c]{0,2}|A", "gm", "", 3)
	cf("rx27", "\\B{1,2}", "m", "", 3)
	cf("rx28", "\\..\\w{1,2}?", "i", "x\nAcAc", 3)
	cf("rx29", "\\W*?\\b{,2}\\d?", "", "\nbbc", 3)
	cf("rx30", "(?=\[^ab ]){,2}(\[a-c]x??\[\\w ]{1,2}\[^ab ]?|(?!\\Z+?\[0-9]*?|\\w\[^a]{,2}c?? ?)?$+)+?a", "gi", "1 a11ca x", 3)
	cr("rx31", "\\b{2,}\\l??|\\n{1,2}?", "", "b\nbcecbc", "", 1, 0)
	cf("rx32", "é??é^{2,}$?", "i", "a\nc", 3)
	cf("rx33", "${,2}", "", "", 3)
	cr("rx34", "\\Z$+|\\D+.", "i", " xcaA1a", "$1-$2", 1, 0)
	cf("rx35", "\\D*?", "m", "Acab", 3)
	cf("rx36", "\\D{0,2}\\W*?\\Lc{2}|A??é??\[a-c]{2,}", "i", "AéAca", 3)
	cr("rx37", "bc{,2}1{0,2}(\\d{,2}c\\d{2})\\A*|\\s?", "", "xcbc. b1", "\[$0]", 1, 0)
	cf("rx38", "\[\\w ]{,2}(?!\[^ab ]*?c?\\D+?\\A+|${,2})", "m", ".1x\n1ab", 3)
	cf("rx39", "bc*?(?<=\[^\\d]+?){2}c*?|ab{2,}\[0-9]{1,2} *", "i", "abbca", 3)
	cr("rx40", "\\.", "m", "\nabx", "", 1, 0)
	cf("rx41", "1+(?<!bc(\[^ab ](?<!bc{1,2}?ab{0,2}| |\\L{2,}\\l??| {1,2}?\\1\\A{2,}){,2}(?<=\\w+?c\[^ab ]\\2{2,})+?)?|a+\[^ab ]*?\\L+){2}\\A{2}", "i", "AAé.aa\n.", 3)
	cf("rx42", "\\Z\\D*(\\D{1,2})|cc$?", "gm", "bcb.\nb   ", 3)
	cf("rx43", "\\d??", "", "bc", 3)
	cr("rx44", "\[^ab ]x${2}", "m", "Axab.a\na\n", "X", 1, 0)
	cf("rx45", " ?\\d??( \\w{1,2}?){1,2}?", "gm", "xabcx . A", 3)
	cs("rx46", "\\2", "g", "\n", 1, 0, 0)
	cf("rx47", "b{1,2}\[^ab ]{2,}\[0-9]+\[^a]{,2}|c{1,2}\\b*bc{2}", "", "A.xab c1", 3)
	cf("rx48", "\[\\w ]??\\W*", "gi", "abé1c ", 3)
	cf("rx49", "\\w+\\w?", "", ".x\nx", 3)
/proc/part1()
	cf("rx50", "\\A{,2}|ab*?\[0-9]??", "i", "", 3)
	cf("rx51", "(é*?\[^a]+A{2,}\\w{2,})+ab{1,2}?é+\\b", "i", "a", 3)
	cf("rx52", "(?<!\\w{,2}1){2}A?", "", "éb.ab1bc", 3)
	cf("rx53", " (?=\\w*?\\Z*?\\Z{,2}|\\L{1,2}?)*?\\W{1,2}", "gm", "AxébccA", 3)
	cs("rx54", "\\A+?\\l{1,2}?|\[\\w ]{1,2}\[a-c]??\\b{1,2}?", "i", "abbcbbc1c", 1, 0, 1)
	cr("rx55", "(?!\\S{1,2}a.??|\\l{,2}\\W?)+", "gi", "bbcebcx A. ", "$1-$2", 1, 0)
	cf("rx56", "\[^ab ]{2,}", "", "AéaAAc.", 3)
	cr("rx57", "(?!(?:\\n??${2,}.+b){2}|\\Wé*${2}\[^\\d]?){2}\\2x{1,2}\\Z{2}", "g", "1 bcAb1 1", "", 1, 0)
	cs("rx58", "c{0,2}", "i", "aba\nxbaa ", 1, 0, 1)
	cf("rx59", "\\1{0,2}", "gi", "bcb abcbcAbcc", 3)
	cf("rx60", "éa{1,2}", "", "é.xx", 3)
	cs("rx61", "ab", "m", "", 1, 0, 1)
	cf("rx62", "a{0,2}\\W{1,2}?\\2(?=a{2,}(?<=\\d?|\[a-c]{,2})+)*", "", "bcé.A", 3)
	cs("rx63", " (\\.+)bc{1,2}?", "", "1", 1, 0, 0)
	cf("rx64", "bc+?\\B??\\B\\.{2,}", "", "\nbc\nab A", 3)
	cr("rx65", "\[\\w ]{2,}|x*", "gm", "cxebcA1ebe", "$1-$2", 1, 0)
	cf("rx66", "\[^a]??\\Z{,2}", "g", "a\nAébé1b ", 3)
	cs("rx67", "\[^\\d]{2}\\L?\\d+", "g", "abab1\ne", 1, 0, 0)
	cr("rx68", "\\n{1,2}", "g", "bc1aba1x", "X", 1, 0)
	cr("rx69", "(?<!\[ab]+?\[\\w ]{2,}(?=c{2}\\l{0,2}|c{1,2}){,2}.{0,2})", "m", "bcbbc", "", 1, 0)
	cf("rx70", "$*?\[^a]+(?:(?! +?){1,2}?(\\L??bc$+?){0,2}(a{,2}\\L|.{1,2})*){0,2}.{,2}", "g", "Abbc", 3)
	cr("rx71", " +\\2*\\W+?", "", "ax", "\[$0]", 1, 0)
	cr("rx72", "\[^ab ]{1,2}?(?=(?!\[ab]{1,2}?|ab+?\[a-c]){2,} ??(?<=\[0-9]{2})??ab|(\\L\\n+?|\\L??|\[^\\d]{2,})^{2}){1,2}?(?=(?<=$(?:bc|\[a-c]{2}\\Ax){1,2}?b*|\[^a]+|b(?<=A*?\\w{1,2})A{1,2}?)+?(\\1*?\\W{,2}\\D\\A{2,}) {1,2}\[a-c]{2}){2}", "gm", "a1ecbc1 \n", "X", 1, 0)
	cr("rx73", "(\\L){0,2}Ac", "m", "bcabxbc", "X", 1, 0)
	cf("rx74", "\[^\\d]", "", "bx1bc", 3)
	cr("rx75", "\[0-9]+?|\\1*bc\[0-9]*", "g", "abxx .b", "\[$0]", 1, 0)
	cs("rx76", "\[^a]{0,2}${,2}\\.{1,2}?\\.", "", "ee\n", 1, 0, 1)
	cr("rx77", "\\D*?", "g", "xx xaac", "$`|$'", 1, 0)
	cr("rx78", " {0,2}^\\W{2,}", "g", "bc ", "\[$0]", 1, 0)
	cf("rx79", "1+?", "gi", "\nb", 3)
	cf("rx80", "\\W{2,}", "g", "abb\nA.Ax.1", 3)
	cr("rx81", "\\A{2}(?<=\\.+\\W{2,}\[^a]\\B{2})*?\[ab]{2,}a|\\n??\\1??\\1{2,}", "m", ".bc\n\nA1aab", "$1-$2", 1, 0)
	cr("rx82", "\[^\\d]*?|\[0-9]{0,2}\\2*", "", "A\nAabab1", "X", 1, 0)
	cr("rx83", "$\[0-9]+|\\B{2,}\\D??", "gm", " e \ncabcab", "\[$0]", 1, 0)
	cf("rx84", "a", "gi", "ax\nbababca", 3)
	cf("rx85", "\[\\w ]*é(?!(\\n{,2} )*)+(?<=.{1,2}|\\A *?\\Z)*?", "", "abc", 3)
	cf("rx86", "\[^ab ]{1,2}?.*?\[^a]{2,}\\n", "", "c", 3)
	cf("rx87", "x{0,2}\\s{2}\\A{2}.", "g", " \n Ax1 \n", 3)
	cr("rx88", "\\W*?", "", "xec", "$1-$2", 1, 0)
	cr("rx89", "(?:\\A?1?)*\[^ab ]{,2}", "g", " \nabe cbbc", "$`|$'", 1, 0)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
