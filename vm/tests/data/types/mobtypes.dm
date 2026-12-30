// new of every /mob subtype, declared out of alphabetical/post-order, with world.mob set to one of them.
world
	maxx = 3
	maxy = 3
	mob = /mob/lobby

turf/floor

mob
	var/kind

mob/lobby
	kind = "lobby"
mob/lobby/verb/join()
	set src = usr
mob/round
	kind = "round"
mob/p
	kind = "p"
mob/other
	kind = "other"
mob/zed
	kind = "zed"
mob/zed/child
	kind = "child"
mob/alpha
	kind = "alpha"
mob/alpha/deep
	kind = "deep"
mob/mid
	kind = "mid"

var/g_t

/world/New()
	..()
	var/mob/m
	m = new /mob/lobby(); world.log << "lobby -> [m.type] [m.kind]"
	m = new /mob/round(); world.log << "round -> [m.type] [m.kind]"
	m = new /mob/other(); world.log << "other -> [m.type] [m.kind]"
	m = new /mob/p(); world.log << "p -> [m.type] [m.kind]"
	m = new /mob/zed(); world.log << "zed -> [m.type] [m.kind]"
	m = new /mob/zed/child(); world.log << "child -> [m.type] [m.kind]"
	m = new /mob/alpha(); world.log << "alpha -> [m.type] [m.kind]"
	m = new /mob/alpha/deep(); world.log << "deep -> [m.type] [m.kind]"
	m = new /mob/mid(); world.log << "mid -> [m.type] [m.kind]"
	m = new /mob(); world.log << "mob -> [m.type]"
	m = new /mob/other(locate(2,2,1)); world.log << "placed -> [m.type] [m.loc.x],[m.loc.y]"
	var/L = typesof(/mob)
	for(var/t in L) world.log << "typesof [t]"
	g_t = /mob/other
	m = new g_t(); world.log << "global var -> [m.type]"
	world.log << "istype [istype(m, /mob/other)] [istype(m, /mob/p)]"
	world.log << "world.mob [world.mob]"
	var/mob/w = new world.mob(); world.log << "world.mob new -> [w.type]"
	shutdown()
