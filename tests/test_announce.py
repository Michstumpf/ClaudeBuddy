import sys
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "hub"))

from buddy_hub import announce  # noqa: E402


def test_only_addresses_on_served_networks_are_announced(monkeypatch):
    import ifaddr

    ips = ["127.0.0.1", "192.168.3.105", "192.168.2.116", "172.17.0.1", "100.88.15.1", ("fe80::1", 0, 2)]
    monkeypatch.setattr(ifaddr, "get_adapters", lambda: [SimpleNamespace(ips=[SimpleNamespace(ip=i) for i in ips])])
    allowed = ["127.0.0.0/8", "::1/128", "100.64.0.0/10", "192.168.3.0/24", "192.168.2.0/24"]
    # No loopback, Tailscale, Docker bridge or IPv6: only where the Buddy can be.
    assert announce.lan_addresses(allowed) == ["192.168.2.116", "192.168.3.105"]
    assert announce.lan_addresses([]) == []
