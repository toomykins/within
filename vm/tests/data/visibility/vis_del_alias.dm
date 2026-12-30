// What a list held from a deleted atom's lazy list vars reads as afterwards.
world
	maxx = 3
	maxy = 3
	maxz = 1

/obj/o

/proc/show(list/L)
	return isnull(L) ? "null" : "[L.len]"

/proc/vis(n)
	var/obj/o/A = new(locate(1, 1, 1))
	var/obj/o/X = new(locate(2, 1, 1))
	var/obj/o/C = new(locate(2, 1, 1))
	A.vis_contents += X
	X.vis_contents += C
	X.overlays += C
	var/list/locs = X.vis_locs
	var/list/vc = X.vis_contents
	var/list/ov = X.overlays
	var/list/ct = X.contents
	var/list/lt = A.vis_locs
	world.log << "before locs [show(locs)] vc [show(vc)] ov [show(ov)] ct [show(ct)]"
	del(X)
	world.log << "after locs [show(locs)] vc [show(vc)] ov [show(ov)] ct [show(ct)]"
	del(A)
	world.log << "after A [show(lt)]"

/world/New()
	vis(1)
	del(src)
