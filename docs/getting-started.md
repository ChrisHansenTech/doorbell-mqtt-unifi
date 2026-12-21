# Getting Started (Standalone Docker)

This guide walks through deploying **Doorbell MQTT UniFi** using **Standalone Docker**. For a detailed end-to-end walkthrough, see the [Full Standalone Docker Setup Guide](https://chrishansen.tech/posts/doorbell-mqtt-unifi-full-setup/).

> **Using Home Assistant OS or Supervised?** Install the native **Home Assistant App** instead — see the [Home Assistant App Setup Guide](https://chrishansen.tech/posts/doorbell-mqtt-unifi-home-assistant-app-setup/) and [Home Assistant App Documentation (`DOCS.md`)](https://github.com/ChrisHansenTech/ha-apps/blob/main/doorbell-mqtt-unifi/DOCS.md).
>
> **Warning — Avoid Duplicate Instances:** Do not run Standalone Docker and the Home Assistant App simultaneously against the same physical doorbell or with the same MQTT instance/prefix (`MQTT_INSTANCE` / `device_instance`). Conflicting MQTT identifiers cause broker disconnect loops and availability conflicts, and controlling the same doorbell from two instances causes configuration drift and **Profile Validation** mismatches.

## Requirements

- Home Assistant with MQTT integration enabled
- MQTT broker (Mosquitto or equivalent)
- UniFi Protect G4 Doorbell Pro
- SSH enabled for the doorbell and your **UniFi Protect Recovery Code** (**UniFi Protect → Settings → System → Advanced → Recovery Code**)

> **Security note:** The recovery code is used as the SSH password for the doorbell (`ubnt`). Treat it as a secret — pass it only via `UNIFI_PROTECT_RECOVERY_CODE` and never share it in screenshots, logs, GitHub issues, or public configuration files. See [UniFi Protect Recovery Code](../README.md#unifi-protect-recovery-code) for details and authentication troubleshooting.

---

## Step 1: Run the Container

```bash
docker run -d \
  --name doorbell-mqtt-unifi \
  --restart unless-stopped \
  -e UNIFI_PROTECT_RECOVERY_CODE=your_recovery_code \
  -v /path/to/doorbell-mqtt-unifi/config:/config \
  -v /path/to/doorbell-mqtt-unifi/profiles:/profiles \
  ghcr.io/chrishansentech/doorbell-mqtt-unifi:latest
```

---

## Step 2: Edit Configuration

On first startup (when `/config/config.json` does not exist), the container seeds a default `config.json` (including a ready-to-use `Christmas` preset) and copies the bundled example profile into `/profiles/christmas/`.

Edit:

```
/path/to/doorbell-mqtt-unifi/config/config.json
```

Set:

- `mqtt.host`
- `ssh.host`

Then restart:

```bash
docker restart doorbell-mqtt-unifi
```

---

## Step 3: Verify in Home Assistant

After restart, the device and entities should appear automatically via MQTT discovery.
