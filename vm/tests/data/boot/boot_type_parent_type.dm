// parent_type read from a type path held in a variable, up to /datum.
/datum/tool
/datum/tool/saw
/datum/tool/saw/band
/obj/shelf
/obj/shelf/tall
/mob/clerk
	parent_type = /obj/shelf/tall

/proc/line_of(kind)
	var/steps = 0
	var/text = "[kind]"
	for(var/up = kind; up != /datum; steps++)
		up = up:parent_type
		text += " < [up]"
	return "[text] ([steps])"

/world/New()
	for(var/kind in list(/datum/tool/saw/band, /obj/shelf/tall, /mob/clerk, /turf, /datum))
		world.log << line_of(kind)
	var/datum/tool/saw/band/made = new
	var/datum/tool/typed = made.type
	world.log << "typed variable: [typed.parent_type] [typed.parent_type == /datum/tool/saw]"
	del(src)
