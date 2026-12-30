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
	cr("rx0", "\[\\w ]*a{2}\\d{2}c{0,2}|ab+\\D*?", "", "c", "$`|$'", 1, 0)
	cr("rx1", "\\A", "", ".\nb", "", 1, 0)
	cs("rx2", "c?a{2,}(?=(\\s(?!\\L{2}\\d*|\\1?){0,2}\\d*(?!\\2*)|\\Z*?\\D$)${,2}\\L\\B|\\d??\\w(?<!\[a-c]\[^a]\\Z{1,2}\\2{1,2}|\\D+?b)+\\D)(?=x^??|\[\\w ]*\\d??\\s)*", "gm", "abcbc.xab", 1, 0, 1)
	cf("rx3", "(\\l(?<!\\L+\\2{0,2}|1+?\\1b{2,})\\1??|\\S|\\nb{1,2}A*?\\n*?|\\dé{2,}.)?(?<!(\\2{1,2}?(?<!\\b)*1*|\[^a]{,2}\\S?)(\\d{1,2}|A?)|(?:\[^\\d]{2,}|1{2}\[^a])*\\l{1,2}){0,2}\\.|\[a-c]{2,}\\b{1,2}?", "m", "\n\n bx", 3)
	cf("rx4", "A{,2}\\B{0,2}(b?$*|\\A?\\B(?!\\ba??\[ab]\\b|\\D\[0-9]{0,2}){0,2}\[0-9]*){1,2}\[\\w ]?", "i", "cabcabcaxbca", 3)
	cr("rx5", "\\d+?\[^\\d]{,2}\[^a]+^", "g", "", "$`|$'", 1, 0)
	cf("rx6", "\\B?", "", " é bcab\n", 3)
	cf("rx7", "^{1,2}?", "g", "A\nbc. é", 3)
	cf("rx8", "\\d{1,2}\[a-c]{1,2}?", "", "abcé1bc ca", 3)
	cf("rx9", "\\B??\\B??", "", " AA.a1", 3)
	cs("rx10", "\\L{0,2}\[0-9]*", "", "cx\nA.c", 1, 0, 0)
	cf("rx11", "\[^ab ]{1,2}^ {,2}\\w?", "", ".bxxx a", 3)
	cr("rx12", "${1,2}\\D((bc{1,2}.ab+|\\W{2,}$?^{2,}|x??\\1{2,}\\w)*?){1,2}(?<!\\l\\b{2,}\\.{2,}(?:1+\[a-c]??)){0,2}", "gi", "be", "\[$0]", 1, 0)
	cr("rx13", "é+1??", "i", "bc1bceAaabe", "$1-$2", 1, 0)
	cf("rx14", "(?<!(?=\\1*\\n{2,})bc\[^ab ]+){2}", "i", "11cc.1..", 3)
	cf("rx15", "(?<!x\[^ab ]??\\Z{1,2}?|\[^a]{,2}x{0,2})\\D\\dx", "g", "", 3)
	cf("rx16", "(\\w\\D+?\[^ab ]*?)?\\1?", "gi", "A \n.", 3)
	cf("rx17", "\\l\\A*\\s", "i", "é1c 1 ", 3)
	cr("rx18", "($*?\\1\[^ab ]{2}|x?|\\s\\W)+", "gi", "c\n...x", "$1-$2", 1, 0)
	cf("rx19", "\[\\w ]", "", "Aé", 3)
	cr("rx20", "\\w??a*?\\2+", "gm", "x cbc1", "", 1, 0)
	cr("rx21", "\\Z", "", "", "", 1, 0)
	cs("rx22", "\\.\[ab]?(A+\[\\w ]{1,2}|\[\\w ]+?\\Wc{1,2})*", "gi", "", 1, 0, 0)
	cf("rx23", "((?<=\\S?A{,2}bc{1,2}?)+?1?((?:\\w$)+?(?:\\Z?\\Z{2}\\L {2})A{2,}b{2}|bc+? \[^ab ]{,2}|\\Z\\w{2}(?=\\d??|é+${2,}xé{2}){1,2}?|\[a-c]){0,2}\\A)?${0,2}", "m", "bxb\nab", 3)
	cs("rx24", "\\L{0,2}\\b{2,}\\1{2} ", "gm", "1 bab abc", 1, 0, 0)
	cf("rx25", "\\D??((\\Z*?\\.)+?){,2}${1,2}", "gm", "", 3)
	cr("rx26", "(?<!\\w+)A{1,2}\\w{0,2}", "m", "1bcaeb.ababc", "$`|$'", 1, 0)
	cf("rx27", "\\w{2}|\\s", "gi", "bcé", 3)
	cs("rx28", "\[^ab ]\\D*?|\\2", "", "A1\nbaxba", 1, 0, 0)
	cs("rx29", "\\A*?.\\s{0,2}", "", ".", 1, 0, 0)
	cf("rx30", "\\L", "", "Aaba", 3)
	cr("rx31", "\\B{1,2}?$\\w{2}", "gm", "xbc", "$1-$2", 1, 0)
	cs("rx32", "\[0-9]{1,2}\\W", "", "eb", 1, 0, 1)
	cf("rx33", "\[a-c]?", "", " ", 3)
	cr("rx34", "(?!\\Wc\\n{2,}){1,2}?", "g", ".e.c", "$1-$2", 1, 0)
	cf("rx35", "\\W{2,}(?<=\\WA*?|\\1\[0-9]{2,}|ab*?\\L|\\w?\\B{,2}c)*?\\w??(?=(\\d{0,2}\\A?\\s{1,2}?){2}\\2{1,2}\\Z*?)+?|\\l{,2}\[\\w ]", "", "abcabab11", 3)
	cs("rx36", "(?<=c{2,}){,2}", "", "bc ", 1, 0, 1)
	cs("rx37", "\[^a](?<!\\Z{1,2}?\[0-9]{0,2}\\d??)(?<=ab{1,2}(?:(?!\\w{2}\[^a]){,2}ab?|bc|\\l{1,2}\[^ab ]?)*?)?", "i", "", 1, 0, 0)
	cr("rx38", "\\B{2}\\d{2,}\\W\\.", "m", "a  \n\nbc", "$1-$2", 1, 0)
	cs("rx39", ".*?\\Z*?\[0-9]??\\w", "g", "e\n\nabac", 1, 0, 0)
	cs("rx40", "A{,2}", "m", "", 1, 0, 0)
	cs("rx41", "(?:(\\s\[\\w ]??\\Sc{0,2}|\[^ab ] )*)\[\\w ]*?\\lbc{1,2}?", "m", "abcA1.", 1, 0, 0)
	cs("rx42", "${1,2}?", "", "bb\n", 1, 0, 1)
	cf("rx43", "(?=\\S{1,2}?|\\B{,2}){1,2}?\[^\\d]+\\Z*?", "gi", " .", 3)
	cr("rx44", "$*?", "gm", "abA.ac", "", 1, 0)
	cr("rx45", "\\A+\\.+?.{1,2}?\\A{0,2}", "", "", "$1-$2", 1, 0)
	cf("rx46", "${1,2}?a{,2}\\D*\[\\w ]|\\d*?\\l?", "g", " éabb.", 3)
	cf("rx47", "\\d{2}(?=\[^a]*?\\b)??\\S{1,2}b*", "i", "éabéabab", 3)
	cr("rx48", "(?<!c{2}\\W*?c{2}|(a+?$|\[^\\d]${1,2}?)|\\b{1,2}${1,2}?\[^a]){1,2}?(?<=b+?1${2}){2,}", "", "1bxaAe1", "\[$0]", 1, 0)
	cf("rx49", ".{0,2}\\B1", "", "bbcc", 3)
