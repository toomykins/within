/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/world/New()
	var/hn = 12345
	var/nn = 3
	var/rn = 9
	var/hs = "a3b"
	var/ns = "3"
	var/rs = "X"
	var/nul = null
	show("num-hay", replacetext(hn, nn, rn))
	show("num-hay-str-needle", replacetext(hn, ns, rs))
	show("str-hay-num-needle", replacetext(hs, nn, rs))
	show("str-hay-num-repl", replacetext(hs, ns, rn))
	show("null-repl", replacetext(hs, ns, nul))
	show("null-hay", replacetext(nul, ns, rs))
	show("ex-num-hay", replacetextEx(hn, nn, rn))
	show("ex-str-hay-num-needle", replacetextEx(hs, nn, rs))
	show("c-num-hay", replacetext_char(hn, nn, rn))
	show("c-str-hay-num-needle", replacetext_char(hs, nn, rs))
	show("c-str-hay-num-repl", replacetext_char(hs, ns, rn))
	show("c-null-repl", replacetext_char(hs, ns, nul))
	show("c-null-hay", replacetext_char(nul, ns, rs))
	show("exc-num-hay", replacetextEx_char(hn, nn, rn))
	del(src)
