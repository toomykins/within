// Operands of every kind where the run loop takes several instructions in one step: from the stack, from a local or an
// argument, and constant; with the branch behind a comparison; with errors, sleeps and Del() in the middle.
// A line of a table is the checksum of its cells; -DFULL prints them.
/proc/say(t)
	world.log << t
/proc/id(x)
	return x

/datum/n
	var/name
	var/num = 5
	var/silent
	var/datum/n/kid
	var/list/things = list(1, 2)
/datum/n/New(n, k)
	name = n
	kid = k
/datum/n/Del()
	if(!silent) say("  Del [name]")
	..()
/datum/n/proc/who(a, b)
	return "n([a],[b])"
/datum/n/proc/chain(a, b)
	a = "[a]+"
	return "n:[a][b][args.len]"
/datum/n/sub
	num = 7
	var/extra = 1
/datum/n/sub/who(a)
	return "sub([a],[args.len])"
/datum/n/sub/chain(a, b)
	a = "changed"
	return "sub:" + ..()
/datum/n/sub/two/chain(a, b)
	return "two:" + ..(b, a, 3)
/datum/n/text
	num = "seven"
/datum/other
	var/kid = "text"
	var/name = "other"
	var/num
	var/pad
/datum/other/proc/who(a, b, c)
	set waitfor = 0
	sleep(1)
	return "never seen"

/datum/op
	var/v = 3
/datum/op/proc/operator+(x)
	return "plus [x]"
/datum/op/proc/operator-(x)
	return "minus [x]"
/datum/op/proc/operator*(x)
	return "times [x]"
/datum/op/proc/operator/(x)
	sleep(0)
	return "over [x]"
/datum/op/proc/operator%(x)
	return "mod [x]"
/datum/op/proc/operator&(x)
	return "and [x]"
/datum/op/proc/operator<(x)
	sleep(0)
	return x == 5
/datum/op/proc/operator>(x)
	return "yes"
/datum/op/proc/operator<=(x)
	return null
/datum/op/proc/operator>=(x)
	return x
/datum/op/proc/operator+=(x)
	v += x
/datum/op/proc/operator++()
	v = "[v]++"
/datum/op/proc/operator[](i)
	return "at [i]"

/proc/show(x)
	if(isnull(x)) return "null"
	if(istext(x)) return "'[x]'"
	if(islist(x))
		var/t = "("
		for(var/e in x) t += "[isnum(e) ? "[e]" : isnull(e) ? "null" : istext(e) ? "'[e]'" : "thing"] "
		return t + ")"
	return "[x]"

// One operation in its five shapes, then the same with a branch behind it.
#define TRY(X) try { r += show(X) } catch(e) { r += "{[e.name]}" }
#define IFS(X) try { if(X) { r += "T" } else { r += "F" } } catch(e) { r += "{[e.name]}" }
#define AR(NAME, OP) /proc/NAME(a, b) { \
	var/r = ""; var/x = a; var/y = b; var/exception/e; \
	TRY(x OP y); r += " "; TRY(x OP 5); r += " "; TRY(id(x) OP 5); r += " "; TRY(id(x) OP y); r += " "; \
	TRY(id(x) OP id(y)); r += " "; TRY(a OP -1); r += " "; TRY(5 OP b); r += " "; TRY(a OP "abc"); return r }
#define CM(NAME, OP) /proc/NAME(a, b) { \
	var/r = ""; var/x = a; var/y = b; var/exception/e; \
	IFS(x OP y); IFS(x OP 5); IFS(id(x) OP 5); IFS(id(x) OP y); IFS(id(x) OP id(y)); IFS(a OP -1); IFS(5 OP b); \
	IFS(a OP "abc"); IFS(!(x OP y)); IFS((x OP y) && b); IFS((id(x) OP y) || a); TRY(x OP y); TRY(id(x) OP 5); \
	IFS(a OP null); return r }
AR(p_add, +)
AR(p_sub, -)
AR(p_mul, *)
AR(p_div, /)
AR(p_mod, %)
AR(p_and, &)
CM(p_lt, <)
CM(p_gt, >)
CM(p_le, <=)
CM(p_ge, >=)
CM(p_eq, ==)
CM(p_ne, !=)
/proc/p_truth(a, b)
	var/exception/e
	var/r = ""
	var/x = a
	var/y = b
	IFS(x)
	IFS(!x)
	IFS(id(x))
	IFS(!id(x))
	IFS(isnull(x))
	IFS(!isnull(id(x)))
	IFS(x && y)
	IFS(x || y)
	IFS(id(x) && !y)
	TRY(x && y)
	TRY(x || y)
	TRY(id(x) || id(y))
	TRY(!x)
	TRY(isnull(x))
	IFS(istype(x, /datum/n))
	IFS(istype(id(x), /datum/op))
	IFS(istype(x, /list))
	IFS(istype(x, y))
	TRY(istype(x, /datum))
	return r