/proc/part1()
	cf("rx50", "\\2??", "gm", "xAé c\n1 ", 3)
	cf("rx51", "\\D*?\[0-9]\\L+bc{0,2}", "g", ". ", 3)
	cf("rx52", "\\w", "g", "c.babcaé1", 3)
	cr("rx53", "(bc{2}$*?\\Z\\B{2})?x?\[ab]{,2}", "", ".bcab", "$1-$2", 1, 0)
	cr("rx54", "(?=b*?)\\.{1,2}a{,2}(?=A?\[^\\d]{1,2}?\\b+?\\b+){0,2}", "i", "abaac x x", "", 1, 0)
	cf("rx55", "A+?\\W+\\S?a", "g", " AAc\néc.A", 3)
	cf("rx56", "bc?\\b{,2}", "gi", ".bc1bx", 3)
	cr("rx57", ".{0,2}\[^\\d]*?", "g", "bcab1b", "$`|$'", 1, 0)
	cf("rx58", "\\A??A*?\\b*\\S*", "i", ".ab", 3)
	cr("rx59", "\\n{1,2}\[0-9]+^{1,2}", "m", "", "$`|$'", 1, 0)
	cf("rx60", "bc\\b\\L +", "gm", "\n", 3)
	cr("rx61", "1", "gi", "c.ecbcbc.1", "$1-$2", 1, 0)
	cf("rx62", "\\n{,2}\\2(?<!\\B?|(?!\[\\w ]{2,}\\L*^+?|^A{,2})(?!\\b??){0,2}|${2})??", "i", "Axbc1é A", 3)
	cs("rx63", "\\Sc+\[^ab ]{1,2}\\Z{2}", "gm", "eA\n", 1, 0, 1)
	cf("rx64", "((?:\\w\\.{,2}\\s*?|\\l )*?)\\s??\[a-c]{1,2}^+", "", "x.\nbaabc\n", 3)
	cr("rx65", "\\n{1,2}?", "", "x1Aa1", "", 1, 0)
	cf("rx66", "A??\\s+?\\d\\L{2}", "m", "xab", 3)
	cs("rx67", "\[^\\d]{,2}|\\W*?\\n??", "i", "e ", 1, 0, 0)
	cr("rx68", "\\n", "gm", "bceAbcbcxbc.", "$`|$'", 1, 0)
	cr("rx69", "\\s??abc", "i", "exebc\nAbce", "$`|$'", 1, 0)
	cf("rx70", "\[0-9]{,2}(?=\\w+b{1,2}?ab{2,})??(?:\[a-c](?<=a\\1{2,}(\\.+\\A?A??|\\2{2,}x{0,2}\\W){2,}|$+){0,2}|\\s)?\\2|ab{0,2}", "gm", "éxb", 3)
	cf("rx71", "(A*?(?:\\Z{1,2}?)+?ab{0,2}\[ab]{,2})+", "g", "cx 1", 3)
	cf("rx72", "\\A+\\2+(\\L)", "m", "ab1ab\nbc A.", 3)
	cf("rx73", "\\A(?=(?=\\b{0,2}|\\b*\[ab]*\\l\\l|\\2\\n{1,2}?\[a-c]??)??)é{2,}", "", "ab.ab1...b", 3)
	cr("rx74", "\[^\\d]1*\\D", "i", "", "", 1, 0)
	cr("rx75", "c{1,2}?(?<=\\1A{2}(?:\[^\\d](\\A??x*\\2{2}|\\D{0,2}\[ab]\\l??\\A+)?b\\A))^{0,2}", "g", "1 abe", "$`|$'", 1, 0)
	cs("rx76", "(?!\\.){0,2}\\W{,2}a*?(?!1+?1(?<!^{1,2}?\\l{1,2}?\\D{1,2})+){1,2}", "m", "\nbbceA.", 1, 0, 1)
	cf("rx77", ".+?\\n{,2}", "", "b.éa", 3)
	cf("rx78", "\[\\w ]+((\[0-9]?|(?!\\1|\\b+\[^ab ]\\l|.{2}\[0-9]*?\\n{1,2}?)+){1,2}\\d??\\l*|\\B+)\\2{2}\\l+?", "i", "bc.", 3)
	cr("rx79", "\\.\\w{2}\[a-c]{,2}", "gi", "babc", "X", 1, 0)
	cf("rx80", "é*bc*", "", " \nba.ba", 3)
	cs("rx81", "\[ab] *\\w{1,2}?", "m", "xA", 1, 0, 1)
	cf("rx82", "\[^ab ]{1,2}c+?(?:\\.+?\\l{1,2}?\\S+|x{2}(?!\\D)+?^??)?a??", "m", " bbéa.", 3)
	cr("rx83", "^{2}\[^\\d]", "g", "a\na1.", "\[$0]", 1, 0)
	cf("rx84", "\[0-9]+?\\w \[ab]{2,}|\\W\\s*?\[^a]{2,}", "", ".1acx", 3)
	cr("rx85", "\\l{0,2}", "", "xabxebxbc ", "$`|$'", 1, 0)
	cr("rx86", "\\W{,2}(?:\\.*\\s*?(?<=c{0,2}\\Z*a{1,2}|\\W{,2}\[ab])*\\2*|\\1\\n*(\[0-9]{0,2}|(?=\\.\\d{1,2}?)+?(a*)?\\W{2}))\\Z+A", "g", "\n\nx 1AabaA", "$1-$2", 1, 0)
	cr("rx87", "bc{2,}\\l\[a-c]*.{2}", "", "cbcababAbc", "$`|$'", 1, 0)
	cf("rx88", "\\s+bc\\b*\\B{,2}", "", "baéb1ca  ", 3)
	cs("rx89", "(?<!\\L*?é+\\w{1,2}|c\[0-9]?){2,}$+\[ab]{2}\\A+?", "gm", "1Aabxxa", 1, 0, 1)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
