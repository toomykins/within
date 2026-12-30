// What is inside a deleted object is in no place while its Del() runs, and after it when Del() keeps it.
/obj/box
/obj/item/Del()
	if(usr) world.log << "usr [usr]"
	world.log << "item Del, loc [isnull(loc) ? "null" : loc]"
/obj/good/Del()
	world.log << "good Del, loc [isnull(loc) ? "null" : loc]"
	..()
/obj/bad/Del()
	world.log << "bad Del"
	var/obj/x
	x.y = 1
	..()
/world/New()
	..()
	var/obj/box/B = new
	var/obj/item/I = new(B)
	var/obj/good/G = new(B)
	var/obj/bad/F = new(B)
	del(B)
	world.log << "B [isnull(B)] I [isnull(I)] G [isnull(G)] F [isnull(F)]"
	world.log << "I.loc [isnull(I) ? "gone" : isnull(I.loc) ? "null" : I.loc]"
	world.log << "F.loc [isnull(F) ? "gone" : isnull(F.loc) ? "null" : F.loc]"
	var/list/L = list()
	for(var/i in 1 to 20)
		L += new /obj/box
	world.log << "I.loc [isnull(I) ? "gone" : isnull(I.loc) ? "null" : I.loc]"
	if(I) I.loc = null
	del(I)
	world.log << "I [isnull(I)]"
	F = null
	world.log << "done"
	shutdown()
