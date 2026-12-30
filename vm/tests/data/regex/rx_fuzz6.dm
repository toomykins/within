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
	cf("rx0", "a?", "i", "bccaé", 3)
	cf("rx1", "$", "", "1\n\nxbcxAcbc", 3)
	cf("rx2", "(?<!\\A\[a-c]*|\\1{1,2}\[a-c]{2}){,2}.{2}\\D*?", "", "", 3)
	cf("rx3", ".(?!\\W\\w{,2}(?<!ab{2,}\[\\w ]*|\\.+)+){1,2}\[^a]", "", "1 bxA", 3)
	cf("rx4", "\\n*?\[\\w ]{1,2}?", "", "Abc", 3)
	cf("rx5", "(?!\\n+\\w{2,}a{,2}|(?!\\n*ab{,2}\[^ab ]{,2}\[^\\d]*)){1,2}?(\[a-c]??cx+|\\L{1,2}\\L{2,}\\w??A{2,})?$a?", "i", "bc b\nba", 3)
	cr("rx6", "\\L??x{1,2}?\[^ab ]{0,2}", "g", ".xAAA", "X", 1, 0)
	cf("rx7", "\\Z+é\\.", "gi", "b.\nab1", 3)
	cf("rx8", "\\. *?", "", " ababAaba", 3)
	cr("rx9", "\\L{2} \\Z{2}", "", "bab", "\[$0]", 1, 0)
	cr("rx10", "(?!(?=(?<!bc{,2}\\l{1,2}\\B{,2}\\w{2,}|\\L{2,}${0,2})(\\w{1,2})ab|(?<!\\B\\l{2,}\\Z\\s*?|\\.??\\1^{1,2}?)??(\\w{1,2}?\\Z?.?\\2|b{2,})+){1,2}1+(\\L*?\\A{2,}b*| +|(?<=\\l{2,}\\2+\\A{,2}\\l){1,2}\\S+?\\d{,2}(?:\\.*)??){2}){2,}\\W", "m", "", "$`|$'", 1, 0)
	cf("rx11", "\\.{2,}|$", "i", "AAcbc", 3)
	cs("rx12", "bc+1*(?!(?<=\\n{1,2}\\2{0,2}(?<=\\b* {2}\[^\\d]))*(1(?:\\l*\\Z?\[a-c]*\[ab]{1,2}?){0,2}\\L)*(?=(\\D{1,2}|\[^ab ]*é{1,2}\\b??)x{,2}(?<!é{2,}|.{0,2}a+?)\\s{2,}){0,2}bc{,2}){2,}\\W{,2}|\\n{,2}\\Z??", "gi", "Aabaee1bc.", 1, 0, 1)
	cr("rx13", "$+b|\\.+\\L", "", "1ae aac", "$1-$2", 1, 0)
	cf("rx14", "(?<=\\W+?(?<=(?<=x{1,2}ab{2}x{2,}1{1,2}){1,2}(?!\\b??ab|\\s{0,2}\\L +?\\d*?)+|\\2?ab*?)?${1,2}?| +\\Z)*?\\b{2}\\l{1,2}?", "i", "éb\nabé.b", 3)
	cr("rx15", "\[\\w ]*?", "gi", "xe1c1", "$`|$'", 1, 0)
	cr("rx16", "a{,2}\\Z|é*?", "i", "bcb1bcbcx", "X", 1, 0)
	cr("rx17", "\[^\\d] \[^\\d]{2,}\\.{1,2}", "", ".11bx.x", "$`|$'", 1, 0)
	cf("rx18", "\\A{2}", "i", "xb", 3)
	cr("rx19", "bc{1,2}\[\\w ]+", "", "aa", "", 1, 0)
	cf("rx20", "(?:$??\[^ab ]^)*?\\1*?", "g", "bcxaé\nbc.1", 3)
	cs("rx21", "1{1,2}?", "m", "a1xababbcA", 1, 0, 0)
	cf("rx22", "\[\\w ]\\dab*?(?<=a??\\B?)|\\B{1,2}?", "", "aabAabcaé", 3)
	cf("rx23", "\\w*\\.??|\\W{0,2}", "gi", "", 3)
	cr("rx24", "b\\D+?\[0-9]{1,2}?\\B*?", "gm", "aabacac x ", "$1-$2", 1, 0)
	cr("rx25", "bc{1,2}\[ab]+\[ab]{1,2}(\\S{1,2}?(?<=1?? {1,2}?)ab(?<!(?<! \\.)??\\A|\\A{1,2}\\1|A??\\b+\\D{1,2}){1,2}?|\[^a]{2} ??)", "g", ".", "\[$0]", 1, 0)
	cf("rx26", "(?<!^){0,2}", "gi", "bc\nabA1.abc", 3)
	cf("rx27", "^??\\w{,2}|\\1{2}\\.*?", "m", "ab \n. ", 3)
	cr("rx28", "\\w+", "gi", "bcabcba\n .b", "$1-$2", 1, 0)
	cr("rx29", "b\\L\\A+?\\b", "", "AcA", "\[$0]", 1, 0)
	cr("rx30", " {2,}(?:\\W??\[0-9]{0,2})\\D{0,2}", "gm", "c", "", 1, 0)
	cf("rx31", " \\Z\\w*", "", "\n1x", 3)
	cf("rx32", "\[ab]+\[ab](\[^ab ]{1,2} *\[ab]{0,2}){0,2}^{2,}", "gm", " 1é\naa.A", 3)
	cr("rx33", "\[a-c]", "", " ", "X", 1, 0)
	cf("rx34", "$+ {,2}", "gi", "bcbbc Aba", 3)
	cs("rx35", "(\\s| 1{,2}.?)$+", "g", "ee ", 1, 0, 0)
	cf("rx36", "\\1??a{1,2}(?!(?!ab^*.{0,2}\\l*?|\\Z\[^ab ]{2}\\Z*?)??\\.*?(?<!\\s+?\\s{1,2})){0,2}\\w{0,2}", "gm", "ab.a.11", 3)
	cr("rx37", "\[0-9]", "", "abc\nbxbc", "\[$0]", 1, 0)
	cr("rx38", "\\1*?ab{2,}\[ab]{0,2}", "m", "bbAA11", "$`|$'", 1, 0)
	cr("rx39", "(?!ab+?(?= {1,2}A{1,2}x*)+?((bc{2}\\Dc+?\\.{1,2}|\\d??\[^ab ]{,2})\[0-9]{1,2})+\[^a]){0,2}", "m", "a", "$`|$'", 1, 0)
	cr("rx40", "a{,2}.+?b*?", "i", "eab", "$`|$'", 1, 0)
	cs("rx41", "\\B{2,}\\1{1,2}?|\\d", "", ".aba", 1, 0, 0)
	cf("rx42", "\[\\w ]{,2}\[0-9]{2}.+bc{,2}", "m", " Abcxécc", 3)
	cf("rx43", "a*\\d{0,2}(\\n|\\D*?\\A{2}.{2,}|\[0-9]{1,2}\[0-9]{2,}\\B{1,2}?\\B{2})", "gm", "cbx1", 3)
	cr("rx44", "A{0,2}\\2", "", "ea", "", 1, 0)
	cf("rx45", "\\Z{0,2}\[^ab ]*", "i", "aba\nbca\n", 3)
	cf("rx46", "(?=b{0,2}){,2}|\\b{,2}\\s{1,2}?b{0,2}", "g", "éAA.a é", 3)
	cf("rx47", "1{,2}(?:\\n??(?:.??|\[a-c]{1,2})A|(?<!.?^??\[ab]??|\[^\\d]?\\Za+)+?\[0-9](b\\d\[\\w ]{1,2}?\\1)+|\\D+\\S{0,2}\\w{1,2}?){2}", "m", "\nbc 11.ababb", 3)
	cs("rx48", "\[0-9]{1,2}?(?<=\[a-c]{2,}\[^a]{0,2}\[0-9]?\\A{,2}){1,2}?A+?", "gm", "x.\n\nAAA.", 1, 0, 1)
	cr("rx49", "\[\\w ]+", "i", "\n", "$1-$2", 1, 0)
