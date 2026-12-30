var/g = 0
var/gn
var/gs = "ov"
/obj/o
/world/New()
	var/obj/o/O = new()
	O.overlays += gs
	O.overlays += "b[gs]"
	world.log << "len [O.overlays.len]"
	O.overlays = g
	world.log << "after =0: [O.overlays.len]"
	O.overlays += gs
	world.log << "len [O.overlays.len]"
	O.overlays = gn
	world.log << "after =null: [O.overlays.len]"
	O.overlays = list(gs, "x[gs]", "y[gs]")
	world.log << "after =list: [O.overlays.len]"
	var/list/L = O.overlays
	O.overlays = gn
	world.log << "held copy [L.len] now [O.overlays.len]"
	O.overlays = gs
	world.log << "after =text: [O.overlays.len]"
	O.underlays = g
	O.underlays += gs
	world.log << "under [O.underlays.len]"
	var/image/I = image(null)
	I.overlays = g
	I.overlays += gs
	world.log << "image [I.overlays.len]"
	O.overlays = g + 5
	world.log << "after =5: [O.overlays.len]"
	O.overlays -= gs
	O.overlays = list()
	world.log << "empty [O.overlays.len]"
	O.step_size = 8
	world.log << "step_size [O.step_size] [O.bound_width] [O.step_x]"
	var/obj/o/P = new()
	world.log << "defaults [P.step_size] [P.bound_width] [P.bound_height] [P.bound_x]"
	var/mob/M = new()
	world.log << "mob [M.step_size] [M.bound_width]"
	del(src)
