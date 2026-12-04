/* SPDX-License-Identifier: GPL-3.0-only */
/* A Launchpad on Optimist's USB host (LAUNCHPAD, under USB_HOST: Optimist's io/launchpad/, jank's app in third_party/jank). While the
 * device on the port is a Launchpad (its product name: lp_name_ok), the port's packets come raw (plat_usb_host_raw: every
 * cable, SysEx too) to the app instead of the tracks' MIDI input, and the app's packets (its mode's SysEx, the lights) go
 * out on TO_USB; the sequencer's own MIDI out to the port (opt_core.c's drain: notes, CLOCK OUT) is held back meanwhile,
 * so the Launchpad hears only the app. Main loop (app_loop), every pass: attach / detach, the packets in, the app's
 * step, the packets out while fm1-base's ring has room. Included by ui/opt_ui.c after Optimist's UI (the app selects
 * tracks and says things through it). */
#pragma once
#if FELUCCA_LAUNCHPAD && FELUCCA_USB_HOST
#include "io/launchpad/launchpad.c"             /* Optimist's: the FM-1 as the app's unit, jank's app, the packets */
#define OLP_OUT_KEEP 8u                          /* slots of fm1-base's out ring left for everything else */
#ifdef APP_USB_HOST_DEVS
/* Two devices on the hub (APP_USB_HOST_DEVS 2, the User 2026-12-04): a Launchpad and a Digitone II at once. The Launchpad
 * gets its packets on its own ring (plat_usb_host_dev_tx); the Digitone gets the sequencer's MIDI out (TO_USB:
 * plat_usb_host_midi_to) and the clock, whatever CLOCK OUT says (opt_ui_clock_host), as soon as it is seen. Without a
 * Digitone the Launchpad is the port's only listener and the sequencer's out is held back from it, as with one device. */
static int8_t olp_dev = -1, olp_dn2 = -1;        /* the device index of each, -1 none */
static int olp_find(int (*is)(const char *))
{
    int i;
    for (i = 0; i < APP_USB_HOST_DEVS; i++)
        if (plat_usb_host_dev_up(i) && is(plat_usb_host_dev_name(i)))
            return i;
    return -1;
}
static int olp_is_dn2(const char *name)         /* its product string names it ("Digitone II"; jank's jlx_has) */
{
    static const char want[] = "Digitone";
    uint32_t i, k;
    for (i = 0; name[i]; i++) {
        for (k = 0; want[k] && name[i + k] == want[k]; k++)
            ;
        if (!want[k])
            return 1;
    }
    return 0;
}
static int olp_is_lp(const char *name) { return lp_name_ok(name); }
/* a device found or gone on the hub: the big message in the middle, as the panel's own (ui_say with toast_next) */
static void olp_toast(const char *a, const char *b)
{
    ui.toast_next = 1;
    ui_say(a, b);
    ui.toast_next = 0;
}
void opt_lp_poll(uint32_t now)
{
    uint32_t pkt;
    int lp = olp_find(olp_is_lp), dn2 = olp_find(olp_is_dn2);
    if (dn2 != olp_dn2) {
        olp_dn2 = (int8_t)dn2;
        opt_ui_clock_host(dn2 >= 0);
        olp_toast("DIGITONE ", dn2 >= 0 ? "ON USB" : "GONE");
    }
    if (lp != olp_dev) {
        if (olp_dev >= 0) {
            plat_usb_host_dev_raw(olp_dev, 0);
            lp_detach();
        }
        olp_dev = (int8_t)lp;
        if (lp >= 0) {
            plat_usb_host_dev_raw(lp, 1);
            lp_attach(plat_usb_host_dev_name(lp));
        }
        olp_toast("LAUNCHPAD ", lp >= 0 ? "ON USB" : "GONE");
    }
    plat_usb_host_midi_to(dn2 >= 0 ? dn2 : lp >= 0 ? lp : 0);
    opt_lp_on = (uint8_t)(lp >= 0 && dn2 < 0);  /* (held back from the Launchpad only when it is the port's listener) */
    if (lp < 0)
        return;
    while (plat_usb_host_dev_rx(lp, &pkt))
        lp_in(pkt);
    lp_step(now);
    while (plat_usb_host_dev_room(lp) > 0 && lp_out(&pkt))
        if (!plat_usb_host_dev_tx(lp, pkt))
            break;                               /* (lp_out's packet is lost: the next full refresh puts the lights right) */
}
#else
void opt_lp_poll(uint32_t now)
{
    uint32_t pkt;
    int up = plat_usb_host_state() == USBH_CONNECTED && lp_name_ok(plat_usb_host_name());
    if (up != (int)opt_lp_on) {
        opt_lp_on = (uint8_t)up;
        plat_usb_host_raw(up);
        if (up)
            lp_attach(plat_usb_host_name());
        else
            lp_detach();
    }
    if (!opt_lp_on)
        return;
    while (plat_usb_host_rx(&pkt))
        lp_in(pkt);
    lp_step(now);
    while (plat_midi_out_room(TO_USB) > OLP_OUT_KEEP && lp_out(&pkt))
        plat_midi_send(pkt, TO_USB);
}
#endif
#else
void opt_lp_poll(uint32_t now) { (void)now; }
#endif
