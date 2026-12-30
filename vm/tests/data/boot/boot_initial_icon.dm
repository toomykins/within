/obj/o
	icon = 'boot_res_b.dmi'
	icon_state = "st"
	color = "#abcdef"
/obj/o/sub
	icon_state = "st2"
/world/New()
	var/t = /obj/o/sub
	var/atom/item = t
	var/ic = initial(item.icon)
	world.log << "path: [isnull(ic)] [ic] [initial(item.icon_state)] [initial(item.color)]"
	var/obj/o/sub/S = new()
	world.log << "inst: [isnull(S.icon)] [S.icon] [S.icon_state] [initial(S.icon)] [S.color]"
	var/obj/o/O = new()
	world.log << "base: [O.icon] [O.icon_state]"
	del(src)
