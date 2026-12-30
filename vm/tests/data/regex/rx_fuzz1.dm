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
	cr("rx0", ".+?(?<!\\A?(a{,2}\[^a]b(?!\\A?)*?)*?\[^a]{,2}b{2,})|x\\B{2,}\[0-9]?", "g", "abAe\n", "X", 1, 0)
	cs("rx1", "\\Z{2,}${1,2}(?<=\[^\\d]{0,2}){1,2}?(?<=\\D*?\\L*?^{1,2}\[\\w ])*", "m", "\naA", 1, 0, 0)
	cr("rx2", "^{2,}\\1{2}b*?\\2+", "gm", "xabcbbaAa", "\[$0]", 1, 0)
	cr("rx3", "\\l{1,2}\\D+", "", "bc.xA", "$1-$2", 1, 0)
	cf("rx4", "(?:\\L+?(?<=ab\\Z*|bc{2,})*?\[^\\d]{,2}b{0,2}){2,}(?: ??(\\.+\[^ab ]*(?<!\[ab]{,2}|\[0-9]\\A?^|\\n\\A??b{2}\\Z??|\\b*){2}|\\2{1,2}){1,2}?)\\d*(?!\\B+?\\B){1,2}?|\\w{2}c{2,}.{0,2}", "gm", "c1", 3)
	cr("rx5", "(?!\[\\w ]{1,2}\\1|a|c?)*?é+((?<!\\A??){2}(?<=(\\b{,2}\\Z\\b{,2}|\\1{1,2}?)+?\[ab]??$|(?!\\A??\\l{2}\\.*?)b*?\[\\w ]b){1,2})*(?<!(?<=(\\b??\[0-9]??|\\W)?(?=\[a-c]+?bc{2,}){,2}|\\D+?\\n){2,}b\\S*|\\Z{0,2}\\l|(?:\[^a]*?1*?\\B+?\[^a]){1,2}|\\.??)??", "g", "..", "$`|$'", 1, 0)
	cr("rx6", "\[0-9]{0,2}|ab? {1,2}?", "gi", ".bc1\nec", "X", 1, 0)
	cr("rx7", "\\w+?", "", "abbc", "X", 1, 0)
	cs("rx8", "\[a-c]{0,2}ab{0,2}(?:(?=(?!x+?\\2\[^\\d]{,2}b*?|\\L+?\[^ab ]{,2}\\D{1,2})\\A?|(?<=\\S)??){1,2}\\b(?<=\\1{0,2}\\n\\A{0,2}a+?)?A{2,})??bc?", "", "ab\n\n1abab", 1, 0, 0)
	cf("rx9", "\[a-c]??é*\\Z+?.", "g", "bcéxcAx", 3)
	cf("rx10", "\[\\w ]abbc(?<=\\Z+?\[ab]?)|${,2}\[0-9]\\D??", "gi", "x1ab. \né\n", 3)
	cr("rx11", "\\B*?\[a-c]\\Z{2}", "gm", "x b", "", 1, 0)
	cs("rx12", "\\W+?\\D*bc{1,2}\\Z*?|\\.", "", "\n1A", 1, 0, 0)
	cf("rx13", "(?!\[ab]){,2}", "gm", "bab.c", 3)
	cr("rx14", "bc{0,2}\[^a]*?A{0,2}\[^ab ]{2}", "", "baa", "$1-$2", 1, 0)
	cs("rx15", "x?\\W(\[^ab ]*|\\.c\[^\\d]*|ab\\n*\\L{,2})+?", "gi", " aab", 1, 0, 0)
	cf("rx16", "\\2\\2{2,}\\1{2,}", "", ".ab.b", 3)
	cs("rx17", "( \[0-9]{1,2}?\\w{2}(?!\\S{0,2}){,2}|\[\\w ]\[^ab ]{2}\\d??|(?:\[^ab ]{0,2}\\.\[a-c]?){0,2}1(?<!\\2x+\\A{2}(?:c??\\1{2})+?)\\W{2}){2}", "m", "A", 1, 0, 1)
	cr("rx18", "\\A *(?=\\B{1,2}${0,2}\\B+|\[^a]*\\s+)\\1+?", "", "bbcabe", "X", 1, 0)
	cs("rx19", "\\l{2,}(?:x*?\\n*?$?.+?|\\n\[0-9]{2,}(?<!(?:\\.{2})??\\1{2,}\\.{,2}\[0-9]{,2})+a{2,})", "i", "bcbcab", 1, 0, 0)
	cs("rx20", "\[\\w ]{1,2}1{2}\\s{1,2}?é*|\[^ab ]{1,2}", "gm", "abx", 1, 0, 1)
	cs("rx21", "x{2,}ab{2}\\n?", "i", ".\nbbc ", 1, 0, 0)
	cr("rx22", "(\\w{0,2}\\l(?!\\1{2,})é)+", "gm", "", "X", 1, 0)
	cr("rx23", "(?=\\n{0,2}(?<!(?=\[^ab ]{2,}\\1??)?\\B{1,2}?(?<!\[\\w ]bc??\\w*?|\\S+?\\2)*\[\\w ]+?){1,2}?${1,2}?|bc*(?:\[ab]{2}1{2}|\[^ab ]*?|\\s*?)??)\\.*?(\\B+?\[^\\d]{0,2}(?:(?:c{1,2}\\w??|\\d*){1,2}\[a-c]\[\\w ]))*\[\\w ]{0,2}|\[^\\d]{1,2}?é{0,2}\\.*?", "gi", "ecaab", "", 1, 0)
	cr("rx24", "ab+?\[^ab ]+?", "g", "c\n.b.1b", "$`|$'", 1, 0)
	cf("rx25", "\[0-9]bc*(?!\[ab]{1,2}?\\B{1,2}|\\Z\\W+?a\\S{0,2})", "gm", "abbc\nx1\n", 3)
	cf("rx26", "(?=a){1,2}^{1,2}?\[a-c]*?(?:(^+? {2,}^??)*?\[^\\d]*|\\s+\\1{1,2}?\\B)", "", "bcc\n. b", 3)
	cf("rx27", "A{1,2}?\\L{2,}\\1", "g", "ca", 3)
	cf("rx28", ".+", "i", "xccébxaA", 3)
	cf("rx29", "\\Z\[a-c]{2,}", "gi", "1bc", 3)
	cf("rx30", "(?!ab*?)?\\1", "gm", "babbca\nbé", 3)
	cr("rx31", "(?!b??é+){2}bc{2,}\\Z{0,2}\\n+?", "", "abxc.", "\[$0]", 1, 0)
	cr("rx32", "\[^ab ]+?\\A+?a*", "g", " bab", "", 1, 0)
	cf("rx33", "\[a-c]*\\Z?( \\A{2,})*\\1", "gm", "cx bc.\n", 3)
	cf("rx34", "\\W{1,2}x", "g", ".Aa", 3)
	cs("rx35", "bc+?", "", "ccbcbb", 1, 0, 0)
	cf("rx36", "\\Z\[ab]{0,2}", "m", ".ab", 3)
	cf("rx37", "\\L{0,2}", "m", " xabccbcbcéé", 3)
	cs("rx38", "é{0,2}\\w*b{,2}\\n?", "gi", "1 bbbc.a\n", 1, 0, 0)
	cs("rx39", "\\L{0,2}\\L*?", "m", "1", 1, 0, 1)
	cs("rx40", "\\l*", "g", "aabebab\nb", 1, 0, 1)
	cr("rx41", "^{1,2}? {1,2}?(?:\\2+?(?!\[^\\d]\\sa){1,2}c{1,2})bc{2}", "gm", "ac11 cabc", "$1-$2", 1, 0)
	cf("rx42", "é{1,2}\[^ab ]{1,2}(\[^ab ]{0,2}\\d)+?", "", "é.bcx", 3)
	cf("rx43", "1", "g", "ébé", 3)
	cf("rx44", "\\S$(?:\\2\[^\\d]{2,}\\L*?(A?){,2}){1,2}", "gi", "", 3)
	cf("rx45", "(?:(?<!\\l|\\n{1,2}.?\\L??ab{1,2}?){1,2}?|ab{2}){2,}\[0-9]{1,2}?\\2{1,2}?bc{1,2}?|\[^\\d]??\\Z+?", "g", "aabaA", 3)
	cf("rx46", "bc?\\B*ab", "g", "", 3)
	cf("rx47", "a{2}", "m", "", 3)
	cr("rx48", ".*", "g", "ab1 abc.", "$`|$'", 1, 0)
	cr("rx49", "\\A{2,}Aé*?", "m", "bc  ", "$1-$2", 1, 0)
