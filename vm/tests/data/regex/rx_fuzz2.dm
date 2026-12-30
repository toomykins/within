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
	cs("rx0", "(?:\\.+?c+){1,2}", "i", "xaa1A1\n\n", 1, 0, 0)
	cf("rx1", "b+\\S{1,2}", "gi", "cA\n.é1ab1", 3)
	cs("rx2", "(?<!A*?\\n{1,2}A{,2}\\2{,2}|\\D+?1??\[0-9]{2,})?$\\B\\L| +?\[^a]\[^\\d]*", "gm", "  a\n", 1, 0, 0)
	cf("rx3", "\\l*?", "", "b", 3)
	cf("rx4", "\\S+", "m", "", 3)
	cf("rx5", "\[a-c]*", "", "abbc..b", 3)
	cr("rx6", "(?=\\Z*|b{,2}\\S{0,2}\\b*){2}é\\S\\S+|\[^a]\[a-c]*?", "gi", "bxbab abab", "\[$0]", 1, 0)
	cs("rx7", "a*(?=(?<=\\w|\\w?|\\1{0,2}\[ab]{2,}b\[^\\d]+){1,2}?\[^\\d]|é( {2,})(.*?\\L\\Z{,2}|\\Z\[^ab ]|\[ab](?<=\\n??A*\[\\w ]{1,2}?1{2,})??\\D{1,2}?){2,})\\w\\1*", "", "bc", 1, 0, 0)
	cf("rx8", "\\A*?\\B{,2}|\\s*\\1{2,}", "", "é .éx", 3)
	cs("rx9", "\[a-c]{0,2}^*", "gi", "", 1, 0, 1)
	cf("rx10", " {1,2}?\[^ab ]{2,}", "i", "é1..bc", 3)
	cr("rx11", "\\L{0,2}\\A", "m", "bccba\n .", "$1-$2", 1, 0)
	cf("rx12", "\\w{0,2}\\L+?", "m", " Aabcaabbc\nA", 3)
	cs("rx13", "\[ab]\\n", "i", "AxeAa", 1, 0, 1)
	cf("rx14", "\\Z+?\\S|A??\\W", "g", "Aa1aé\nabA", 3)
	cs("rx15", "\\S{1,2}?\\.\\b??", "gm", "bcbc\ne", 1, 0, 0)
	cr("rx16", "\[^\\d]*\\d??|\\2*?\[^\\d]+?", "", "b", "$1-$2", 1, 0)
	cf("rx17", "^$+x{,2}", "gi", "bc x1cb ", 3)
	cs("rx18", "\\S*\\2{0,2}\\B+?", "m", "ab..1.\n..", 1, 0, 1)
	cf("rx19", "\\Z{1,2}?|bc{1,2}?\\d+", "g", "cab1c1", 3)
	cf("rx20", "(?:\\A??\\W{1,2})\[ab]{2}é{1,2}\\B?", "", "a11bcabaccb", 3)
	cf("rx21", "(?!\\Z*?){1,2}?\\b\\1{1,2}?", "gm", "c\n\néAab", 3)
	cr("rx22", "(?<=(?:a+?(?:\\W{2,}\\d{2})1*?(\[0-9]|a{2}\[^\\d]*?\\S{1,2})*| ?\\B{0,2}\[^\\d]+\\W?|\\.{2}){2,}(\\.1+?\\n+?\\S|\\L?\\L{0,2}c*)+?)\[^a]*", "", "bcbc", "", 1, 0)
	cf("rx23", "A??", "", ".xéabb", 3)
	cf("rx24", "c{,2}\\s+?b?\[^ab ]{0,2}", "gi", "\nc.", 3)
	cf("rx25", "^{0,2}\[^ab ]?bc?\\B??|1*?\\S??", "gm", "éxb", 3)
	cf("rx26", "\\b", "g", "Ab\nA.", 3)
	cr("rx27", "\\D{0,2}bc+?", "i", " cabx  ab", "\[$0]", 1, 0)
	cs("rx28", "\[a-c]?\[^ab ]*?(?!\\s{,2}1{0,2}\[a-c]*?(?!\\1|ab{0,2}\[^a]+?\\w{1,2}){1,2}?)*?b{1,2}?|\\W?\\b*?\\1", "m", "bcx", 1, 0, 0)
	cf("rx29", "\\S{2,}", "", "ébcxA", 3)
	cf("rx30", "\\w{1,2}(?<!\[\\w ]{1,2}?\[0-9]*(?:a{1,2}\\1.{2,}\[a-c]+|b{1,2})??|\[a-c]*?){1,2}(?!\\2?|\\Z\[0-9]+?\[^a]){0,2}", "gm", "c\n", 3)
	cf("rx31", "(?!bc{2,}bc+){1,2}(?:é+?1{,2}|\[\\w ]*?^)b{1,2}?", "gi", " A.A", 3)
	cr("rx32", "\[a-c]+${2,}(?<=\\AA{,2}|\\A{,2}${1,2}\\D*|\\n+\\b{0,2})+?a{0,2}", "", "bba11ab1", "", 1, 0)
	cf("rx33", "\[^\\d]{1,2}?\[a-c]{,2}b{1,2}|\\Sa{2}", "i", "bcabaAbcab ", 3)
	cf("rx34", "(?:\\n{,2}\\d?\[a-c]{1,2}\\l*?)*?A*?\[\\w ]?", "", "", 3)
	cf("rx35", "\\l?\\l{1,2}?\\S?\[ab]", "i", ".cx", 3)
	cf("rx36", "((?:.{,2}(?<!.+?1\[^\\d]??b?|\\l??)?\\B{,2}\\W*?)??\\w?(\[\\w ]|ab?b)*)|\\n{2,}^{1,2}?x??", "", ".b", 3)
	cs("rx37", "^*", "gm", "bcecb ab.. ", 1, 0, 0)
	cs("rx38", "\[ab]{2,}c{2}", "i", "1cebbcacbc", 1, 0, 0)
	cf("rx39", "\[^a]+?\\s\\l?.{2}|\[a-c]{,2}", "gi", "Ab1 a1", 3)
	cs("rx40", "\[^ab ]{1,2}", "g", " accc.", 1, 0, 0)
	cf("rx41", "(A(\\L{2,}|\\b*\\l+?)+?\[^\\d]??){1,2}?\\A??\\l{2,}A{2,}", "g", "babax\nabA.", 3)
	cs("rx42", "\[\\w ]+$\[ab]{2,}(?!\\DA*|\[^a]c{0,2}\\.*?){0,2}", "gm", "ab e", 1, 0, 1)
	cs("rx43", "(?<= \\L{2}c{,2}bc|\[0-9]+?(?:\[^a]+)*x\\l)\\W(\\B.?(?!(?:b{1,2}\\w{0,2}\\l{2,}|\\D{2,})|(?<!\\l\\s?|\[ab]*)*?${1,2}?)?x|\\.{1,2}x??c??){1,2}?", "", "ab1xab\nab\nbcb", 1, 0, 0)
	cf("rx44", "\\S\\W{1,2}?|\\L{1,2}?$*", "i", "b11", 3)
	cf("rx45", "\[^ab ]{1,2}?a|x", "gm", "é   baa", 3)
	cf("rx46", "ab", "gi", "", 3)
	cf("rx47", "\\d+?\\1+?|\\.?", "gi", "bcbcaabcbbcA", 3)
	cf("rx48", "\[^a]{2}", "", "bc b", 3)
	cf("rx49", "\\s+?\\W{2}\[^a]?", "i", "A", 3)
