"""Tell the Buddy where the hub is: an mDNS service, _claude-buddy._tcp.

The notebook moves between networks (home WiFi, the desk's cable, another
mesh) and gets a different address on each, so a fixed IP saved on the Buddy
goes stale. The hub announces its port and its addresses on the networks it
serves (allowed_networks), never Docker bridges, loopback or Tailscale, and
follows address changes. The Buddy looks the service up before falling back
to the host it has saved. The announcement carries no token or other secret.
"""

import asyncio
import ipaddress
import logging
import socket

log = logging.getLogger("buddy.announce")

SERVICE = "_claude-buddy._tcp.local."
CHECK_SECONDS = 30
SKIP = [ipaddress.ip_network(n) for n in ("127.0.0.0/8", "100.64.0.0/10", "169.254.0.0/16")]


def lan_addresses(allowed: list | None) -> list[str]:
    """IPv4 addresses of this machine on the networks the hub serves."""
    import ifaddr

    nets = [ipaddress.ip_network(n, strict=False) for n in (allowed or [])]
    found = []
    for adapter in ifaddr.get_adapters():
        for ip in adapter.ips:
            if not isinstance(ip.ip, str):
                continue  # IPv6
            addr = ipaddress.ip_address(ip.ip)
            if any(addr in n for n in SKIP):
                continue
            if nets and any(addr in n for n in nets):
                found.append(ip.ip)
    return sorted(set(found))


async def announce_loop(port: int, allowed: list | None) -> None:
    """Keep the service registered with the current addresses (none: unregistered)."""
    try:
        from zeroconf import ServiceInfo
        from zeroconf.asyncio import AsyncZeroconf
    except ImportError:
        log.info("zeroconf not installed; the Buddy needs the hub's address saved")
        return
    zc, info, current = None, None, None
    try:
        while True:
            addresses = await asyncio.to_thread(lan_addresses, allowed)
            if addresses != current:
                if info:
                    await zc.async_unregister_service(info)
                    info = None
                if zc:
                    await zc.async_close()  # a new network: bind to its interfaces afresh
                    zc = None
                if addresses:
                    zc = AsyncZeroconf(interfaces=addresses)
                    info = ServiceInfo(SERVICE, f"Claude Buddy hub on {socket.gethostname()}.{SERVICE}",
                                       port=port, addresses=[socket.inet_aton(a) for a in addresses],
                                       # also as text: the ESP32's mDNS client drops the A records
                                       properties={"addrs": ",".join(addresses)},
                                       server=f"{socket.gethostname()}.local.")
                    await zc.async_register_service(info, allow_name_change=True)
                log.info("announcing the hub on %s", ", ".join(addresses) or "no network")
                current = addresses
            await asyncio.sleep(CHECK_SECONDS)
    finally:
        if zc:
            if info:
                await zc.async_unregister_service(info)
            await zc.async_close()
