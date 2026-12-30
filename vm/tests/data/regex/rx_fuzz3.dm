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
	cf("rx0", "\\Z{1,2}?(x)+?", "gm", "x", 3)
	cf("rx1", "\[^ab ]+?|x{1,2}\\d{2}", "gi", "é c Ax", 3)
	cf("rx2", "(?:\[0-9]?x{2,}\[^a]??)(?<=1{2}(?<=(^{2,}\\b?\\w\[\\w ]*?|x{,2}|x{2}x{2}é)?x*)+a{1,2}|${1,2})\[ab]{2,}", "", "", 3)
	cf("rx3", "\\W\[a-c]{2}", "", "x\nbc A  A", 3)
	cf("rx4", "bc*?", "i", "A a", 3)
	cf("rx5", "\[ab]*?\[^ab ]*\\b", "i", "", 3)
	cs("rx6", "\\D{2}", "i", "\ne bcbc", 1, 0, 1)
	cr("rx7", ".+?\\L\\S+? +", "i", "A.\n\n a ca", "\[$0]", 1, 0)
	cf("rx8", "\\A*?", "", "bcab", 3)
	cr("rx9", "bc(?<=\[^ab ]*|\[^\\d]|\\d{,2}\\.{0,2}\\n{0,2}|${2,}){2,}bc\\L??", "i", "bec1cc", "\[$0]", 1, 0)
	cf("rx10", "\[^ab ]a??(1é??\\l\\b{,2}){,2}bc{0,2}|${2}\\S{2,}\\d*", "gi", "cx1 ab1bcabb", 3)
	cs("rx11", "${2}(\\d{1,2})+|.\\l{1,2}?", "gi", "abbcx", 1, 0, 1)
	cf("rx12", "\[^a]??\\b{,2}", "i", "\n1xA\nabax", 3)
	cr("rx13", "${0,2}b*A{1,2}\\.", "i", "bcAab", "", 1, 0)
	cs("rx14", "((?<!(\[ab]\\d)??\\l*\\S)*|.{0,2}(?<!\\1??\\B+ab)??\\W|a*?\[^a]1+){,2}\\A{2}", "gm", "ab bAab1xbc", 1, 0, 1)
	cs("rx15", "\[ab]+?", "gm", "xAbc1b 1bbc", 1, 0, 0)
	cf("rx16", "^(\[a-c].{2}\\S??(?<!(b\\W?^??){0,2}|\\n\[0-9]??)??){2,}\[ab]", "i", "1\nbc\n", 3)
	cr("rx17", "\[0-9](?:\\S{2}(?<!\[ab]+?\\n|(\\b??)*.+)\\l?){2}", "gm", "1cc aacbca", "\[$0]", 1, 0)
	cf("rx18", "(\\1{1,2}?${2,})^*?$?^{0,2}", "gi", " ", 3)
	cr("rx19", "\\1?(\\b{1,2}?\\.{0,2}|A{1,2}^)*é?|\\2\\d{1,2}?", "", "acab ab1aba", "X", 1, 0)
	cr("rx20", "\\S(?!\\b{1,2}(?:\\B$?\\s)+(?<= {1,2}\\d)+|\[\\w ]?xx{2,}(?:(?=c??|\\L+\\L\\d)??\[^\\d]{2,}(?!\\L.*\\S){2}|.|\\1{2,}\\.{1,2})*){,2}bc+\\1", "m", "xabbc", "$`|$'", 1, 0)
	cr("rx21", "\\D??(?:\\1{1,2}?\[\\w ]{1,2}\\D{2}|\\B?|\\.)a+\[a-c]{1,2}", "i", " bcA.\nx", "\[$0]", 1, 0)
	cs("rx22", "((c*?\\B{1,2}\\S\\w{0,2}){2,}\\d{0,2}(?=b\\S*^{2,}\\.{0,2}){2}\[0-9]){1,2}", "m", "c\nxb1eaebc", 1, 0, 0)
	cs("rx23", "\[^a]{1,2}bc{2,}", "gi", "A", 1, 0, 0)
	cf("rx24", "1+?\\B{1,2}(?!\\S{1,2}?1{1,2}c{2,}\\l+)??(\\W{2}bc*?|(\\1\\D+|\[0-9]?|\\b{1,2}){0,2}){2}", "gi", "ab", 3)
	cr("rx25", "(?:\\A|$\\d*bc{2,}\\A|\\D{,2}){1,2}?", "g", "\n bcxxabax\n", "\[$0]", 1, 0)
	cr("rx26", "\\s+\\L+\\A*", "m", "ebe", "\[$0]", 1, 0)
	cr("rx27", "(?=a+?|(?:\[\\w ](?:\\B?\\n*?|\\B)?A{2}(ab{,2}.{,2}\[^ab ]*|\[^ab ]{,2}\[0-9]{1,2}?A|a+)+)\[a-c]{0,2})?", "gi", "x\nx1\n .", "$`|$'", 1, 0)
	cr("rx28", "\\2?", "gm", "", "\[$0]", 1, 0)
	cr("rx29", " *\\Z{2,}\[a-c]{1,2}", "i", "a\n.ccA\nxc", "$1-$2", 1, 0)
	cf("rx30", "\\w+(?!(?<=\[\\w ]?|\\D(?=.{2}bc+\\B+?)\\l{2,}\\w*?)\[\\w ]{2,}|A{,2}\\D{1,2}?x{1,2}.{,2})?\\1{0,2}", "i", "1a1abA1é1", 3)
	cr("rx31", ".+?é{,2}", "i", "cab.\n \nx1", "\[$0]", 1, 0)
	cf("rx32", "\\L{1,2}?(?=(?!(?=\\S {,2}^{1,2}|\\2\\2{,2}bc{1,2}?|\\S??\\D+bc?)*)*?\\B*|\\w\\.+x?)\\b((?:(?<!\[\\w ]{,2}\\s{2}\[^ab ]??|\\1{,2})$)){,2}", "", "\nAéAé.A", 3)
	cf("rx33", "\\D{0,2}", "gm", "1A.axc\n é", 3)
	cf("rx34", "(\[a-c]{,2}(?<!.{1,2}?)\[^a]+\\D+|\[^ab ]?|A??){0,2}\[ab]A{1,2}?", "g", ".1 x", 3)
	cf("rx35", "\\2?\\b{2,}(?:\[^ab ]*?1\[a-c]^{,2})\\.*?", "gm", "b ", 3)
	cf("rx36", "\\s{1,2}?x*|\[0-9]?", "g", "\nxa1\n \nxc", 3)
	cf("rx37", "\\w*?(?=\[\\w ]?.+?\[0-9]A{,2})*?", "i", "bc\nA1", 3)
	cf("rx38", "b*(?=\\S{2,}${1,2}?\[ab]*?|\[a-c]+?(?:\\la(\\S?ab\\S{1,2}\\D{,2}|x{2,}\[^a]{1,2}?|1\[^ab ]+?\\n+.{2})+\\1*){2,})??(bc*\[ab]\\A+?\[\\w ]|a\\B{1,2}?){2,}(?!é*\[0-9]+?){1,2}?", "gm", "bc.bc\ncbc", 3)
	cr("rx39", "^{1,2}(?=${2,}){0,2}", "m", "a\n", "", 1, 0)
	cr("rx40", "\\B??| ??1??", "i", "A b.ac 1", "", 1, 0)
	cr("rx41", ".??\[ab]", "m", "abe ", "X", 1, 0)
	cf("rx42", "c+\\B*", "i", "bcxaAA", 3)
	cs("rx43", "$\[a-c]+", "g", "ab", 1, 0, 0)
	cs("rx44", "c*", "g", ".cbceab", 1, 0, 0)
	cs("rx45", "(?<!\\b+? *){0,2}a+\[ab]?(?!a{2}|ab{0,2} ??\\S*\\A{1,2}?|A{,2}\\W{2,})*?", "", "bcbAce", 1, 0, 0)
	cf("rx46", "${2}", "gi", "bcbcxx", 3)
	cs("rx47", "(?<=\[ab]*?)*\\W{2,}(?:(\\Z)a{0,2}|\[^ab ](?<!(?<!\\1+?1+?\\l*?${1,2}?)*?\\Z{0,2}(?=^+\\W+\[^ab ].*|\\.*\\b+c{,2})?)*\[^\\d]*?)", "m", ".bc1eab", 1, 0, 0)
	cf("rx48", "\\b{2}\[0-9]{0,2}", "m", ".c", 3)
	cr("rx49", "\\B{2,}(?!\\2*é\[^a]|\\l*?)?", "", "", "X", 1, 0)
