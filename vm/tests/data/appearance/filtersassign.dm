/obj/o

/world/New()
	var/obj/o/o = new
	var/n = "blur1"
	o.filters = filter(type = "blur", size = 2, name = "blur1")
	world.log << "single len=[length(o.filters)] size=[o.filters[n]:size]"
	o.filters = list(filter(type = "blur", size = 3, name = "blur1"), filter(type = "outline", size = 1, name = "o2"))
	world.log << "list len=[length(o.filters)] size=[o.filters[n]:size]"
	o.filters = null
	world.log << "null len=[length(o.filters)]"
	o.filters += filter(type = "blur", size = 4, name = "blur1")
	world.log << "add len=[length(o.filters)] [o.filters[n]:size]"
	o.filters -= o.filters[n]
	world.log << "sub len=[length(o.filters)]"
	del(src)