#define CO(OP) x = a; try { x OP y; r += show(x) } catch(e) { r += "{[e.name]}" }; r += " "; \
	x = a; try { x OP 5; r += show(x) } catch(e) { r += "{[e.name]}" }; r += " "; \
	n.num = a; try { n.num OP y; r += show(n.num) } catch(e) { r += "{[e.name]}" }; r += " "; \
	n.num = a; try { n.num OP id(b); r += show(n.num) } catch(e) { r += "{[e.name]}" }; r += " ";
#define IN(OP) x = a; try { x OP; r += show(x) } catch(e) { r += "{[e.name]}" }; r += " "; \
	n.num = a; try { n.num OP; r += show(n.num) } catch(e) { r += "{[e.name]}" }; r += " ";
/proc/p_assign(a, b)
	var/exception/e
	if(islist(a) || istype(a, /datum)) return "-"  // they change in place
	var/r = ""
	var/x
	var/y = b
	var/datum/n/quiet/n = new
	CO(+=)
	CO(-=)
	CO(*=)
	CO(/=)
	IN(++)
	IN(--)
	return r
/datum/n/quiet
	silent = 1

/proc/p_index(a, b)
	var/exception/e
	var/r = ""
	var/list/l = a
	var/i = b
	TRY(l[i])
	r += " "
	TRY(id(l)[id(i)])
	r += " "
	TRY(l[1])
	return r

/proc/arguments(a, b)
	args[1] = 9
	. = "[a]"
	a += 1
	. += " [args[1]] [a]"
	a++
	args[2] = a
	if(b > 10) . += " b [b]"
	b = null
	. += " [isnull(args[2])]"
	if(a < 20) . += " [a - b]"

/proc/loops()
	var/r = ""
	for(var/i = 1; i <= 10; i++)
		if(i == 3) i = "3"
		if(i == 5) i = null
		r += "[i],"
		if(length(r) > 40) break
	say("changed counter [r]")
	r = ""
	for(var/i in 1 to 6)
		if(i % 2) continue
		if(i == 4) i = 40
		r += "[i],"
	say("range [r]")
	r = ""
	var/list/l = list(1, null, "a", 0, new /datum/n("in list"), 2, 3)
	for(var/x in l)
		if(x == "a") l -= 0
		if(istype(x, /datum/n)) del(x)
		r += "[isnull(x) ? "null" : x],"
	say("list [r]")
	r = ""
	l = list(1, new /datum/n("t1"), null, new /datum/n/sub("t2"), "x")
	for(var/datum/n/x in l)
		r += "[x.num],"
	say("typed [r]")
	var/n = 0
	while(n < 3)
		n += 1
		sleep(1)
		if(n >= 2) spawn(0) say(" spawned at [n]")
	do
		n -= 0.5
	while(n > 0)
	say("while [n]")
	var/big = 16777214
	n = 0
	while(big < 16777220 && n < 10)
		big++
		n++
	say("big [n] [big == 16777216]")

/proc/released()
	say("compare a new one")
	if(new /datum/n("eq") == 5) say("no")
	say("not")
	if(!new /datum/n("not")) say("no")
	say("isnull")
	if(isnull(new /datum/n("isnull"))) say("no")
	say("istype")
	if(istype(new /datum/n("istype"), /datum/n)) say("yes")
	say("two")
	if(new /datum/n("left") != new /datum/n("right")) say("differ")
	say("and")
	if(new /datum/n("and") && 1) say("yes")
	say("index")
	var/x = list(new /datum/n("first"), 4)[2]
	say("[x]")
	x = new /datum/n("overwritten")
	say("number over it")
	x = 5
	x = new /datum/n("kept by an operand")
	var/datum/n/y = x  // a second reference
	say("[refcount(y)]")
	x = 1
	y = null
	say("then arithmetic")
	if(x + 1 > 1) say("sum")
	x = x + 1
	say("end [x]")

/datum/n/changer
	var/list/box
/datum/n/changer/Del()
	box[1] = "gone"
	src.num = 11
	num += 2
	say("  Del changer [num]")
	..()