/proc/part1()
	cs("rx50", "1{2}\\2{2,}", "m", "1acexx.a", 1, 0, 1)
	cf("rx51", "bc{,2}\[^a]bc", "i", "bc1bc", 3)
	cf("rx52", "\[\\w ]+(?!bc^{1,2}?){,2}\\b{1,2}?$", "g", "", 3)
	cr("rx53", "\[0-9]{0,2}\\.?(?<!\[\\w ]((?:\\Z*?)?)+)*", "m", "bcbc ", "$1-$2", 1, 0)
	cf("rx54", "\[0-9]{0,2}(?=\\.\\b|é{2,}\[0-9]{1,2}?)(?!\\.{2}\\2\[^ab ]??c| +?^*\\d{2}|(?<=.{1,2}?c\\wbc{2})|\\n{1,2}c*\\w)|\\b{2}x\\D*?", "i", "Aaéxbca", 3)
	cf("rx55", "b?b*", "gm", "xc1", 3)
	cr("rx56", "c+?", "g", "c", "", 1, 0)
	cf("rx57", "\\d*\\w\\d{2}", "gi", "bc", 3)
	cf("rx58", "\\A|\[^a]{0,2}\\s{1,2}", "i", "xbé1\nab\n", 3)
	cr("rx59", "\[^a]*?(\\d|\[ab]{,2}x*?\[a-c]+?){1,2}", "g", "1.baax.", "X", 1, 0)
	cf("rx60", "\\2{,2}", "g", "\nxxcbxA \n", 3)
	cs("rx61", "\\w", "", "Aebcbc11ebcc", 1, 0, 0)
	cf("rx62", "\\s*?ab{2,}", "g", "", 3)
	cf("rx63", "(?<=(?:\\d*\[ab]\\W{0,2}|\\D*^?)*c+?\\w|c+?\\D{2}b{,2}|\\d{0,2}\\B(\\.{1,2}${,2})*){2,}", "gi", "Ax", 3)
	cs("rx64", ".+(?!\[^a]??c(?!\\b*?^\[^a]*?\\w*?|(?<=\\L\\L\\S{0,2}\[ab]{,2})1|ab{0,2}\\S{1,2}){,2})*(?=\[^ab ] (\\1?\\W*?\[^\\d]{2,}|(?!\[0-9]?)\\L\\W{,2}\\Z{,2})??|A{2,}\\d{1,2}?){1,2}?", "", ".1AAbc1e", 1, 0, 0)
	cf("rx65", "(^*?a{2}(?=c{2}|\\d*(?:\\bbc{,2}|\\D{1,2}?)+?.{0,2}\\B?){2,})\[^ab ]", "gi", "b.1", 3)
	cf("rx66", "\[^\\d]{,2}A*?\\A+", "i", "bcé ab", 3)
	cs("rx67", "(?!\[ab]{1,2}?(1 |\\Ac??\\W{1,2}|(?=\\n{2}){0,2}(ab*?\\1?\\l{1,2}|\[\\w ]{2,}\\w+?\\L*\\W*)\[\\w ]{1,2}?)\\b??)(?:\\1{2,} +?(?<!\[\\w ]{0,2}){1,2}.*?){0,2}\[a-c]", "i", " AeAbcAabc", 1, 0, 1)
	cr("rx68", "\[0-9]\\1{0,2}\\S?|\\W+?\\2*1*", "m", ".A", "X", 1, 0)
	cs("rx69", "(?=\\n+?x??(?!\\n?\[^\\d]a{,2}\\n+?)*\\B?|\[^ab ]{2,})?|\[^a]+\[ab]??", "gi", "ab\nab.babe", 1, 0, 0)
	cr("rx70", "x*?", "m", "ab", "$1-$2", 1, 0)
	cr("rx71", "\\2\\1??\[\\w ]{0,2}", "g", "e", "$1-$2", 1, 0)
	cf("rx72", "(?!\\L{0,2}\\w|a??\\B+c*|bA+?){1,2}?", "", "", 3)
	cf("rx73", "b+\[^ab ]{1,2}?", "gi", "bc1AéAbc11x", 3)
	cs("rx74", "\[a-c]+?.+", "", "cbe1.e", 1, 0, 0)
	cf("rx75", "(\[^ab ]*?(?!\\D*\\L?(?=\\W+?){1,2}?)+)\[^a]*?\\B?", "i", "1bbcab", 3)
	cr("rx76", ".+?", "", ".bcbc\n\nAab", "$`|$'", 1, 0)
	cs("rx77", "b?", "m", "1\n\na", 1, 0, 0)
	cf("rx78", "c", "i", "", 3)
	cf("rx79", "\[0-9]{2}x??", "g", ".a", 3)
	cs("rx80", "(?:(?!\\B+?|c{,2}){2,}\\s{0,2}|\\l+?b(?<!(?<!\\W?)*\\d\\d{,2} {0,2})|\\2+\\b*?\[^\\d]{,2}){0,2}\\W{2,}", "i", "be.ab", 1, 0, 0)
	cf("rx81", "((?=\\2\\2*?|\\D+){1,2}?\\s*c){1,2}(?<=^{1,2})", "i", "xbc1\nabb\na", 3)
	cf("rx82", "\\b+?\\d", "gi", "éabbA", 3)
	cs("rx83", "\\W*?\\. {0,2}\\S", "", "A\na", 1, 0, 0)
	cf("rx84", "(b{1,2}?.{1,2}?\\l+?(?:\\A\\1*?(?<!\\s${,2}\[a-c]?.*?){1,2}?|\\S{2,}\\S{,2}c?|^??\\2*?))??\\A(?!\\Z{1,2})?\\b+", "i", "a.abé", 3)
	cf("rx85", "\\2+?A??", "m", "\n.1", 3)
	cr("rx86", "\\w\[^a]+.*?|\\2{2}\[^\\d]*\\L", "m", ".b.eb bc", "$`|$'", 1, 0)
	cs("rx87", "\\s*?b{0,2}b", "", " bcAab1 bc", 1, 0, 0)
	cr("rx88", "(?!(\\1{,2})*?bc??((?=A\\dbc.{,2}){0,2}){2,}\\L*|\[0-9]x??)??\\2{,2}(?<=\\s{1,2}?(?<=\\Dé{2}\\B {1,2}|\[^\\d]{1,2}){1,2}?\[0-9]{2}\\d{2,})+?\[^ab ]+?", "gm", "cabxaba.1xa", "$`|$'", 1, 0)
	cr("rx89", "(\\Z{1,2}\\D(x+|bc?\\w{2}){2}|\\s{,2})*?", "m", ".1cxxe\nb", "", 1, 0)
/world/New()
	say("start")
	part0()
	part1()
	say("end")
	del(world)
