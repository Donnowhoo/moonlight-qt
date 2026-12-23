# Automatic WAN address refresh

While the PC list is polling, the client can learn an external IPv4 address after a paired HTTPS response from a PC on the same private subnet. The worker checks the local route to both the PC and Moonlight STUN service before and after the lookup. Explicit host addresses and manual entries are preserved. Success delays the next check by five minutes, failures by one minute. There is no extra background service.

On Windows, the PC list listens for IPv4 interface, address and route changes. Each worker consumes a burst of changes on its next regular poll, resets the refresh and 15-second VPN retry timers and retries saved routes with a fresh connection pool. Late replies and timeouts from a previous network are discarded. An in-flight lookup can still take time to finish. Subscriptions stop with the last polling client. If Windows cannot register a notification, normal timed polling continues.

A manual DDNS name remains a name. A public IPv4 resolved from it is saved only after the same paired PC answers on that address. DNS refresh and router updates can take time.

If all saved routes fail, Windows checks for an active Tailscale interface and resolves the saved PC name via the system resolver. Only a peer on the Tailscale route with the expected UUID and paired HTTPS response may be used. Enable Tailscale on both ends and use the computer name registered in MagicDNS. Custom PC nicknames disable this automatic fallback. The overlay address is not a public IP. If the public IP changes while away and neither DNS nor a private route is available, open the list again on the home LAN. This feature does not migrate an active video session or change the router.

Run tests/address_refresh_test.cpp with app/backend/nvaddress.cpp under Qt Core and Network, with assertions enabled.
