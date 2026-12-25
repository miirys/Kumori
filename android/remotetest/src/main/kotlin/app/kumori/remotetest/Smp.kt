package app.kumori.remotetest

import java.math.BigInteger
import java.security.KeyFactory
import java.security.KeyPair
import java.security.KeyPairGenerator
import java.security.interfaces.ECPublicKey
import java.security.spec.ECGenParameterSpec
import java.security.spec.ECPoint
import java.security.spec.ECPublicKeySpec
import javax.crypto.Cipher
import javax.crypto.KeyAgreement
import javax.crypto.spec.SecretKeySpec
import kotlin.experimental.xor

/**
 * The pairing maths from the Bluetooth Core Specification, volume 3, part H, section 2.2.
 * Everything here is most significant byte first, as the specification writes it. The radio
 * sends the same values the other way round, so callers reverse them.
 */
object Smp {
    fun aes(key: ByteArray, block: ByteArray): ByteArray =
        Cipher.getInstance("AES/ECB/NoPadding").run {
            init(Cipher.ENCRYPT_MODE, SecretKeySpec(key, "AES"))
            doFinal(block)
        }

    private fun xor(a: ByteArray, b: ByteArray) = ByteArray(a.size) { a[it] xor b[it] }

    private fun double(block: ByteArray): ByteArray {
        val out = ByteArray(16)
        for (i in 0 until 16) {
            val next = if (i < 15) (block[i + 1].toInt() and 0xFF) shr 7 else 0
            out[i] = ((block[i].toInt() shl 1) or next).toByte()
        }
        if (block[0] < 0) out[15] = (out[15].toInt() xor 0x87).toByte()
        return out
    }

    fun cmac(key: ByteArray, message: ByteArray): ByteArray {
        val k1 = double(aes(key, ByteArray(16)))
        val blocks = maxOf(1, (message.size + 15) / 16)
        val last = ByteArray(16)
        val start = (blocks - 1) * 16
        message.copyInto(last, 0, start)
        val whole = message.isNotEmpty() && message.size % 16 == 0
        if (!whole) last[message.size - start] = 0x80.toByte()
        var x = ByteArray(16)
        for (i in 0 until blocks - 1) x = aes(key, xor(x, message.copyOfRange(i * 16, i * 16 + 16)))
        return aes(key, xor(x, xor(last, if (whole) k1 else double(k1))))
    }

    /** Resolves a rotating address. The random half is the top three bytes. */
    fun ah(irk: ByteArray, random: ByteArray) = aes(irk, ByteArray(13) + random).copyOfRange(13, 16)

    fun f4(u: ByteArray, v: ByteArray, x: ByteArray, z: Byte) = cmac(x, u + v + z)

    /** Returns the check key, then the link key. */
    fun f5(secret: ByteArray, n1: ByteArray, n2: ByteArray, a1: ByteArray, a2: ByteArray): Pair<ByteArray, ByteArray> {
        val t = cmac(hex("6C888391AAF5A53860370BDB5A6083BE"), secret)
        fun part(counter: Byte) =
            cmac(t, byteArrayOf(counter) + "btle".toByteArray() + n1 + n2 + a1 + a2 + byteArrayOf(1, 0))
        return part(0) to part(1)
    }

    fun f6(w: ByteArray, n1: ByteArray, n2: ByteArray, r: ByteArray, io: ByteArray, a1: ByteArray, a2: ByteArray) =
        cmac(w, n1 + n2 + r + io + a1 + a2)

    /** The older pairing's confirm value. Addresses are six bytes, types one bit. */
    fun c1(k: ByteArray, r: ByteArray, req: ByteArray, res: ByteArray, iat: Byte, rat: Byte, ia: ByteArray, ra: ByteArray): ByteArray {
        val p1 = res + req + rat + iat
        val p2 = ByteArray(4) + ia + ra
        return aes(k, xor(aes(k, xor(r, p1)), p2))
    }

    fun s1(k: ByteArray, r1: ByteArray, r2: ByteArray) =
        aes(k, r1.copyOfRange(8, 16) + r2.copyOfRange(8, 16))

    fun newKeys(): KeyPair = KeyPairGenerator.getInstance("EC").run {
        initialize(ECGenParameterSpec("secp256r1"))
        generateKeyPair()
    }

    private fun fixed(n: BigInteger): ByteArray {
        val raw = n.toByteArray()
        return ByteArray(32).also { out ->
            val size = minOf(32, raw.size)
            raw.copyInto(out, 32 - size, raw.size - size)
        }
    }

    fun point(keys: KeyPair): Pair<ByteArray, ByteArray> =
        (keys.public as ECPublicKey).w.let { fixed(it.affineX) to fixed(it.affineY) }

    fun secret(keys: KeyPair, x: ByteArray, y: ByteArray): ByteArray {
        val curve = (keys.public as ECPublicKey).params
        val bx = BigInteger(1, x)
        val by = BigInteger(1, y)
        val p = (curve.curve.field as java.security.spec.ECFieldFp).p
        // A point off the curve would leak our key, so refuse it.
        require(by.modPow(BigInteger.valueOf(2), p) == (bx.modPow(BigInteger.valueOf(3), p) + curve.curve.a * bx + curve.curve.b).mod(p)) {
            "The remote sent a bad key"
        }
        val peer = KeyFactory.getInstance("EC").generatePublic(ECPublicKeySpec(ECPoint(bx, by), curve))
        return KeyAgreement.getInstance("ECDH").run {
            init(keys.private)
            doPhase(peer, true)
            generateSecret()
        }
    }
}

fun hex(s: String) = ByteArray(s.length / 2) { s.substring(it * 2, it * 2 + 2).toInt(16).toByte() }
fun ByteArray.hex() = joinToString("") { "%02x".format(it) }
fun ByteArray.u8(i: Int) = this[i].toInt() and 0xFF
fun ByteArray.u16(i: Int) = u8(i) or (u8(i + 1) shl 8)
fun le16(n: Int) = byteArrayOf(n.toByte(), (n shr 8).toByte())
