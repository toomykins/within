// A map of nothing but turfs and areas: no object, no edited var.
/world/New()
	..()
	world.log << "[maxx]x[maxy]x[maxz]"
	for(var/turf/t in block(locate(1, 1, 1), locate(maxx, maxy, maxz))) world.log << "[t.x],[t.y] [t.type] [t.loc.type] [length(t.contents)]"
/turf/a
/area/b
