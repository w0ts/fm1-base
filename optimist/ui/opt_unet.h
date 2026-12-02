/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 w0ts */
/* Optimist's USB ETH in the trial (USB_NET: SYSTEM > USB ETH, its switch and its STATE; Optimist's
 * ui/optimist/op_project.c, which shows them with OPT_HAS_UNET) on fm1-base's (fm1.toml usb_net = true from
 * gen_optimist.py --conf; plat.h plat_usb_net_*, felucca-bsp's CDC-NCM function): the computer sees a network adapter,
 * Link runs over the cable with the Wi-Fi OFF, and in MODE JANK the computer is one more unit of the group.
 *   USB ETH  the switch (usbnet), a page beside WI-FI and JANK (docs/netsplit.md; the user, 2026-12-02): ON the computer
 *            sees a network adapter, OFF none (MIDI and the rest of the USB port as they are). It is the third of three
 *            switches, each its own: kept with the Wi-Fi settings (the record's WN_RSV_USBNET, wifi/wifi_nets.h), applied
 *            at boot before USB starts (unet_boot) and when it is turned. Switching drops the FM-1 off USB for about a
 *            second. A record without it reads OFF. The old NETWORK setting (the settings word's bit 31, until 2026-12-02)
 *            is read once: ON there is ON here (unet_boot), and the bit is not written again
 *   STATE    OFF, WAITING FOR PC (no computer's adapter up yet), the FM-1's address on the cable (169.254.x.y), or a reason the
 *            cable carries nothing yet: NO WI-FI YET (WI-FI is ON but not joined: the cable joins once the router leg is up),
 *            OWN NETWORK (MODE AP: the FM-1 is the access point). With WI-FI ON and joined the cable is a leg of the one Link
 *            node beside the router's, and with JANK ON too the group's air is the same leg (docs/netsplit.md, decision 1;
 *            the User, 2026-12-02): STATE shows the address on the cable, nothing excludes WI-FI
 * Included by ui/opt_ui.c before Optimist's UI. */
#pragma once
#if FM1B_USB_NET
#define OPT_HAS_UNET 1
static uint8_t unet_keep;                       /* the OLD NETWORK setting as read: the settings word's bit 31 (storage/settings_word.c); migrated by unet_boot, never set again */
static uint32_t unet_sw(void) { return plat_usb_net_on() != 0; }   /* the switch (usbnet): the Wi-Fi record's bit */
static void unet_set(uint32_t on)
{
    plat_usb_net_set((int)(on != 0u));          /* kept (saved with the Wi-Fi settings) and presented or withdrawn now */
    unet_keep = 0;
}
static void unet_boot(void)                     /* after settings_init, before fm1-base starts USB (ui/opt_ui.c) */
{
    if (unet_keep && !plat_usb_net_on())
        plat_usb_net_set(1);                    /* (the old NETWORK was ON: it stays ON, now as the switch) */
    unet_keep = 0;
    plat_usb_net_present(plat_usb_net_on());    /* (the switch as kept: the adapter presented or not before the computer looks) */
}
static uint32_t unet_own_net(void)              /* MODE AP: the FM-1 is the access point, the cable carries nothing */
{
    int m = plat_wifi_get_mode();
    return m == WIFI_MODE_AP || m == WIFI_MODE_AP_MAN;
}
static uint32_t unet_no_router(void)            /* a station not joined yet: the second leg comes with the router leg */
{
    int m = plat_wifi_get_mode();
    return (m == WIFI_MODE_AUTO || m == WIFI_MODE_MAN) && !plat_wifi_addr();
}
/* the STATE line: its text, 1 when the cable carries the FM-1's address (green), 2 when it waits for a reason (amber); main loop */
static const char *unet_state(uint32_t *ok)
{
    static char s[16];
    uint32_t a = plat_usb_net_addr(), i, n = 0, b;
    int st = plat_usb_net();
    *ok = 0;
    if (!unet_sw() || st <= USB_NET_OFF)
        return "OFF";
    if (unet_own_net()) {
        *ok = 2;
        return "OWN NETWORK";
    }
    if (unet_no_router()) {
        *ok = 2;
        return "NO WI-FI YET";
    }
    if (st == USB_NET_WAIT || !a)
        return "WAITING FOR PC";
    for (i = 0; i < 4u; i++) {                  /* a.b.c.d */
        b = a >> (24u - 8u * i) & 0xFFu;
        if (b >= 100u)
            s[n++] = (char)('0' + b / 100u);
        if (b >= 10u)
            s[n++] = (char)('0' + b / 10u % 10u);
        s[n++] = (char)('0' + b % 10u);
        if (i < 3u)
            s[n++] = '.';
    }
    s[n] = 0;
    *ok = 1;
    return s;
}
#endif
