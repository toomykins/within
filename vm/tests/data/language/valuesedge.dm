/proc/r(label, v)
	world.log << "[label]: [isnull(v) ? "null" : islist(v) ? "list[length(v)]" : "[v]"]"

/world/New()
	var/list/a = list("a" = 1, "b" = 3, "c" = 5)
	var/nothing = null
	var/str = "abc"
	var/num = 4
	var/list/c1 = a.Copy()
	r("cut-null-bound", values_cut_under(c1, nothing))
	r("c1-after", c1)
	var/list/c2 = a.Copy()
	r("cut-str-bound", values_cut_under(c2, str))
	r("c2-after", c2)
	r("cut-null-list", values_cut_under(nothing, num))
	r("cut-num-list", values_cut_over(num, num))
	r("cut-over-null-bound", values_cut_over(a.Copy(), nothing))
	r("sum-null", values_sum(nothing))
	r("sum-num", values_sum(num))
	r("sum-str", values_sum(str))
	r("product-null", values_product(nothing))
	r("dot-null", values_dot(nothing, a))
	r("dot-num", values_dot(a, num))
	var/list/b3 = list("p" = 2, "q" = 4, "z" = 6)
	r("dot-equal-len", values_dot(a, b3))
	var/list/b2 = list("p" = 2, "q" = 4)
	r("dot-short-first", values_dot(b2, a))
	del(src)
