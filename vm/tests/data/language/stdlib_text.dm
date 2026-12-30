var/gs = "a b&c"
var/gd = "a+b%26c"
var/gh = "<a href='x'>&"
var/g = "éàÿßşΩΣж"
var/gu = "ÉÀŸŞΩΣЖ"
/world/New()
	..()
	world.log << "U [uppertext(g)] L [lowertext(gu)] [length(g)] [length_char(g)] [copytext_char(g, 2, 4)]"
	world.log << "R [text2num("ff", 16)] [text2num("-1010", 2)] [text2num("zz", 36)] [text2num("12abc")] [num2text(255, 8, 16)]"
	world.log << "T [time2text(8640000, "YYYY-MM-DD hh:mm:ss", 0)] [time2text(8640000, "Month DD DDD", 0)] [trimtext("  hi  ")]|"
	world.log << "C [ckey("Hello World!")] [ckeyEx("Hello World!")] [html_encode(gh)] [url_encode(gs)] [url_decode(gd)]"
	var/list/p = params2list("a=1;b=2&a=3&c")
	world.log << "P [p.len] [list2params(p)] [json_encode(p)]"
	var/js = "{\"a\":\[1,2,{\"b\":null}],\"c\":true}"
	var/list/jd = json_decode(js)
	world.log << "J [json_encode(jd)] [sha1("abc")] [md5("")]"
	world.log << "F [findtext_char(g, "à")] [findlasttext("abcabc", "b")] [splicetext("hello", 2, 4, "XY")] [sorttext("a","b")] [sorttext("b","a")]"
	var/turf/T = locate(1,1,1)
	world.log << "turn [turn(NORTH, 90)] [turn(EAST, -45)] [rgb(1,2,3,4)] [rgb(255,0,0)]"
	del(src)
