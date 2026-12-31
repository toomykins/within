// Every binary and compound operator over pairs of values of every kind.
/datum/ops
	proc/operator+(x) return "plus [show(x)]"
	proc/operator-(x) return "minus [show(x)]"
	proc/operator*(x) return "times [show(x)]"
	proc/operator/(x) return "over [show(x)]"
	proc/operator%(x) return "mod [show(x)]"
	proc/operator**(x) return "pow [show(x)]"
	proc/operator<<(x) return "shl [show(x)]"
	proc/operator>>(x) return "shr [show(x)]"
	proc/operator&(x) return "and [show(x)]"
	proc/operator|(x) return "or [show(x)]"
	proc/operator^(x) return "xor [show(x)]"
	proc/operator+=(x)
		return src
	proc/operator<(x) return 1
	proc/operator>(x) return 0
/proc/show(v)
	if(isnull(v)) return "null"
	if(isnum(v)) return num2text(v, 12)
	if(istext(v)) return "'[v]'"
	if(istype(v, /list))
		var/list/l = v
		. = "list("
		for(var/x in l) . += "[show(x)] "
		return . + ")"
	if(istype(v, /matrix))
		var/matrix/m = v
		return "matrix([m.a] [m.b] [m.c] [m.d] [m.e] [m.f])"
	if(istype(v, /icon)) return "an icon"
	if(istype(v, /datum/ops)) return "ops"
	if(istype(v, /datum)) return "a datum"
	return "[v]"
/datum/holder
	var/v
	var/list/l = list(null)
/proc/b_add(a, b)
	return a + b
/proc/c_add(a, b)
	var/x = a
	x += b
	return x
