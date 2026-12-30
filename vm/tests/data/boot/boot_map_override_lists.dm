// Map instances whose var overrides build lists (`goods = list("x")`) are applied like plain ones, and before New().
/turf/yard
/area/market
/obj/stall
	name = "empty stall"
	var/keeper
	var/list/goods = list("hay")

/obj/stall/New()
	..()
	var/list/shown = list()
	for(var/item in goods)
		var/price = istext(item) ? goods[item] : null
		shown += isnull(price) ? "[item]" : "[item] at [price]"
	world.log << "[x],[y]: [name], keeper [keeper || "none"], facing [dir], shift [pixel_y], sells [goods.len]: [jointext(shown, "; ")]"

/world/New()
	..()
	world.log << "open"
