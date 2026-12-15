package com.manojanasuri16.retrosync.engine

import org.junit.Assert.*
import org.junit.Test

class LanAddrsTest {
    @Test fun wifiClientOnly() {
        val r = LanAddrs.pick(listOf("rmnet_data0" to "10.12.3.4", "wlan0" to "192.168.1.23"), setOf("wlan0"))
        assertEquals(listOf(LanAddr("wlan0", "192.168.1.23", LanKind.WIFI)), r)
    }

    @Test fun ownHotspotWithMobileData() {
        // the Nokia is on this phone's hotspot: mobile data is the active
        // network, the hotspot is still a local network to serve on
        val r = LanAddrs.pick(listOf("rmnet_data2" to "10.71.20.9", "ap0" to "192.168.43.1"), emptySet())
        assertEquals(listOf(LanAddr("ap0", "192.168.43.1", LanKind.HOTSPOT)), r)
        val s = LanAddrs.pick(listOf("ccmni1" to "10.0.0.7", "swlan0" to "10.42.0.1"), emptySet())
        assertEquals(LanKind.HOTSPOT, s.single().kind)
        val w = LanAddrs.pick(listOf("wlan1" to "192.168.232.1", "v4-rmnet_data0" to "192.0.0.4"), setOf("wlan0"))
        assertEquals(LanKind.HOTSPOT, w.single().kind)
    }

    @Test fun wifiFirstThenHotspot() {
        val r = LanAddrs.pick(listOf("ap0" to "192.168.43.1", "wlan0" to "192.168.0.50", "rndis0" to "192.168.42.129"), setOf("wlan0"))
        assertEquals(listOf("192.168.0.50", "192.168.43.1", "192.168.42.129"), r.map { it.ip })
    }

    @Test fun mobileDataVpnAndPublicNeverCount() {
        assertTrue(LanAddrs.pick(listOf("rmnet0" to "10.1.1.1", "tun0" to "10.8.0.2", "ccmni0" to "192.168.1.9",
            "wlan0" to "100.64.1.1", "dummy0" to "192.168.9.9", "p2p0" to "192.168.49.1"), setOf("wlan0")).isEmpty())
    }

    @Test fun wlan0WithoutAnyReportedWifiIsWifi() {
        assertEquals(LanKind.WIFI, LanAddrs.kindOf("wlan0", emptySet()))
        assertEquals(LanKind.HOTSPOT, LanAddrs.kindOf("wlan0", setOf("wlan1")))
    }

    @Test fun privateRanges() {
        assertTrue(LanAddrs.isPrivate("10.0.0.1"))
        assertTrue(LanAddrs.isPrivate("172.20.1.1"))
        assertFalse(LanAddrs.isPrivate("172.32.1.1"))
        assertTrue(LanAddrs.isPrivate("192.168.43.1"))
        assertFalse(LanAddrs.isPrivate("8.8.8.8"))
        assertFalse(LanAddrs.isPrivate("192.168.1"))
        assertFalse(LanAddrs.isPrivate("192.168.1.300"))
    }

    @Test fun duplicatesDropped() {
        val r = LanAddrs.pick(listOf("wlan0" to "192.168.1.5", "wlan0" to "192.168.1.5"), setOf("wlan0"))
        assertEquals(1, r.size)
    }
}