/proc/f_add(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v += b
	return h.v
/proc/e_add(a, b)
	var/list/l = list(a)
	l[1] += b
	return l[1]
/proc/b_sub(a, b)
	return a - b
/proc/c_sub(a, b)
	var/x = a
	x -= b
	return x
/proc/f_sub(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v -= b
	return h.v
/proc/e_sub(a, b)
	var/list/l = list(a)
	l[1] -= b
	return l[1]
/proc/b_mul(a, b)
	return a * b
/proc/c_mul(a, b)
	var/x = a
	x *= b
	return x
/proc/f_mul(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v *= b
	return h.v
/proc/e_mul(a, b)
	var/list/l = list(a)
	l[1] *= b
	return l[1]
/proc/b_div(a, b)
	return a / b
/proc/c_div(a, b)
	var/x = a
	x /= b
	return x
/proc/f_div(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v /= b
	return h.v
/proc/e_div(a, b)
	var/list/l = list(a)
	l[1] /= b
	return l[1]
/proc/b_mod(a, b)
	return a % b
/proc/c_mod(a, b)
	var/x = a
	x %= b
	return x
/proc/f_mod(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v %= b
	return h.v
/proc/e_mod(a, b)
	var/list/l = list(a)
	l[1] %= b
	return l[1]
/proc/b_pow(a, b)
	return a ** b
/proc/b_shl(a, b)
	return a << b
/proc/c_shl(a, b)
	var/x = a
	x <<= b
	return x
/proc/f_shl(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v <<= b
	return h.v
/proc/e_shl(a, b)
	var/list/l = list(a)
	l[1] <<= b
	return l[1]
/proc/b_shr(a, b)
	return a >> b
/proc/c_shr(a, b)
	var/x = a
	x >>= b
	return x
/proc/f_shr(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v >>= b
	return h.v
/proc/e_shr(a, b)
	var/list/l = list(a)
	l[1] >>= b
	return l[1]
/proc/b_and(a, b)
	return a & b
/proc/c_and(a, b)
	var/x = a
	x &= b
	return x
/proc/f_and(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v &= b
	return h.v
/proc/e_and(a, b)
	var/list/l = list(a)
	l[1] &= b
	return l[1]
/proc/b_or(a, b)
	return a | b
/proc/c_or(a, b)
	var/x = a
	x |= b
	return x
/proc/f_or(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v |= b
	return h.v
/proc/e_or(a, b)
	var/list/l = list(a)
	l[1] |= b
	return l[1]
/proc/b_xor(a, b)
	return a ^ b
/proc/c_xor(a, b)
	var/x = a
	x ^= b
	return x
/proc/f_xor(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v ^= b
	return h.v
/proc/e_xor(a, b)
	var/list/l = list(a)
	l[1] ^= b
	return l[1]
/proc/b_fmod(a, b)
	return a %% b
/proc/c_fmod(a, b)
	var/x = a
	x %%= b
	return x
/proc/f_fmod(a, b)
	var/datum/holder/h = new
	h.v = a
	h.v %%= b
	return h.v
/proc/e_fmod(a, b)
	var/list/l = list(a)
	l[1] %%= b
	return l[1]
/proc/b_lt(a, b)
	return a < b
/proc/c_lt(a, b)
	if(a < b) return "yes"
	return "no"
/proc/b_gt(a, b)
	return a > b
/proc/c_gt(a, b)
	if(a > b) return "yes"
	return "no"
/proc/b_le(a, b)
	return a <= b
/proc/c_le(a, b)
	if(a <= b) return "yes"
	return "no"
/proc/b_ge(a, b)
	return a >= b
/proc/c_ge(a, b)
	if(a >= b) return "yes"
	return "no"
/proc/b_eq(a, b)
	return a == b
/proc/c_eq(a, b)
	if(a == b) return "yes"
	return "no"
/proc/b_ne(a, b)
	return a != b
/proc/c_ne(a, b)
	if(a != b) return "yes"
	return "no"
/proc/try_op(p, a, b)
	try
		return show(call(p)(a, b))
	catch(var/exception/e)
		var/t = findtext(e.name, "<<= ") || findtext(e.name, ">>= ")  // stock names any text after it
		return "![t ? copytext(e.name, 1, t + 3) : e.name]"
var/list/ops = list("add", "sub", "mul", "div", "mod", "pow", "shl", "shr", "and", "or", "xor", "fmod")
var/list/rels = list("lt", "gt", "le", "ge", "eq", "ne")
/proc/line(na, nb, a, b)
	var/list/s = list()
	for(var/n in ops)
		var/list/r = list()
		for(var/form in list("b", "c", "f", "e"))
			var/x = islist(a) ? a:Copy() : istype(a, /icon) ? new /icon(a) : istype(a, /matrix) ? matrix(a) : istype(a, /vector) ? vector(a) : istype(a, /pixloc) ? pixloc(a) : a
			if(n == "div" && istype(a, /matrix) && !isnum(b)) continue
			if(form != "b" && isturf(a)) continue
			if(n != "pow" || form == "b") r |= try_op("/proc/[form]_[n]", x, b)
		s += "[n] [r.Join(" / ")]"
	for(var/n in rels)
		s += "[n] [try_op("/proc/b_[n]", a, b)] [try_op("/proc/c_[n]", a, b)]"
	world.log << "[na], [nb]: [s.Join("; ")]"
world
	maxx = 2
	maxy = 1
	maxz = 1
/world/New()
	..()
	var/zero = 0
	var/big = 1e38
	var/inf = big * 10
	var/list/nums = list(0, zero * -1, 0.1, 1, -1, -5, 7.9, -7.9, 24, 33, 16777217, 2147483648, -2147483648, 4294967295, 1e10, -1e10, 1e38, inf, -inf, inf - inf)
	for(var/i in 1 to nums.len)
		for(var/j in 1 to nums.len)
			if(nums[j] == -1 && !(abs(nums[i]) < 2147483648)) continue  // stock crashes on `%`
			line(show(nums[i]), show(nums[j]), nums[i], nums[j])
	var/list/odd = list("null" = null, "text" = "abc", "empty" = "", "list" = list(1, "a"), "matrix" = matrix(1, 2, 3, 4, 5, 6),\
		"datum" = new /datum/holder, "ops" = new /datum/ops, "vector" = vector(1, 2, 3), "pixloc" = pixloc(5, 6, 1), "type" = /datum/ops,\
		"turf" = locate(1, 1, 1), "number" = 6, "icon" = new /icon)
	var/list/plain = list("null", "text", "empty", "type", "turf", "number")
	line("null", "inf", null, inf)
	line("null", "nan", null, inf - inf)
	line("inf", "null", inf, null)
	for(var/x in odd)
		for(var/y in odd)
			if(x == "matrix" && y == "null") continue

			if((x in list("vector", "pixloc", "icon")) && y != x && !(y in plain)) continue
			if((y in list("vector", "pixloc", "icon")) && y != x && !(x in plain)) continue
			line(x, y, odd[x], odd[y])
		for(var/n in list(0, 1, -2.5))
			line(x, show(n), odd[x], n)
			line(show(n), x, n, odd[x])
	for(var/n in list(65535, 65536, 1000000)) line("33554431", show(n), 33554431, n)
	world.log << "end"
	shutdown()
