package app.kumori.remotetest

import org.junit.Assert.assertEquals
import org.junit.Test

/** The sample data printed in the Bluetooth Core Specification, volume 3, part H, appendix D. */
class SmpTest {
    private val u = hex("20b003d2f297be2c5e2c83a7e9f9a5b9eff49111acf4fddbcc0301480e359de6")
    private val v = hex("55188b3d32f6bb9a900afcfbeed4e72a59cb9ac2f19d7cfb6b4fdd49f47fc5fd")
    private val n1 = hex("d5cb8454d177733effffb2ec712baeab")
    private val n2 = hex("a6e8e7cc25a75f6e216583f7ff3dc4cf")
    private val a1 = hex("0056123737bfce")
    private val a2 = hex("00a713702dcfc1")

    @Test fun cmac() {
        val key = hex("2b7e151628aed2a6abf7158809cf4f3c")
        assertEquals("bb1d6929e95937287fa37d129b756746", Smp.cmac(key, ByteArray(0)).hex())
        assertEquals("070a16b46b4d4144f79bdd9dd04a287c", Smp.cmac(key, hex("6bc1bee22e409f96e93d7e117393172a")).hex())
    }

    @Test fun f4() = assertEquals("f2c916f107a9bd1cf1eda1bea974872d", Smp.f4(u, v, n1, 0).hex())

    @Test fun f5() {
        val (mac, ltk) = Smp.f5(hex("ec0234a357c8ad05341010a60a397d9b99796b13b4f866f1868d34f373bfa698"), n1, n2, a1, a2)
        assertEquals("2965f176a1084a02fd3f6a20ce636e20", mac.hex())
        assertEquals("6986791169d7cd23980522b594750a38", ltk.hex())
    }

    @Test fun f6() = assertEquals(
        "e3c473989cd0e8c5d26c0b09da958f61",
        Smp.f6(hex("2965f176a1084a02fd3f6a20ce636e20"), n1, n2, hex("12a3343bb453bb5408da42d20c2d0fc8"), hex("010102"), a1, a2).hex(),
    )

    @Test fun ah() = assertEquals("0dfbaa", Smp.ah(hex("ec0234a357c8ad05341010a60a397d9b"), hex("708194")).hex())
}