/proc/part1()
	cf("rx50", "\\.{1,2}(?<=\\D*(?:\[0-9]{1,2}?\\s??\[\\w ]{2,}(?:\\s*?)+?)(?!( {2,})(b1?\\2+?|\[a-c]{,2}\\b{2,}\\l\[ab]*?| {2})*|\\W*?c??))*?", "", "", 3)
	cr("rx51", "(?<!\[^ab ]{2,}c+?){1,2}", "gm", "\nbc\nb\n A1c", "X", 1, 0)
	cf("rx52", "(?<!\\1??\\B{1,2}${1,2}1)??\\2*|\\W*\\D\[^ab ]*?", "g", "cxAxb", 3)
	cr("rx53", "\\w*.+c", "", ".1e1e", "\[$0]", 1, 0)
	cf("rx54", "\\l{0,2}(?:(?<!\\Z*? *?a?|\[^a]{1,2})+?(\[0-9]{2,}){1,2}?|\\L{2,}.+?|((?:$\[ab]){2}|b?\\b{1,2}?\\2){1,2}^*){2}\\.{2}", "m", "A", 3)
	cs("rx55", "\\b", "g", "1xx", 1, 0, 1)
	cf("rx56", "x+ \[ab]+?\\n??", "gi", "1c", 3)
	cr("rx57", "\\L{0,2}\\W{1,2}?\[a-c]\[a-c]", "", "eAabA.1ec", "$1-$2", 1, 0)
	cf("rx58", "(?!(?!(?<=bc*?\\1??bc{1,2}|bc){2}\\l{1,2}?\[^a]|A\\S+)+\[^\\d]??ab{,2}\\2??|\[0-9]??\[ab]??\\W){2}(?=bc{,2}bc{1,2}|(?=\\l{1,2}?c?){1,2}?){1,2}\\l+?b", "", " A1A1.b\n", 3)
	cf("rx59", "é{,2}\\w+ab{1,2}?\\b*", "", "   Abccb.b", 3)
	cf("rx60", "(?:\\Zbc??\\.{0,2})+((\\b{1,2}?){2}\\b{,2}\\Z?(?!\[a-c] {2}|é?x*?\\A+|^*?\[^a]\\b{0,2})?|(?:\\W)+\\W{0,2}\\1+?\[ab]?|\\D*\\s{,2}\[^\\d]*){2,}(?:b{1,2}\[^a]*?\\n|\\W?\\S+?^b{,2})*?a??|\\L\\w\\Z{2}", "", ".abé.bcAbc", 3)
	cf("rx61", "^{0,2}$?\\W*?\[a-c]{0,2}", "m", "abbacéaa", 3)
	cr("rx62", "\[a-c]{1,2}\\B\\S{1,2}", "g", " ", "X", 1, 0)
	cr("rx63", "b{1,2}(?:b{1,2}?|ab1\\S{0,2}){2,}\[^\\d]{0,2}\\b{,2}|$", "", "b b.bc", "X", 1, 0)
	cf("rx64", "\[a-c] {2,}\\Zb+?", "i", " x1AAéa", 3)
	cf("rx65", "bc{,2}\\l{2}", "gi", "bc.\nbcéab", 3)
	cr("rx66", ".*\\s{1,2}", "gm", "excb", "", 1, 0)
	cf("rx67", "bc{1,2}?\\b{1,2}(.{,2}\[\\w ]|bc\[^\\d]{2}c?|\\s\\s??\\L+)*\[ab]", "gi", "\nxabcxab bab", 3)
	cf("rx68", "x{1,2}?", "gm", "c", 3)
	cf("rx69", "ab{2,}", "g", "cc  a1bA", 3)
	cr("rx70", "\\W{0,2}(?<=\[^ab ]??)*", "i", "", "$1-$2", 1, 0)
	cf("rx71", "b*\\nab?\\w*?", "m", "c", 3)
	cf("rx72", "é\\W{2,}(?:\\w?1{2,}\\w{2}\\W+?)\\w{1,2}", "gm", "x", 3)
	cf("rx73", "\\A", "gi", "é\n", 3)
	cr("rx74", "\\A\\d*?", "i", "x", "\[$0]", 1, 0)
	cf("rx75", "(?<!^??|^{2}\\D{1,2})*?", "", "bc. ", 3)
	cf("rx76", "\\b??1+?\[^a]*", "gm", "bx", 3)
	cf("rx77", "(?!\[ab]+|\\Z)??x{,2}", "", " ", 3)
	cf("rx78", "\\2{,2}(\\s?(?:x??^+?|bc){2}\\.\\s?|\\Sbc\\2*?)+a*?(\\d+?a+?){0,2}", "m", "éAxbcAab\n", 3)
	cf("rx79", "\[^\\d]\\W*?", "", ".abAéb.", 3)
	cr("rx80", "\\1+?\[ab]?\\A??b+?|\\1+\[^a]\[ab]{1,2}?", "", "", "$1-$2", 1, 0)
	cs("rx81", "(?<!c{2,}|\\w{0,2}.*){1,2}?${2,}\[a-c]{,2}", "i", "\nab \nab", 1, 0, 0)
	cr("rx82", "(?=(?<!\[^a]{,2}\\d{2}\[\\w ]{2}(bc*?\\A\[^ab ]b)+)+\\Z{,2}1\\d|c+?\\.+){2}(?<!\[^a]{1,2} \\L{0,2}|\[^a])+A+|\[^a]+?\[^\\d]{,2}", "", "", "$1-$2", 1, 0)
	cf("rx83", "ab+?bé+\\D+", "i", "x1.A\né\n", 3)
	cf("rx84", "\[^\\d]*?.+?\\A+", "gm", "xAacAb cb", 3)
	cf("rx85", "(?= +?(?=bc\\b{0,2})bc{1,2}ab{2,}|^{0,2}|\\b+\\W\\1?){1,2}?\[^a]{1,2}", "gi", " x", 3)
	cs("rx86", "ab{1,2}?c|\\W?", "i", "eabx\nab1A", 1, 0, 0)
	cf("rx87", "\\2{1,2}?", "", "", 3)
	cf("rx88", "A{0,2}\[0-9]+?", "gm", "é\nb.", 3)
	cf("rx89", "(?<=(?!\\A)bc{2}\\1{2}){0,2} {,2}", "gi", "\n", 3)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