/proc/part1()
	cf("rx50", "^{,2}(\\d??1?\\D+(?!A{2}){0,2}|\[\\w ]{,2}x{2}|A)+\\Z", "g", "a.éab", 3)
	cs("rx51", "\\A+?", "", "", 1, 0, 1)
	cs("rx52", "\\D*\\b{,2}^(\[\\w ]{0,2}\\l+é{,2}\\B+)??", "m", "e\n", 1, 0, 1)
	cr("rx53", "\\L+", "i", "ab.aeec.bc", "\[$0]", 1, 0)
	cr("rx54", "b{0,2}\\l{0,2}\\S??|\\B+", "gi", "1ab\n", "$`|$'", 1, 0)
	cr("rx55", "\\2+?\\1*\\b*?\[\\w ]{1,2}?|\\l{1,2}x{1,2}?ab+?", "", "xbcbcbc\nab", "\[$0]", 1, 0)
	cf("rx56", "\\A{2}|\\L?", "g", "1\n1Aabbbbab", 3)
	cf("rx57", "\[0-9](?<!ab??\[^ab ]|${0,2})+?", "gm", " a\nbc.ab.c", 3)
	cf("rx58", "bc{2,}(?:\[^\\d]{2}\\2+?é(?<!(\\sA{,2}|\\S|\\Z{1,2})\[^ab ]*?)+){2,}(\\.{2})|\\Z{,2}\[^a]??", "i", "Abcxaaa.", 3)
	cf("rx59", "\\2{1,2}?\\L\\Z*", "g", "abbAbbc.", 3)
	cf("rx60", "(?!\\l{1,2}?\[^ab ]{,2}\[\\w ]?\\1*?)*", "m", "", 3)
	cf("rx61", "\\d{2,}\\d*?A*?\[0-9]{,2}", "", ".", 3)
	cr("rx62", "\\1+?\\s+", "m", "1ebc.aab c", "", 1, 0)
	cf("rx63", "\\Z{2,}\\b*${1,2}", "gm", "", 3)
	cf("rx64", "(?!\\n??b){,2}(abc{,2}\\L?|\\n??|\\S|\\n{0,2}\\b+?)|\\Z{1,2}", "m", "", 3)
	cs("rx65", "\\L*\\Sbc{2}$|é+?\\1?", "m", "", 1, 0, 0)
	cr("rx66", "\\B{,2}ab{0,2}(a*\[ab]??\\D{2,}|^\\1{1,2}?\\b{1,2})?", "", "AAabc\nxab", "\[$0]", 1, 0)
	cr("rx67", "x{2}\\w\[ab]+\\D", "g", ".xAabAA", "\[$0]", 1, 0)
	cf("rx68", "bc{1,2}?\[^ab ]{2,}", "m", "cx.éé.a.ab", 3)
	cr("rx69", "c{0,2}(\\L?)*?\[ab]{,2}", "", "", "$1-$2", 1, 0)
	cr("rx70", "\\B+?(^\\W+?\\S\[0-9]{2,}){1,2}?", "i", "e \nb.", "", 1, 0)
	cf("rx71", "\[\\w ]+?\\w?(é\\l{2})*?", "i", "1 ébccxéa", 3)
	cr("rx72", "(?<!.{1,2}\\.+?c{2}\[^ab ]{,2}|\\l{1,2}?\\Z{1,2}?$*?)*\\A(\[^ab ]\\1{2}a)+", "gi", "aac", "$1-$2", 1, 0)
	cf("rx73", "\\b{,2}\\s*\\Z{0,2}", "i", "..", 3)
	cf("rx74", "1*?|\\Z*?b", "m", "xb", 3)
	cs("rx75", "\\1c{1,2}?", "", " xbce", 1, 0, 1)
	cr("rx76", "é*?(?!1+a)+?(\\L+\\1{0,2}1*?)(\\W+(^.{,2}${2,}\\D{0,2}|(?=1?){1,2}\[^a]{2})\[\\w ]+?)?", "gi", "abcc1", "", 1, 0)
	cf("rx77", "(\\.){,2}(?<=\\D*(\\2{1,2}ab??)*\\B\\2+?)*?^??|\\S*é*.", "", "abAA111.", 3)
	cs("rx78", "\\b{2,}", "", " .abbcbca ", 1, 0, 0)
	cf("rx79", "(?!\\B{0,2}(?<=ab*)+\\L\\d|\\n{,2}x{1,2}?(\\L??|é\[^a]\[ab])*(?<=\[^\\d]{1,2}?\\.{2,}\[^a]+|é+?\\.\\w{,2})){2,}(?:\\2|^?\\.+?)?\\S{2}\[0-9]", "i", "c.\nébcé", 3)
	cs("rx80", "\[ab]+?ab(?:\\2{1,2}?é{1,2}?\\l{1,2}?|\\A{1,2}?é?\[0-9]{,2}\\n)*?", "", "\n.bc", 1, 0, 1)
	cs("rx81", "(?<=^{2}\\s\\n*ab)?^+(?<!(\\1\\2?A+?\\.)\[^\\d]){0,2}", "gi", "cb11a", 1, 0, 1)
	cr("rx82", "\\S*?\\d\\n", "g", " A\nA\nabbc", "$1-$2", 1, 0)
	cr("rx83", "\\L*?(é?\\l{2}\\d{1,2}a*)", "gm", "ab", "$`|$'", 1, 0)
	cs("rx84", "\\d{,2}${0,2}", "i", "bc a abee", 1, 0, 0)
	cf("rx85", "\\D{1,2}?\\w\\W*", "m", " Axa\nx1x", 3)
	cf("rx86", "(?<!x{2,}x{1,2}\\A{0,2}){,2}", "gm", "b.c", 3)
	cf("rx87", "\\d{,2}(1+?\\l*){0,2}", "gi", "b\n.b\nébb\n", 3)
	cf("rx88", "\\1*?\[\\w ]+(éa*?(?:(?! ??\\S?)?\[^\\d]|(\\D?\[^a]\\B{2}){,2}\\L{2}(1{1,2}\\S??|é{1,2}\\n{,2})+\[\\w ]*?)?\\1|\\.{0,2}){1,2}|\[^\\d]{,2}\\b+", "gi", "", 3)
	cf("rx89", "\\1{,2}\\D+?a{,2}(?=(?:\[^ab ]\\l\[^a]??){1,2}(?:a*?)*?(?<!\[^a]{1,2}?\\L{0,2}){1,2}?)+|A+?", "g", "1bcb", 3)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
