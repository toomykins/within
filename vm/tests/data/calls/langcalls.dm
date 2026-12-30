/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/datum/n0
    New()
        world.log << "New0 [args.len]"
/datum/n1
    New(a, b)
        world.log << "New1 [a] [b] [args.len]"
/datum/n2
/datum/p
    proc/f(a, b)
        return "p[a],[b],[args.len]"
/datum/p/c
    f(a, b)
        return ..(b = a)
/datum/p/d
    f(a, b)
        return ..(zz = a)
/datum/p/e
    f(a, b)
        return ..(arglist(list(1, b = 5)))
/datum/p/g
    f(a, b)
        return ..(arglist(list(zz = 1)))
/proc/va()
    return "va[args.len]"
/proc/one(a)
    return "one[a]|[args.len]"
/proc/under_score(a_b, c)
    return "us[a_b]|[c]"
/world/New()
    try
        out("new", new /datum/n0(5, 6))
    catch(var/exception/ex1)
        out("new", "! " + ex1.name)
    try
        out("new", new /datum/n0(x = 5))
    catch(var/exception/ex2)
        out("new", "! " + ex2.name)
    try
        out("new", new /datum/n0(arglist(list(x = 5))))
    catch(var/exception/ex3)
        out("new", "! " + ex3.name)
    try
        out("new", new /datum/n1(b = 5))
    catch(var/exception/ex4)
        out("new", "! " + ex4.name)
    try
        out("new", new /datum/n1(c = 5))
    catch(var/exception/ex5)
        out("new", "! " + ex5.name)
    try
        out("new", new /datum/n1(arglist(list("b" = 5, 4))))
    catch(var/exception/ex6)
        out("new", "! " + ex6.name)
    try
        out("new", new /datum/n1(arglist(list(4, "b" = 5, 6, 7))))
    catch(var/exception/ex7)
        out("new", "! " + ex7.name)
    try
        out("new", new /datum/n1(arglist(list("c" = 5))))
    catch(var/exception/ex8)
        out("new", "! " + ex8.name)
    try
        out("new", new /datum/n2(c = 5))
    catch(var/exception/ex9)
        out("new", "! " + ex9.name)
    try
        out("new", new /datum/n2(arglist(list("c" = 5))))
    catch(var/exception/ex10)
        out("new", "! " + ex10.name)
    var/datum/p/P = new /datum/p/c
    try
        out("super", P.f(1, 2))
    catch(var/exception/ex11)
        out("super", "! " + ex11.name)
    P = new /datum/p/d
    try
        out("super", P.f(1, 2))
    catch(var/exception/ex12)
        out("super", "! " + ex12.name)
    P = new /datum/p/e
    try
        out("super", P.f(1, 2))
    catch(var/exception/ex13)
        out("super", "! " + ex13.name)
    P = new /datum/p/g
    try
        out("super", P.f(1, 2))
    catch(var/exception/ex14)
        out("super", "! " + ex14.name)
    try
        out("va", va(x = 1))
    catch(var/exception/ex15)
        out("va", "! " + ex15.name)
    try
        out("va", va(arglist(list(x = 1))))
    catch(var/exception/ex16)
        out("va", "! " + ex16.name)
    try
        out("va", va(arglist(list("x" = 1, 5))))
    catch(var/exception/ex17)
        out("va", "! " + ex17.name)
    try
        out("one", one(arglist(list(1, 2, 3))))
    catch(var/exception/ex18)
        out("one", "! " + ex18.name)
    try
        out("one", one(arglist(list(1, 2, "a" = 3))))
    catch(var/exception/ex19)
        out("one", "! " + ex19.name)
    try
        out("one", one(arglist(list("a" = 3, 1, 2))))
    catch(var/exception/ex20)
        out("one", "! " + ex20.name)
    var/datum/k = new
    try
        out("one", one(arglist(list(/datum = 3))))
    catch(var/exception/ex21)
        out("one", "! " + ex21.name)
    var/list/kl = list()
    kl[k] = 5
    try
        out("one", one(arglist(kl)))
    catch(var/exception/ex22)
        out("one", "! " + ex22.name)
    kl = list()
    kl["a"] = null
    try
        out("one", one(arglist(kl)))
    catch(var/exception/ex23)
        out("one", "! " + ex23.name)
    kl = list("q")
    try
        out("one", one(arglist(kl)))
    catch(var/exception/ex24)
        out("one", "! " + ex24.name)
    kl = list("q", "z" = 5)
    try
        out("one", one(arglist(kl)))
    catch(var/exception/ex25)
        out("one", "! " + ex25.name)
    kl = list("A" = 5)
    try
        out("one", one(arglist(kl)))
    catch(var/exception/ex26)
        out("one", "! " + ex26.name)
    try
        out("us", under_score(a_b = 1))
    catch(var/exception/ex27)
        out("us", "! " + ex27.name)
    try
        out("us", under_score(arglist(list("a_b" = 1))))
    catch(var/exception/ex28)
        out("us", "! " + ex28.name)
    try
        out("us", under_score(arglist(list("a b" = 1))))
    catch(var/exception/ex29)
        out("us", "! " + ex29.name)
    try
        out("one", one(arglist(5)))
    catch(var/exception/ex30)
        out("one", "! " + ex30.name)
    try
        out("one", one(arglist(null)))
    catch(var/exception/ex31)
        out("one", "! " + ex31.name)
    try
        out("one", one(arglist(alist("a" = 1))))
    catch(var/exception/ex32)
        out("one", "! " + ex32.name)
    try
        out("one", one(arglist(alist("b" = 1))))
    catch(var/exception/ex33)
        out("one", "! " + ex33.name)
    try
        out("one", one(arglist(alist(1 = 7))))
    catch(var/exception/ex34)
        out("one", "! " + ex34.name)
    var/s = "one"
    try
        out("ctext", call(s)(1))
    catch(var/exception/ex35)
        out("ctext", "! " + ex35.name)
    s = "/proc/one"
    try
        out("ctext", call(s)(1))
    catch(var/exception/ex36)
        out("ctext", "! " + ex36.name)
    try
        out("ctext", call(s)(arglist(list("a" = 2))))
    catch(var/exception/ex37)
        out("ctext", "! " + ex37.name)
    try
        out("ctext", call(s)(a = 2))
    catch(var/exception/ex38)
        out("ctext", "! " + ex38.name)
    s = "/datum/p/proc/f"
    try
        out("ctext", call(s)(1))
    catch(var/exception/ex39)
        out("ctext", "! " + ex39.name)
    s = "nosuch"
    try
        out("ctext", call(s)(1))
    catch(var/exception/ex40)
        out("ctext", "! " + ex40.name)
    s = null
    try
        out("ctext", call(s)(1))
    catch(var/exception/ex41)
        out("ctext", "! " + ex41.name)
    try
        out("ctext", call(P, s)(1))
    catch(var/exception/ex42)
        out("ctext", "! " + ex42.name)
    try
        out("ctext", call(P, "zz")(1))
    catch(var/exception/ex43)
        out("ctext", "! " + ex43.name)
    s = null
    try
        out("ctext", call(s, "zz")(1))
    catch(var/exception/ex44)
        out("ctext", "! " + ex44.name)
    try
        out("ctext", call(P, /datum/p/c/f)(1, 2))
    catch(var/exception/ex45)
        out("ctext", "! " + ex45.name)
    try
        out("ctext", call(P, /proc/one)(1, 2))
    catch(var/exception/ex46)
        out("ctext", "! " + ex46.name)
    del(src)
