/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/world/New()
	var/list/L = list("a" = 1, "b" = list(1, 2, "x"), "c" = null, "d" = list())
	var/fl = 1
	show("plain", json_encode(L))
	show("pretty", json_encode(L, fl))
	show("pretty-const", json_encode(L, JSON_PRETTY_PRINT))
	show("flag0", json_encode(L, 0))
	show("scalar-pretty", json_encode("hi", fl))
	show("empty-pretty", json_encode(list(), fl))
	show("nested-pretty", json_encode(list(list("a" = list(1)), "z"), fl))
	var/f2 = 2
	show("flag2", json_encode(L, f2))
	var/f4 = 4
	show("flag4", json_encode(L, f4))
	var/f3 = 3
	show("flag3", json_encode(L, f3))
	del(src)
