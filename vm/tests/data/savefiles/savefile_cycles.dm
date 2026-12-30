// Objects and lists that lead back to themselves, saved and read back, and hostile ImportText().
/datum/node
	var/label = "none"
	var/datum/node/next
	var/list/kids

/proc/read_text(what, text)
	var/savefile/F = new
	F.ImportText("/", text)
	var/v
	F["k"] >> v
	world.log << "[what]: [isnull(v) ? "null" : istype(v, /datum) ? "object" : islist(v) ? "list of [length(v)]" : v]"

/world/New()
	var/datum/node/A = new
	var/datum/node/B = new
	A.label = "a"
	B.label = "b"
	A.next = B
	B.next = A
	A.kids = list(A, B, list(A))
	var/savefile/F = new
	F["a"] << A
	var/datum/node/R
	F["a"] >> R
	world.log << "[R.label] [R.next.label] back [R.next.next == R] kids [R.kids[1] == R] [R.kids[2] == R.next] [R.kids[3][1] == R]"
	var/datum/node/R2
	F["a"] >> R2
	world.log << "again [R2 == R] [R2 == A] [R2.next.next == R2]"
	A.next = A
	F["b"] << A
	F["b"] >> R
	world.log << "self [R.next == R]"

	var/datum/node/head
	for(var/i in 1 to 3000)
		var/datum/node/N = new
		N.next = head
		head = N
	F["chain"] << head
	F["chain"] >> R
	var/n = 0
	while(R)
		n++
		R = R.next
	world.log << "chain [n]"

	var/list/L = list(1)
	for(var/i in 1 to 500) L = list(L)
	F["deep"] << L
	F["deep"] >> L
	n = 0
	while(islist(L))
		n++
		L = L[1]
	world.log << "nested [n]"

	read_text("cycle", "k = object(\".0\")\n\t.0\n\t\ttype = /datum/node\n\t\tnext = object(\"..\")\n")
	del(src)
