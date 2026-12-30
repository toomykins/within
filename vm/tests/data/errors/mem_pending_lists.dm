// Empty lists that a var starts with are made when first read, but take their ids at construction: the ids a
// read order other than the creation order sees, the ids that return when the owner dies, and locate() by ref.
/datum/holder
	var/list/a = list()
	var/list/b = list()
	var/list/c = list(1, 2)
	var/n = 0

// Built while the world is, before /world/New: the lists these hold are the ones the VM compacts.
var/datum/holder/g1 = new
var/datum/holder/g2 = new

/world/New()
	world.log << "g2.b \ref[g2.b]"
	world.log << "g1.a \ref[g1.a]"
	world.log << "g2.a \ref[g2.a]"
	world.log << "g1.c \ref[g1.c]"
	var/list/x = list()
	world.log << "x \ref[x]"
	var/datum/holder/h = new
	var/ref_b = "\ref[h.b]"
	world.log << "h.b [ref_b]"
	var/list/found = locate(ref_b)
	world.log << "found [isnull(found)] [found == h.b]"
	g1.a += 5
	world.log << "g1.a [g1.a.len] g2.a [g2.a.len]"
	g1.b = null
	var/list/y = list()
	world.log << "y \ref[y]"
	g2 = null
	var/list/z = list()
	world.log << "z \ref[z] \ref[list()]"
	h = null
	var/list/w = list()
	world.log << "w \ref[w]"
	del(src)
