/obj/o

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/proc/a1(obj/o/o)
	var/f = filter(type = "blur", size = 2, name = "blur1")
	show("temp", f)
	world.log << "istext=[istext(f)] isnum=[isnum(f)] islist=[islist(f)] isnull=[isnull(f)] typeof=[ispath(f)]"
	world.log << "size=[f:size] name=[f:name] type=[f:type]"
/proc/a2(obj/o/o)
	o.filters += filter(type = "blur", size = 2, name = "blur1")
	world.log << "len=[length(o.filters)]"
	var/list/L = o.filters
	world.log << "islist=[islist(L)] [L.len]"
/proc/a3(obj/o/o, n)
	o.filters = null
	world.log << "len=[length(o.filters)]"
	o.filters += filter(type = "blur", size = 2, name = "blur1")
	var/f = o.filters[n]
	world.log << "got [f:size]"
	o.filters -= f
	world.log << "len-after=[length(o.filters)]"
/proc/a4(obj/o/o, n)
	o.filters = list(filter(type = "blur", size = 2, name = "blur1"), filter(type = "outline", size = 1, name = "x"))
	world.log << "len=[length(o.filters)]"
	var/list/l = list("type" = "blur", "size" = 4, "name" = "viaargs")
	o.filters += filter(arglist(l))
	world.log << "len=[length(o.filters)] n=[o.filters[3]:name]"
	o.filters.Cut()
	world.log << "len-cut=[length(o.filters)]"
/proc/a5(obj/o/o, n)
	o.filters = null
	var/f = filter(type = "blur", size = 2, name = "blur1")
	o.filters += f
	o.filters[n]:size = 11
	world.log << "size-after-write2=[o.filters[n]:size]"
/proc/a6(obj/o/o, n)
	o.filters = null
	var/f = filter(type = "blur", size = 2, name = "blur1")
	o.filters += f
	o.filters += f
	world.log << "len-dup=[length(o.filters)]"
	world.log << "find=[o.filters.Find(f)]"
/proc/a7(obj/o/o, n)
	var/f = filter(type = "nosuchfilter", size = 2)
	world.log << "bad type ok"
/proc/a8(obj/o/o, n)
	var/f = filter(size = 2)
	world.log << "no type ok"

/world/New()
	var/obj/o/o = new
	a1(o)
	a2(o)
	a3(o, "blur1")
	a4(o, "blur1")
	a5(o, "blur1")
	a6(o, "blur1")
	a7(o, "blur1")
	a8(o, "blur1")
	del(src)