/proc/reentrant()
	var/list/box = list(1)
	var/datum/n/changer/c = new("c")
	c.box = box
	c = null
	if(box[1] == "gone") say("the box changed")
	c = new("d")
	c.box = box
	box[1] = c
	c = null
	var/v = 3
	box[1] = v
	say(show(box))

var/datum/n/held
/proc/fields()
	var/exception/e
	var/list/l = list(new /datum/n("a", new /datum/n/sub("a's kid")), new /datum/n/sub("b", 3), new /datum/other, new /datum/n/text("c"), null, 7, "text", list(1), /datum/n, new /datum/op)
	for(var/round in 1 to 2)
		for(var/datum/n/x in list(l[1], l[2], l[4]))
			say("[x.num] [show(x.name)]")
			x.things += 3
			say(show(x.things))
			x.num = "[x.num]!"
			x.num = null
			x.num++
			x.num += x.num
	for(var/i in 1 to l.len)
		var/datum/n/x = l[i]
		var/r = "[i] "
		TRY(x.num)
		TRY(x.name)
		TRY(x.kid.name)
		try
			x.num = i
			r += " set"
			x.num -= 0.5
			r += " [x.num]"
			x.num++
			r += " [x.num]"
		catch(e)
			r += "{[e.name]}"
		TRY(x.who(i, "w"))
		TRY(x.who())
		TRY(x.who(1, 2, 3))
		TRY(x.chain("p", "q"))
		TRY(x.chain("p"))
		TRY(x.who(b = "named"))
		held = x
		TRY(held.name)
		TRY(held.kid.name)
		held = null
		say(r)
	var/datum/n/sub/two/t = new("two")
	say(t.chain("p", "q"))
	say(t.who(arglist(list(1, 2, 3))))
	del(t)
	say("[isnull(t)]")
	var/r = ""
	TRY(t.num)
	TRY(t.who())
	say(r)

/proc/deep(n)
	if(n <= 0) return 0
	return 1 + deep(n - 1)
/proc/sleeper(n)
	sleep(n)
	return n
/proc/dot(a)
	. = a
	if(a > 1) return
	. += 1
/proc/faulty(datum/n/x, y)
	. = "dot"
	var/z = y
	if(z < x.num)
		z = 2
	return "whole"
/proc/line(x)
	. = "before"
	var/y = 4
	y = y * 2; y = y - x
	return "after"
/proc/uncaught()
	say(faulty(null, 4))
	say(faulty(new /datum/n("holds a text"), "text"))
	say(line(list(1)))
	say(line("text"))
	say("[line(3)]")
	var/a = 5
	var/b
	a = a / b
	say("not reached")

/world/New()
	..()
	uncaught()  // first: after thousands of errors stock prints none
	var/inf = 1e38 * id(1e38)
	var/list/values = list(null, 0, -0.0, 1, -1, 5, 2.5, -7.75, 16777217, 4294967296, 1e38, inf, -inf, inf - inf, "", "abc", "5", \
		list(), list(1, "abc"), new /datum/n/quiet("q"), new /datum/op, /datum/n, /datum/op)
	var/list/names = list("null", "0", "-0", "1", "-1", "5", "2.5", "-7.75", "2^24+1", "2^32", "1e38", "inf", "-inf", "nan", "''", "'abc'", "'5'", \
		"()", "(1)", "n", "op", "/n", "/op")
	for(var/p in list(/proc/p_add, /proc/p_sub, /proc/p_mul, /proc/p_div, /proc/p_mod, /proc/p_and, /proc/p_lt, /proc/p_gt, /proc/p_le, /proc/p_ge, \
		/proc/p_eq, /proc/p_ne, /proc/p_truth, /proc/p_assign, /proc/p_index))
		for(var/i in 1 to values.len)
			if(p == /proc/p_mod && names[i] == "nan") continue  // stock crashes on its remainder by -1
			var/row = ""
			for(var/j in 1 to values.len)
				var/cell = call(p)(values[i], values[j])
#ifdef FULL
				say("[p] [names[i]] [names[j]]: [cell]")
#endif
				row += "[cell]\n"
			say("[p] [names[i]] [md5(row)]")
	values = null
	say(arguments(1, 2))
	say(arguments(1))
	loops()
	released()
	reentrant()
	fields()
	say("[deep(100)] [sleeper(1) + sleeper(2)] [dot(1)] [dot(5)]")
	say("done")
	del(world)
