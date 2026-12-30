/proc/g1(s)
	world.log << "[json_encode(s)] => [json_encode(world.GetConfig(s))]"
/proc/g(s, k)
	world.log << "[json_encode(s)],[json_encode(k)] => [json_encode(world.GetConfig(s, k))]"
/world/New()
	var/e = "WITHIN_TEST_SET"
	var/n = "WITHIN_TEST_UNSET"
	world.log << "system_type=[world.system_type] [istext(world.system_type)]"
	g("env", e)
	g("env", n)
	g("env", "WITHIN_TEST_EMPTY")
	g("env", 5)
	g("env", null)
	g(null, e)
	g("nosuch", e)
	g("admin", e)
	g("ban", e)
	g("keyban", e)
	g("ipban", e)
	g1("env")
	g1("admin")
	g1("ban")
	g1("keyban")
	g1("ipban")
	g1("ADMIN")
	g("ENV", e)
	g("env", "")
	g("admin", null)
	del(src)
