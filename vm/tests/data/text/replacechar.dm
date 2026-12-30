/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/world/New()
	var/h = "Hello World hello"
	var/n = "hello"
	var/r = "HI"
	var/u = "héllo wörld é"
	var/ne = "é"
	var/re = "E"
	var/s2 = 3
	var/e2 = 12
	show("basic", replacetext_char(h, n, r))
	show("caseless", replacetext_char(h, "WORLD", r))
	show("range", replacetext_char(h, n, r, 2))
	show("range2", replacetext_char(h, n, r, s2, e2))
	show("unicode", replacetext_char(u, ne, re))
	show("unicode-range", replacetext_char(u, ne, re, 3))
	show("unicode-range2", replacetext_char(u, "o", "0", 4, 8))
	show("regular", replacetext(u, ne, re))
	show("null-needle", replacetext_char(h, null, r))
	show("num-args", replacetext_char(12345, 3, 9))
	show("empty-needle", replacetext_char(h, "", r))
	show("same", replacetext_char("aaa", "a", "bb"))
	show("ex", replacetextEx_char(h, "hello", r))
	show("ex-unicode", replacetextEx_char(u, ne, re, 3))
	del(src)
