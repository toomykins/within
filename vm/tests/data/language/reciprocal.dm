/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/proc/f1(a)
	return a ** -1
/proc/f2(a)
	return log(a) ** -1
/proc/f3(a, b)
	return a ** b
/proc/f4(a)
	return a ** 0.5
/proc/f5(a)
	return a ** 2
/proc/f7(a)
	return a ** 3
/proc/f8(a)
	return a ** -2

/world/New()
	var/four = 4
	var/zero = 0
	var/str = "x"
	var/nul = null
	var/neg = -8
	show("recip4", f1(four))
	show("recip0", f1(zero))
	show("recip-str", f1(str))
	show("recip-null", f1(nul))
	show("recip-neg", f1(neg))
	show("log-recip", f2(four))
	show("pow", f3(four, -1))
	show("sqrt", f4(four))
	show("sq", f5(neg))
	show("cube", f7(neg))
	show("pow-2neg", f8(four))
	del(src)
