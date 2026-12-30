var/gs = "a"
/world/New()
	var/image/I = image(null)
	I.overlays.len = 0
	world.log << "len [I.overlays.len]"
	I.overlays += gs
	I.overlays += "b[gs]"
	world.log << "len [I.overlays.len]"
	I.overlays.len = 0
	world.log << "len [I.overlays.len]"
	I.underlays += gs
	world.log << "under [I.underlays.len]"
	var/mutable_appearance/M = new()
	M.overlays += gs
	world.log << "ma [M.overlays.len]"
	var/image/J = image(null)
	world.log << "j [J.overlays.len] [J.vis_contents.len]"
	del(src)
