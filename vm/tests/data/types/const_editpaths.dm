/obj/thing
	var/v = 1
	var/w = "x"
	New(a, b)
		world.log << "New v=[v] w=[w] a=[a] b=[b]"
/datum/holder
	var/a = /obj/thing{v = 5; w = "edited"}
	var/b = /obj/thing{v = 5; w = "edited"}
	var/obj/thing/c = /obj/thing{v = 6}
	var/m = /mob/m{name = "mm"; gender = "male"}
	var/q = /obj/thing{v = list(1,2)}
/datum/holder/sub
	a = /obj/thing{v = 7}
/mob/m
/world/New()
	..()
	var/datum/holder/h = new
	var/datum/holder/sub/s = new
	var/x = h.a
	world.log << "null [isnull(x)] truthy [x ? 1 : 0] text '[x]' len [length("[x]")] num [isnum(x)] txt [istext(x)] path [ispath(x)]"
	world.log << "eq [h.a == h.b] [h.a == h.c] [h.a == s.a] [h.a == /obj/thing] [h.a ~= h.b]"
	world.log << "type2text '[x]' ref [findtext(ref(x), "0x29") ? "0x29" : ref(x)] json [json_encode(list(x))]"
	var/obj/thing/t = new x(null, "bb")
	world.log << "[t.type] [t.v] [t.w]"
	x = h.c
	t = new x
	world.log << "[t.type] [t.v] [t.w] [initial(t.v)]"
	x = h.q
	t = new x
	world.log << "[t.type] [islist(t.v)] [length(t.v)]"
	x = s.a
	t = new x()
	world.log << "[t.type] [t.v] [t.w]"
	x = h.m
	var/mob/M = new x
	world.log << "[M.type] [M.name] [M.gender]"
	var/list/L = list()
	L[h.a] = 1
	L[h.b] = 2
	L[h.c] = 3
	world.log << "keys [L.len] [L[h.a]] find [L.Find(h.b)] in [(h.c in L)]"
	h.a = null
	world.log << "initial '[initial(h.a)]' [isnull(initial(h.a))] issaved [issaved(h.a)]"
	world.log << "istype [istype(t, h.b)] ispath [ispath(h.b, /obj)] [ispath(/obj/thing, h.b)] typesof [length(typesof(h.b))] text2path [isnull(text2path("[h.b]"))]"
	switch(h.b)
		if(/obj/thing) world.log << "sw thing"
		else world.log << "sw else"
	world.log << "locate [isnull(locate(h.b) in list(t))]"
	shutdown()
