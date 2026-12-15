package com.manojanasuri16.retrosync.engine

/**
 * Which of this Android phone's addresses a Nokia on the same local network
 * can reach: its Wi-Fi address, its own hotspot's address (when the Nokia is
 * on this phone's hotspot), a USB or Ethernet one. Mobile data, VPN and the
 * phone's internal interfaces never count. Plain Kotlin so the rules are
 * tested on the PC (LanAddrsTest).
 */
enum class LanKind(val label: String) { WIFI("Wi-Fi"), HOTSPOT("Hotspot"), ETHERNET("Ethernet"), USB("USB") }

data class LanAddr(val iface: String, val ip: String, val kind: LanKind)

object LanAddrs {
    // mobile data, VPN, 464xlat, tunnels and the like: never a local network
    private val notLan = listOf(
        "rmnet", "r_rmnet", "ccmni", "pdp", "ppp", "v4-", "clat", "tun", "dummy", "ifb", "sit",
        "ip6tnl", "ip6gre", "ip_vti", "gre", "erspan", "seth", "radio", "umts", "epdg", "ipsec",
        "lo", "p2p", "aware", "nan", "bt-pan-dummy"
    )

    /**
     * The kind of local network an interface is on, or null when it is not
     * one. [wifiIfaces] are the interfaces Android reports as connected Wi-Fi
     * networks (the phone as a Wi-Fi client); any other wlan/ap interface with
     * an address is this phone's own hotspot.
     */
    fun kindOf(iface: String, wifiIfaces: Set<String>): LanKind? {
        val n = iface.lowercase()
        if (n in wifiIfaces.map { it.lowercase() }) return LanKind.WIFI
        if (notLan.any { n.startsWith(it) }) return null
        return when {
            n.startsWith("ap") || n.startsWith("swlan") || n.startsWith("softap") ||
                n.startsWith("wigig") -> LanKind.HOTSPOT
            n.startsWith("wlan") -> if (wifiIfaces.isEmpty() && n == "wlan0") LanKind.WIFI else LanKind.HOTSPOT
            n.startsWith("eth") -> LanKind.ETHERNET
            n.startsWith("rndis") || n.startsWith("usb") || n.startsWith("ncm") -> LanKind.USB
            n.startsWith("bt-pan") -> LanKind.HOTSPOT
            else -> null
        }
    }

    /** 10/8, 172.16/12, 192.168/16: a home, office or hotspot network. */
    fun isPrivate(ip: String): Boolean {
        val p = ip.split('.').mapNotNull { it.toIntOrNull() }
        if (p.size != 4 || p.any { it !in 0..255 }) return false
        return p[0] == 10 || (p[0] == 172 && p[1] in 16..31) || (p[0] == 192 && p[1] == 168)
    }

    /**
     * Every address a Nokia on the same network can reach, the one to put in
     * the pairing QR first: Wi-Fi, then this phone's hotspot, then Ethernet,
     * then USB. [all] is (interface name, IPv4 address) for every interface
     * that is up.
     */
    fun pick(all: List<Pair<String, String>>, wifiIfaces: Set<String>): List<LanAddr> {
        val out = ArrayList<LanAddr>()
        for ((iface, ip) in all) {
            if (!isPrivate(ip)) continue
            val k = kindOf(iface, wifiIfaces) ?: continue
            if (out.none { it.ip == ip }) out.add(LanAddr(iface, ip, k))
        }
        return out.sortedWith(compareBy({ it.kind.ordinal }, { it.iface }))
    }
}
