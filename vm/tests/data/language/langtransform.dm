/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/obj/a
    transform = matrix(1, 2, 4, 5, 6, 7)
/obj/a/b
/obj/a/c
    transform = null
/obj/a/d
    transform = matrix()
/obj/a/e
    transform = matrix(2,0,0,0,3,0)
/obj/a/f
    transform = matrix(0,1,0,-1,0,0)
/obj/a/g
    transform = matrix(1.5,0,0,0,1.5,0)
/obj/a/g/h
    color = "#ff0000"
/obj/p
    transform = matrix(1, 0, 4, 0, 1, 5)
    New()
        ..()
        transform = transform.Scale(2)
/mutable_appearance/ma
    transform = matrix(1, 0, 9, 0, 1, 5)
/obj/lst
    color = list(1,0,0,0, 0,0.5,0,0, 0,0,1,0, 0,0,0,1, 0,0,0,0)
    transform = matrix(1, 0, 9, 0, 1, 5)
/proc/M(matrix/m)
    if(isnull(m)) return "null"
    return "[m.a],[m.b],[m.c],[m.d],[m.e],[m.f]"
/world/New()
    for(var/t in list(/obj/a, /obj/a/b, /obj/a/c, /obj/a/d, /obj/a/e, /obj/a/f, /obj/a/g, /obj/a/g/h, /obj/p, /obj/lst, /obj))
        var/obj/O = new t
        try
            out("[t]", "[M(O.transform)] / [M(initial(O.transform))]")
        catch(var/exception/ex1)
            out("[t]", "! " + ex1.name)
    var/mutable_appearance/ma/A = new
    try
        out("ma", "[M(A.transform)] / [M(initial(A.transform))]")
    catch(var/exception/ex2)
        out("ma", "! " + ex2.name)
    var/obj/x = /obj/a
    try
        out("init", M(initial(x.transform)))
    catch(var/exception/ex3)
        out("init", "! " + ex3.name)
    var/obj/a/Q = new
    Q.appearance = /obj/p
    try
        out("app", M(Q.transform))
    catch(var/exception/ex4)
        out("app", "! " + ex4.name)
    var/n = 0
    for(var/matrix/m) n++
    var/obj/l2 = new /obj/lst
    try
        out("col", json_encode(l2.color))
    catch(var/exception/ex5)
        out("col", "! " + ex5.name)
    del(src)
