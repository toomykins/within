// `kind::field` reads a default through a type path. A call on another local after it is a call on that local, not on
// the path, and a bare call is one on src.
/obj/brick
	icon_state = "red"
	var/weight = 7
/obj/brick/hollow
	weight = 4

/datum/mason
	var/laid = 0
	proc/lay(kind)
		var/obj/brick/plan = kind
		var/icon/picture = new('a1.dmi')
		var/list/pile = list()
		var/heavy = plan::weight
		picture.Scale(24, 16)
		world.log << "[kind]: weight [heavy], picture [picture.Width()]x[picture.Height()]"
		heavy += plan::weight
		pile.Add(heavy, plan::icon_state)
		world.log << "pile [pile.len]: [pile[1]] [pile[2]]"
		var/icon/plain = new /icon(plan::icon, plan::icon_state)
		plain.Scale(8, 8)
		world.log << "[plain.type] scaled"
		if(plan::weight > 5)
			count()
		world.log << "laid [laid]"
	proc/count()
		laid++

// where there is no src
/proc/sketch(kind)
	var/obj/brick/plan = kind
	var/icon/drawn = new /icon(plan::icon, plan::icon_state)
	world.log << "sketch [drawn.type]"
	drawn.Scale(16, 8)
	world.log << "sketch scaled"

/world/New()
	var/datum/mason/worker = new
	for(var/kind in list(/obj/brick, /obj/brick/hollow))
		worker.lay(kind)
		sketch(kind)
	del(src)
