/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/obj/o
    verb/v()
        return "v"
    verb/named()
        set name = "Long Name"
        return "named"
    verb/n2()
        set name = "Long Two"
        return "n2"
    proc/p()
        return "p"
/obj/o/s
    v()
        return "s([..()])"
    named()
        return "s([..()])"
    n2()
        return "s([..()])"
    p()
        return "s([..()])"
/obj/o/s/t
    v()
        return "t([..()])"
    named()
        return "t([..()])"
/obj/o/s/u
/world/New()
    for(var/t in list(/obj/o, /obj/o/s, /obj/o/s/t, /obj/o/s/u))
        var/obj/o/S = new t
        try
            out("[t] v", S.v())
        catch(var/exception/ex1)
            out("[t] v", "! " + ex1.name)
        try
            out("[t] named", S.named())
        catch(var/exception/ex2)
            out("[t] named", "! " + ex2.name)
        try
            out("[t] n2", S.n2())
        catch(var/exception/ex3)
            out("[t] n2", "! " + ex3.name)
        try
            out("[t] p", S.p())
        catch(var/exception/ex4)
            out("[t] p", "! " + ex4.name)
        try
            out("[t] v", call(S, "v")())
        catch(var/exception/ex5)
            out("[t] v", "! " + ex5.name)
        try
            out("[t] named", call(S, "named")())
        catch(var/exception/ex6)
            out("[t] named", "! " + ex6.name)
        try
            out("[t] Long Name", call(S, "Long Name")())
        catch(var/exception/ex7)
            out("[t] Long Name", "! " + ex7.name)
        try
            out("[t] n2", call(S, "n2")())
        catch(var/exception/ex8)
            out("[t] n2", "! " + ex8.name)
        try
            out("[t] Long Two", call(S, "Long Two")())
        catch(var/exception/ex9)
            out("[t] Long Two", "! " + ex9.name)
        try
            out("[t] Other", call(S, "Other")())
        catch(var/exception/ex10)
            out("[t] Other", "! " + ex10.name)
        try
            out("[t] p", call(S, "p")())
        catch(var/exception/ex11)
            out("[t] p", "! " + ex11.name)
        for(var/q in S.verbs)
            try
                out("[t] verb", "[q] [q:name]")
            catch(var/exception/ex12)
                out("[t] verb", "! " + ex12.name)
        try
            out("[t] has", "[hascall(S, "named")] [hascall(S, "Long Name")] [hascall(S, "v")]")
        catch(var/exception/ex13)
            out("[t] has", "! " + ex13.name)
    del(src)