/proc/part1()
	cs("rx50", " {,2}(?=é\[^\\d]{0,2})??é*?", "gm", ". ", 1, 0, 0)
	cs("rx51", "\\S{0,2}c*c", "", "eccA", 1, 0, 0)
	cr("rx52", "\\D\[a-c]\[\\w ]\[ab]{1,2}?", "gi", "Aaax\neab", "$`|$'", 1, 0)
	cr("rx53", "\\w{,2}\\D+", "", "beca1.aab", "\[$0]", 1, 0)
	cf("rx54", "\\S\\W{2} ? ?", "", "\nabc.aabbc", 3)
	cf("rx55", "(?!(?<!\[\\w ]{,2}\[ab]{2}a){,2}\[\\w ]{2,})+?(\\d{1,2}\\B(?<=\\W+?\[0-9]+?\\b{,2}){0,2}|\\W\\b{0,2}1){0,2}\[\\w ]{1,2}?|\\1{1,2}é?", "m", "a", 3)
	cf("rx56", "x\\.{0,2}ab+?", "i", "axcx", 3)
	cf("rx57", "\\b+?", "gm", "\nabcaa", 3)
	cr("rx58", "\\A??(é{2,}\[ab]{,2}\\1{,2}\[\\w ]*?|\[ab]{1,2}?\\A\[^ab ]??é|\\D{2})??\[^a]?.", "m", "1ec  bx", "$1-$2", 1, 0)
	cr("rx59", "\[0-9]{2}\\W{,2}ab{0,2}\[^a]{2}", "g", "cx1bc\nbcbc", "", 1, 0)
	cr("rx60", "\[^\\d]?ab{2}\[\\w ]*", "g", "ab bcabbabce.", "$1-$2", 1, 0)
	cf("rx61", "\\L|\\B+\\Z+\\.{2,}", "g", "abbc", 3)
	cf("rx62", "b{0,2}\\D+\\s{,2}\[^a]", "", "\nb.b", 3)
	cr("rx63", "\[a-c]{1,2}?\[ab](?!\\L?)+?bc+?", "gm", "a", "", 1, 0)
	cs("rx64", "\[a-c]*?é{2,}\\.", "gi", "cx1eabbc", 1, 0, 1)
	cf("rx65", "(?=\\d1\\l*?\\Z{2})+?\\2{,2}é{2,}", "", "abc . bc b", 3)
	cf("rx66", "(?!(?=b{0,2}\\W+|(\\L\[a-c]{2}|\\1*\\B\[^\\d]??|\[a-c]{,2}\[0-9]{0,2}){1,2}?c+)*?(b{2,}(?=1.*?1{,2}){,2}\\.*x{1,2}?|ab)??\[ab]*^*|\\s\\W*?a??)\\d??A+ *?", "g", "cababA1", 3)
	cf("rx67", "\[ab](?!\\S{1,2}1(?!\\D+?\[^ab ]*b{2,}|\\s{1,2}é{2})+?c??|(?<!\\2+?){0,2}bc\\L(?<=\[a-c]*?\[^\\d]\\.*A?|(b\[^\\d]+?)){1,2})(?=\[0-9]*?){,2}|bc{2}\\D{,2}\\b??", "gi", "1xc.éé\nxa", 3)
	cs("rx68", "\\2{2,}x+(?<=\\Z{1,2}.+?)", "gm", ".xxbabe.abb", 1, 0, 1)
	cr("rx69", "é?", "i", "x.A11\n1a", "$1-$2", 1, 0)
	cf("rx70", "\\L{,2}\[ab]", "m", "\nab", 3)
	cs("rx71", "a{0,2}\\.\[a-c]+?a", "", "x..\n.", 1, 0, 1)
	cf("rx72", "(?!\\n{,2})+1", "", "\n", 3)
	cs("rx73", "\\L{2,}((?<=(?!.{1,2}1{0,2})?1(?!ab{1,2}\\L?? {2,}\\L{0,2})*\[^\\d]?)c|\\D{,2}\[\\w ]{,2}\\w){2}(?!\[^\\d]?x{,2}\\L{0,2}|b{1,2})??", "i", ".x bcab", 1, 0, 0)
	cf("rx74", "$A{0,2}(?:(?<!a\\d(?<=a{1,2}\\d)*?)+?é(?:\\Z{2,}\\l{0,2})+\\A*?)", "i", "a", 3)
	cr("rx75", "\[a-c]* {1,2}", "", "x  xcaxA", "$`|$'", 1, 0)
	cs("rx76", "ab+(\\d{2}.??\[\\w ]*\\s{0,2}|(?:\\Dbc*?\[\\w ]+\\A{2}|\[^ab ]x+?\[^ab ]+?1){0,2}\\d{2,}\\s+?)\[a-c]*(?<=\\W+){2,}", "m", "ebbc\n1", 1, 0, 0)
	cs("rx77", "é*?", "g", "bceAbcbc ", 1, 0, 1)
	cf("rx78", "a+?\[ab]\\.*?bc??|\\l*\\w?", "gm", "é.ab", 3)
	cr("rx79", "\\1{1,2} +\\2{1,2}", "gi", "1abAcab.", "", 1, 0)
	cf("rx80", "^?\[\\w ]?\[^\\d]{,2}", "gi", "Abcab", 3)
	cf("rx81", "\\1{1,2}(?<!b+?\\Zc{1,2}?\\l{1,2}){1,2}?b?", "", "c .", 3)
	cf("rx82", "\\1*c*a{,2}", "gi", " 11abababcxab", 3)
	cf("rx83", "\\l{2}\[^a]*\\.*?\[^ab ]+?", "g", "\n.b", 3)
	cf("rx84", "(?:\\D\\n{2,}(?<!x*?\\w|A{1,2}ab?\\la{2})A*|\\L{,2}\\L{2,})?", "", "xab\nAé.Abc", 3)
	cf("rx85", "((?=\\b*?A{2}\\l{,2}\\Z?|\\.{2}\\l{1,2}?)(?:\\D(?!x{0,2}\\b{,2}){1,2}\\s\\2+?)+?\\s+){,2}\\w{1,2}", "m", ".xbxcbc1\n", 3)
	cs("rx86", "é.", "i", " aax", 1, 0, 1)
	cf("rx87", "^?\[^ab ]", "m", "é11bc\n\n\nx", 3)
	cr("rx88", "(?:1{0,2}){1,2}^*?", "", "bc\n", "$1-$2", 1, 0)
	cf("rx89", "\\d+", "gm", "bcc", 3)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
