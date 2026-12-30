// generator("num", A, B, type).Rand(): the draws are random, so the world prints only what must hold: they stay in range
// and their mean is where the distribution puts it.
var/global/glo = 0
var/global/ghi = 1
var/global/glo2 = 2
var/global/ghi2 = 4
var/global/g10 = 10
var/global/g02 = 0.2

/proc/stats(tag, kind, lo, hi, expect)
	var/generator/G = generator("num", lo, hi, kind)
	var/sum = 0
	var/mn = 1e30
	var/mx = -1e30
	for(var/i = 1 to 4000)
		var/v = G.Rand()
		sum += v
		if(v < mn) mn = v
		if(v > mx) mx = v
	var/mean = sum / 4000
	world.log << "[tag] inrange=[mn >= min(lo, hi) && mx <= max(lo, hi)] mean_ok=[abs(mean - expect) < 0.03 * abs(hi - lo)]"

/world/New()
	stats("UNIFORM", UNIFORM_RAND, glo, ghi, 0.5)
	stats("NORMAL", NORMAL_RAND, glo, ghi, 0.5)
	stats("LINEAR", LINEAR_RAND, glo, ghi, 2 / 3)
	stats("SQUARE", SQUARE_RAND, glo, ghi, 0.75)
	stats("UNIFORM2", UNIFORM_RAND, glo2, ghi2, 3)
	stats("REVERSED", UNIFORM_RAND, ghi2, glo2, 3)
	stats("LINEAR-REV", LINEAR_RAND, g10, g02, 3.538)
	stats("SQUARE-REV", SQUARE_RAND, g10, g02, 2.707)
	stats("LINEAR24", LINEAR_RAND, glo2, ghi2, 3.111)
	stats("SQUARE24", SQUARE_RAND, glo2, ghi2, 3.213)
	var/generator/Z = generator("num", 5, 5)
	world.log << "FIXED [Z.Rand()]"
	del(src)
