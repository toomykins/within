var/g_n = 5
var/g_null = null
var/g_list = null

/proc/t0(l, f)
	var/r = call_ext(l, f)()
	world.log << "[l] [f] 0 => [json_encode(r)]"
/proc/t3(l, f, a, b, c)
	var/r = call_ext(l, f)(a, b, c)
	world.log << "[l] [f] 3 => [json_encode(r)]"
/proc/tl(l, f, list/L)
	var/r = call_ext(l, f)(arglist(L))
	world.log << "[l] [f] L => [json_encode(r)]"

/world/New()
	g_list = list(1, 2)
	var/obj/o = new /obj
	world.log << "start"
	// argument passing
	t0("tiny.so", "echo")
	t3("./tiny.so", "echo", "x", "yz", "")
	t3("./tiny.so", "echo", g_n, g_null, g_list)
	t3("./tiny.so", "echo", o, 1.5, "a b")
	t3("./tiny.so", "echo", "café", "\"q\"", "\n")
	tl("./tiny.so", "echo", list("p", "q"))
	tl("./tiny.so", "echo", list(7, "r"))
	tl("./tiny.so", "echo", g_null)
	// return values
	t0("./tiny.so", "retnull")
	t0("./tiny.so", "retlatin")
	t0("./tiny.so", "counter")
	t0("./tiny.so", "counter")
	// name resolution
	t0("tiny.so", "whoami")
	t0("./tiny.so", "whoami")
	t0("./tiny", "whoami")
	t0("tiny", "whoami")
	t0("both.so", "whoami")
	t0("./both.so", "whoami")
	t0("both", "whoami")
	t0("homeonly.so", "whoami")
	t0("homeonly", "whoami")
	t0("./homeonly.so", "whoami")
	t0("/nonexistent/x.so", "whoami")
	t0("../x.so", "whoami")
	t0("BOTH.SO", "whoami")
	// function name grammar
	t0("./tiny.so", "@whoami")
	t0("./tiny.so", "@@whoami")
	t0("./tiny.so", "foo:whoami")
	t0("./tiny.so", "await:whoami")
	// failures
	t0("nosuchlib.so", "whoami")
	t0("nosuchlib", "whoami")
	t0("nosuchlib.dll", "whoami")
	t0("nosuchlib.so", "echo")
	t0("./tiny.so", "nosuchfn")
	t0("./tiny.so", "nosuchfn")
	t0("", "whoami")
	t0(g_null, "whoami")
	t0("./tiny.so", "")
	t0("./tiny.so", g_null)
	t0("./tiny.so", g_n)
	t0("nosuchlib.so", g_null)
	world.log << "DONE"
	del(src)
