/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/datum/z
    var/z
    var/y
/datum/n0
    proc/same()
        return "proc"
/obj/o
    verb/v()
        return "v"
    verb/w()
        return "w"
/obj/o/s
    v()
        return "sv"
/obj/o/s/t
    v()
        return "tv([..()])"
/world/New()
    var/list/L = newlist(/datum/z{z = /obj}, /datum/z{y = /obj})
    for(var/datum/z/q in L)
        try
            out("n", "[q.z] [q.y]")
        catch(var/exception/ex1)
            out("n", "! " + ex1.name)
    L = newlist(/datum/z{z = /datum})
    try
        out("n", L[1]:z)
    catch(var/exception/ex2)
        out("n", "! " + ex2.name)
    L = newlist(/datum/z{z = /datum/n0})
    try
        out("n", L[1]:z)
    catch(var/exception/ex3)
        out("n", "! " + ex3.name)
    L = newlist(/datum/z{z = /obj/o})
    try
        out("n", L[1]:z)
    catch(var/exception/ex4)
        out("n", "! " + ex4.name)
    var/obj/o/s/t/S = new
    try
        out("v", S.v())
    catch(var/exception/ex5)
        out("v", "! " + ex5.name)
    try
        out("v", call(S, "v")())
    catch(var/exception/ex6)
        out("v", "! " + ex6.name)
    try
        out("w", call(S, "w")())
    catch(var/exception/ex7)
        out("w", "! " + ex7.name)
    del(src)
