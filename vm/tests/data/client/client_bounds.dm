


world
	maxx = 20
	maxy = 20
	maxz = 2
	view = 3
	turf = /turf/t
	mob = /mob/p

turf/t
	icon = 'a1.dmi'

/obj/box
	icon = 'a1.dmi'
	pixel_x = 5
	step_x = 3

/mob/other

var/global/probed = 0

/world/New()
	..()

/proc/cb(m)
	world.log << "CB [m]"

/proc/bounds_of(client/C)
	var/list/b = C.bounds
	var/bs = "null"
	if (istype(b))
		bs = jointext(b, ",")
	return "[C.bound_x] [C.bound_y] [C.bound_width] [C.bound_height] [bs]"

/mob/p
	Login()
		..()
		if (probed)
			return
		probed = 1
		var/client/C = client
		cb("eye is mob [C.eye == src] statobj is mob [C.statobj == src] virtual_eye is eye [C.virtual_eye == C.eye]")
		cb("defaults spm=[C.show_popup_menus] glide=[C.glide_size] persp=[C.perspective] rsc=[C.preload_rsc] auth=[C.authenticate] cf=[C.control_freak] dir=[C.dir] gender=[C.gender] map=[C.show_map] vp=[C.show_verb_panel] tl=[C.tick_lag] fps=[C.fps] el=[C.edge_limit] cp=[C.command_prompt] pss=[C.pixel_step_size]")
		loc = locate(4, 4, 1)
		cb("at 4,4 [bounds_of(C)]")
		var/list/views = list(5, "9x7", "8x6", 0, 1, "1x1", "2x2")
		for (var/v in views)
			C.view = v
			cb("view [v] [bounds_of(C)]")
		C.view = "9x7"
		loc = locate(1, 1, 1)
		cb("at 1,1 [bounds_of(C)]")
		loc = locate(20, 20, 1)
		cb("at 20,20 [bounds_of(C)]")
		loc = locate(10, 10, 2)
		cb("at 10,10,2 [bounds_of(C)]")
		var/px = 7
		var/py = -3
		C.pixel_x = px
		C.pixel_y = py
		cb("pixel [bounds_of(C)]")
		C.pixel_w = px
		C.pixel_z = 2
		cb("pixel_wz [bounds_of(C)]")
		var/z0 = 0
		C.pixel_x = z0
		C.pixel_y = z0
		C.pixel_w = z0
		C.pixel_z = z0
		C.view = 3
		loc = locate(10, 10, 1)
		step_x = 4
		pixel_x = 9
		cb("mob step [bounds_of(C)]")
		step_x = 0
		pixel_x = 0
		C.vars["bound_x"] = 5
		cb("after vars write [bounds_of(C)] vars=[C.vars["bound_x"] == C.bound_x]")
		C.eye = locate(8, 8, 1)
		cb("eye turf [bounds_of(C)] ve=[C.virtual_eye == C.eye]")
		var/obj/box/b = new(locate(6, 6, 1))
		C.eye = b
		cb("eye box [bounds_of(C)]")
		var/obj/box/inner = new(b)
		C.eye = inner
		cb("eye inner [bounds_of(C)] ve=[C.virtual_eye == inner]")
		var/obj/box/held = new(src)
		C.eye = held
		cb("eye held [bounds_of(C)]")
		var/obj/box/nowhere = new
		C.eye = nowhere
		cb("eye nowhere [bounds_of(C)] ve=[C.virtual_eye == nowhere]")
		C.eye = null
		cb("eye null [bounds_of(C)] ve=[isnull(C.virtual_eye)]")
		C.eye = src
		loc = null
		cb("mob nowhere [bounds_of(C)]")
		loc = locate(10, 10, 1)
		C.eye = locate(2, 2, 1)
		var/mob/other/o = new(locate(5, 5, 1))
		C.mob = o
		cb("mob other: eye kept [C.eye == locate(2, 2, 1)] statobj [C.statobj == o] [bounds_of(C)]")
		C.eye = null
		C.mob = src
		cb("mob back: eye null [isnull(C.eye)] statobj [C.statobj == src]")
		cb("DONE")
