/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
var/tr = ""
var/ret = 0
var/a5 = 5
/datum/t3c
    proc/operator<(x)
        tr += "<"
        return ret
/datum/t3e
    proc/operator>(x)
        tr += ">"
        return ret
/datum/t3c3d
    proc/operator<=(x)
        tr += "<="
        return ret
/datum/t3e3d
    proc/operator>=(x)
        tr += ">="
        return ret
/datum/t3c3d3e
    proc/operator<=>(x)
        tr += "<=>"
        return ret
/datum/t7e3d
    proc/operator~=(x)
        tr += "~="
        return ret
/datum/t7e21
    proc/operator~!(x)
        tr += "~!"
        return ret
/datum/t3cx3c3d3e
    proc/operator<(x)
        tr += "<"
        return ret
    proc/operator<=>(x)
        tr += "<=>"
        return ret
/datum/t3e3dx3c3d3e
    proc/operator>=(x)
        tr += ">="
        return ret
    proc/operator<=>(x)
        tr += "<=>"
        return ret
/datum/t3cx3e3d
    proc/operator<(x)
        tr += "<"
        return ret
    proc/operator>=(x)
        tr += ">="
        return ret
/datum/t3c3dx3e3d
    proc/operator<=(x)
        tr += "<="
        return ret
    proc/operator>=(x)
        tr += ">="
        return ret
/datum/t3cx3c3d
    proc/operator<(x)
        tr += "<"
        return ret
    proc/operator<=(x)
        tr += "<="
        return ret
/datum/t3ex3c3d
    proc/operator>(x)
        tr += ">"
        return ret
    proc/operator<=(x)
        tr += "<="
        return ret
/datum/t3cx3e
    proc/operator<(x)
        tr += "<"
        return ret
    proc/operator>(x)
        tr += ">"
        return ret
/datum/t7e3dx3c3d3e
    proc/operator~=(x)
        tr += "~="
        return ret
    proc/operator<=>(x)
        tr += "<=>"
        return ret
/datum/t7e21x3c3d3e
    proc/operator~!(x)
        tr += "~!"
        return ret
    proc/operator<=>(x)
        tr += "<=>"
        return ret
/proc/show(v)
    return isnull(v) ? "null" : isnum(v) ? "[v]" : istype(v, /datum) ? "D" : "?[v]"
/proc/one(op, datum/a, y)
    try
        switch(op)
            if("<") . = show(a < y)
            if(">") . = show(a > y)
            if("<=") . = show(a <= y)
            if(">=") . = show(a >= y)
            if("<=>") . = show(a <=> y)
            if("~=") . = show(a ~= y)
            if("~!") . = show(a ~! y)
    catch(var/exception/e)
        . = "!"
    . += "[tr];"
    tr = ""
/proc/all(t, datum/a)
    for(var/op in list("<", ">", "<=", ">=", "<=>", "~=", "~!"))
        var/s = ""
        for(var/r in list(1, 0, -1, null, 7))
            ret = r
            s += one(op, a, 5)
        s += " | "
        for(var/r in list(1, 0, -1))
            ret = r
            s += one(op, a, 0)
        s += " | "
        for(var/r in list(1, 0, -1))
            ret = r
            s += one(op, a5, a)
        world.log << "[t] USE [op]: [s]"

/world/New()
    all("<", new /datum/t3c)
    all(">", new /datum/t3e)
    all("<=", new /datum/t3c3d)
    all(">=", new /datum/t3e3d)
    all("<=>", new /datum/t3c3d3e)
    all("~=", new /datum/t7e3d)
    all("~!", new /datum/t7e21)
    all("< <=>", new /datum/t3cx3c3d3e)
    all(">= <=>", new /datum/t3e3dx3c3d3e)
    all("< >=", new /datum/t3cx3e3d)
    all("<= >=", new /datum/t3c3dx3e3d)
    all("< <=", new /datum/t3cx3c3d)
    all("> <=", new /datum/t3ex3c3d)
    all("< >", new /datum/t3cx3e)
    all("~= <=>", new /datum/t7e3dx3c3d3e)
    all("~! <=>", new /datum/t7e21x3c3d3e)
    del(src)
