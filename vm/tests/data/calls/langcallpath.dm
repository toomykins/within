/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/datum/p
    proc/f(a)
        return "base[a]"
    proc/g_h(a)
        set name = "Other"
        return "gbase[a]"
/datum/p/c
    f(a)
        return "c[a]([..()])"
    g_h(a)
        return "gc[a]"
/datum/p/c/d
    f(a)
        return "d[a]([..()])"
/datum/q
    proc/f(a)
        return "q[a] [type]"
/obj/o
    verb/v()
        return "v"
    proc/pp()
        return "pp"
/obj/o/s
    v()
        return "sv"
    pp()
        return "spp"
/proc/glob(a)
    return "glob[a] [src]"
/world/New()
    var/datum/p/c/d/P = new
    var/datum/p/B = new
    var/list/ps = list(/datum/p/proc/f, /datum/p/c/f, /datum/p/c/d/f, /datum/q/proc/f, /proc/glob, /datum/p/proc/g_h, /datum/p/c/g_h, "f", "g_h", "g h", "glob", "Other")
    for(var/x in ps)
        try
            out("[x]", call(P, x)(1))
        catch(var/exception/ex1)
            out("[x]", "! " + ex1.name)
        try
            out("[x] B", call(B, x)(1))
        catch(var/exception/ex2)
            out("[x] B", "! " + ex2.name)
        try
            out("[x] global", call(x)(1))
        catch(var/exception/ex3)
            out("[x] global", "! " + ex3.name)
    var/obj/o/s/S = new
    try
        out("v", call(S, /obj/o/verb/v)())
    catch(var/exception/ex4)
        out("v", "! " + ex4.name)
    try
        out("v", call(S, /obj/o/s/v)())
    catch(var/exception/ex5)
        out("v", "! " + ex5.name)
    try
        out("v", call(S, "v")())
    catch(var/exception/ex6)
        out("v", "! " + ex6.name)
    try
        out("pp", call(S, /obj/o/proc/pp)())
    catch(var/exception/ex7)
        out("pp", "! " + ex7.name)
    try
        out("pp", call(S, "pp")())
    catch(var/exception/ex8)
        out("pp", "! " + ex8.name)
    try
        out("w", call(world, "New2")())
    catch(var/exception/ex9)
        out("w", "! " + ex9.name)
    var/n = 5
    try
        out("w", call(n, "New2")())
    catch(var/exception/ex10)
        out("w", "! " + ex10.name)
    try
        out("w", call(n, /datum/p/proc/f)(1))
    catch(var/exception/ex11)
        out("w", "! " + ex11.name)
    n = "str"
    try
        out("w", call(n, /datum/p/proc/f)(1))
    catch(var/exception/ex12)
        out("w", "! " + ex12.name)
    n = null
    try
        out("w", call(n, /datum/p/proc/f)(1))
    catch(var/exception/ex13)
        out("w", "! " + ex13.name)
    n = list(1, 2)
    try
        out("w", call(n, "Copy")())
    catch(var/exception/ex14)
        out("w", "! " + ex14.name)
    try
        out("w", call(n, /datum/p/proc/f)(1))
    catch(var/exception/ex15)
        out("w", "! " + ex15.name)
    n = 5
    try
        out("w", call(P, n)(1))
    catch(var/exception/ex16)
        out("w", "! " + ex16.name)
    try
        out("w", call(P, /datum/p)(1))
    catch(var/exception/ex17)
        out("w", "! " + ex17.name)
    try
        out("w", call(n)(1))
    catch(var/exception/ex18)
        out("w", "! " + ex18.name)
    del(src)
