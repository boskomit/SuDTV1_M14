package rs.m14.iptv

object NativeBridge {
    init { System.loadLibrary("m14jni") }
    @JvmStatic external fun coreSelfTest(): String
}
