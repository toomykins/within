var/list/src_list
var/idx = 2
/world/New()
	src_list = list("a" = 10, "b" = 20, "c" = 30)
	var/list/picked = src_list & src_list[idx]
	picked += src_list & src_list[idx + 1]
	var/list/both = src_list & list("c", "a", "zz")
	var/list/one = src_list & "c"
	world.log << "picked [picked.len]: [picked[1]]=[picked[picked[1]]] [picked[2]]=[picked[picked[2]]]"
	world.log << "both [both.len] [both[1]]=[both[both[1]]] [both[2]]=[both[both[2]]]"
	world.log << "one [one.len] [one[1]]=[one[one[1]]]"
	var/list/plain = list(1, 2, 3, 4) & list(4, 2, 9)
	world.log << "plain [plain.len] [plain[1]] [plain[2]]"
	var/list/A = list("a" = 1, "b" = 2, "c" = 3)
	var/list/B = list("b" = 20, "d" = 40)
	var/list/x = A ^ B
	world.log << "xor [x.len] [x[1]]=[x[x[1]]] [x[2]]=[x[x[2]]] [x[3]]=[x[x[3]]]"
	var/list/u = A | B
	world.log << "or [u.len] [u[2]]=[u[u[2]]] [u[4]]=[u[u[4]]]"
	var/list/m = A - B
	world.log << "sub [m.len] [m[1]]=[m[m[1]]] [m[2]]=[m[m[2]]]"
	var/list/C = A.Copy()
	C &= B
	world.log << "andeq [C.len] [C[1]]=[C[C[1]]]"
	var/list/D = A.Copy()
	D ^= B
	world.log << "xoreq [D.len] [D[1]]=[D[D[1]]] [D[3]]=[D[D[3]]]"
	del(src)
