/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/mob/a
    proc/both_one()
        return "ap"
    proc/only_p()
        return "ao"
/obj/b
    verb/both_one()
        return "bv"
    verb/only_v()
        return "bo"
    verb/n_v()
        set name = "Disp Name"
        return "bn"
/obj/c
    proc/both_one()
        return "cp"
    proc/only_v()
        return "cv"
/world/New()
    var/mob/a/A = new
    var/obj/b/B = new
    var/obj/c/C = new
    for(var/x in list(A, B, C))
        var/mob/a/ma = x
        var/obj/b/ob = x
        var/obj/c/oc = x
        try
            out("x:both [x:type]", x:both_one())
        catch(var/exception/ex1)
            out("x:both [x:type]", "! " + ex1.name)
        try
            out("ma.both [x:type]", ma.both_one())
        catch(var/exception/ex2)
            out("ma.both [x:type]", "! " + ex2.name)
        try
            out("ob.both [x:type]", ob.both_one())
        catch(var/exception/ex3)
            out("ob.both [x:type]", "! " + ex3.name)
        try
            out("oc.both [x:type]", oc.both_one())
        catch(var/exception/ex4)
            out("oc.both [x:type]", "! " + ex4.name)
        try
            out("ob:both [x:type]", ob:both_one())
        catch(var/exception/ex5)
            out("ob:both [x:type]", "! " + ex5.name)
        try
            out("x:only_p [x:type]", x:only_p())
        catch(var/exception/ex6)
            out("x:only_p [x:type]", "! " + ex6.name)
        try
            out("x:only_v [x:type]", x:only_v())
        catch(var/exception/ex7)
            out("x:only_v [x:type]", "! " + ex7.name)
        try
            out("ob.only_v [x:type]", ob.only_v())
        catch(var/exception/ex8)
            out("ob.only_v [x:type]", "! " + ex8.name)
        try
            out("oc.only_v [x:type]", oc.only_v())
        catch(var/exception/ex9)
            out("oc.only_v [x:type]", "! " + ex9.name)
        try
            out("x:n_v [x:type]", x:n_v())
        catch(var/exception/ex10)
            out("x:n_v [x:type]", "! " + ex10.name)
        try
            out("ob.n_v [x:type]", ob.n_v())
        catch(var/exception/ex11)
            out("ob.n_v [x:type]", "! " + ex11.name)
        try
            out("has [x:type]", "[hascall(x, "both_one")][hascall(x, "only_v")][hascall(x, "n_v")]")
        catch(var/exception/ex12)
            out("has [x:type]", "! " + ex12.name)
    del(src)
