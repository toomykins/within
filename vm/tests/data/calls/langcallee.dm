/proc/out(t, v)
    if(findtext("[v]", "proc</") == 1)
        v = copytext("[v]", 1, findtext("[v]", ","))
    world.log << "[t]: [isnull(v) ? "null" : "[v]"]"
/datum/hold
    var/nosuch
/proc/tryvar(callee/c, n)
    try
        var/v
        switch(n)
            if("proc") v = c.proc
            if("name") v = c.name
            if("line") v = c.line
            if("file") v = c.file
            if("args") v = c.args
            if("src") v = c.src
            if("usr") v = c.usr
            if("caller") v = c.caller
            if("type") v = c.type
            if("category") v = c.category
            if("desc") v = c.desc
            if("tag") v = c:tag
            if("vars") v = c:vars
        out(n, islist(v) ? json_encode(v) : v)
    catch(var/exception/e)
        out("[n] error", e.name)
/obj/thing
    name = "thing"
/obj/thing/proc/show(a, b)
    set category = "cat"
    set desc = "the desc"
    var/loc1 = 3
    describe("obj proc", callee)
    describe("obj caller", caller)
    return loc1
/obj/thing/verb/do_it(t as text)
    set name = "Do It"
    set category = "Verbs"
    set desc = "does it"
    describe("verb", callee)
/proc/describe(t, callee/c)
    out(t, c)
    out(" type", c.type); out(" name", c.name); out(" proc", c.proc); out(" category", c.category); out(" desc", c.desc)
    out(" file", c.file); out(" line", c.line); out(" args", json_encode(c.args)); out(" src", c.src); out(" usr", c.usr)
    out(" caller", c.caller)
    out(" eq", "[c == callee] [c == caller] [c.caller == caller] [callee == callee] [caller == caller]")
    out(" ref", copytext("\ref[c]", 1, 5))
    out(" is", "[istype(c)] [istype(c, /datum)] [istype(c, /callee)] [isnull(c)] [ispath(c.type)] [json_encode(c.type)]")
/proc/ended()
    return callee
/proc/args_mut(a, b)
    var/callee/c = callee
    c.args[1] = 77
    c.args += 9
    out("a", a)
    out("args", json_encode(args))
    caller_mut()
    out("a2", a)
    return a
/proc/caller_mut()
    var/callee/c = caller
    c.args[1] = 88
/proc/sleeper()
    set waitfor = 0
    var/callee/c = callee
    out("sl caller", c.caller)
    out("sl caller2", c.caller?.proc)
    . = c
    sleep(1)
    out("sl caller after", c.caller)
    sleep(2)
/proc/spawner()
    var/callee/o = callee
    spawn(0)
        var/callee/c = callee
        out("spawn callee", c.proc)
        out("spawn same", c == o)
        out("spawn caller", c.caller)
        out("spawn outer", o.proc)
    spawn(-1)
        var/callee/c2 = callee
        out("spawn- callee", c2.proc)
        out("spawn- caller", c2.caller)
/proc/recur(n)
    if(n) return recur(n - 1)
    var/callee/c = callee
    var/s = ""
    while(c)
        s += "[c.proc]([c.line]) "
        c = c.caller
    return s
/proc/member(callee/c, t)
    try
        out(t, c.proc)
    catch(var/exception/e)
        out("[t] err", e.name)
/proc/wr(c, t)
    try
        c:line = 5
        out(t, "wrote")
    catch(var/exception/e)
        out("[t] err", e.name)
/datum/d/New(callee/x)
    out("new caller", caller)
    out("new caller2", x)
/world/Error(exception/e)
    var/callee/c = caller
    out("err caller", c)
    out("err caller proc", c?.proc)
    out("err callee", callee)
    out("err caller2", c?.caller)
/proc/bad()
    var/x = null
    x += list()
    call(x, "foo")()
/world/New()
    var/obj/thing/o = new
    o.show(1, "two")
    o.do_it("hey")
    describe("world new", callee)
    out("w caller", caller)
    var/callee/e = ended()
    out("ended", e); out("ended isnull", isnull(e)); out("ended truth", e ? 1 : 0)
    member(e, "ended nosuch")
    for(var/n in list("proc", "name", "line", "file", "args", "src", "usr", "caller", "type", "category", "desc", "vars", "tag"))
        tryvar(e, n)
    try
        out("ended proc", e.proc)
    catch(var/exception/ex)
        out("ended proc err", ex.name)
    for(var/n in list("proc", "name", "line", "file", "args", "src", "usr", "caller", "type", "category", "desc", "tag", "nosuch"))
        tryvar(callee, n)
    out("mut", args_mut(1, 2))
    var/callee/s = sleeper()
    out("sleeper", s.proc)
    sleep(2)
    out("sleeper line", s.line)
    sleep(4)
    spawner()
    sleep(1)
    out("recur", recur(3))
    member(callee, "nosuch")
    member(null, "nosuch null")
    var/k = callee
    var/list/L = list()
    L[k] = 1
    out("key", L[callee])
    out("refcount", refcount(k))
    out("proc type", callee.proc.type)
    out("call", call(/proc/recur)(1))
    new /datum/d(callee)
    spawn(0) bad()
    sleep(1)
    del(src)
