# Home Assistant App runtime image for doorbell-mqtt-unifi.
# Reuses the compiled binary, test-profile, and default assets from the published standalone image
# without modifying standalone Docker or inheriting standalone VOLUME declarations.

ARG BASE_IMAGE=ghcr.io/chrishansentech/doorbell-mqtt-unifi
ARG APP_VERSION=0.3.0

FROM ${BASE_IMAGE}:${APP_VERSION} AS app-source

FROM debian:bookworm-slim

ARG APP_VERSION=0.3.0
ARG BUILD_VERSION=0.3.0
ARG BUILD_DATE=""
ARG BUILD_REF=""

RUN apt-get update && apt-get install -y --no-install-recommends \
    libssl3 \
    libssh2-1 \
    libpaho-mqtt1.3 \
    ca-certificates \
    curl \
    jq \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY --from=app-source /app/doorbell-mqtt-unifi /app/doorbell-mqtt-unifi
COPY --from=app-source /app/test-profile/ /app/test-profile/
COPY --from=app-source /defaults/profiles/christmas/ /defaults/profiles/christmas/

COPY ha/lib/translate_config.sh /ha/lib/translate_config.sh
COPY ha/run.sh /ha/run.sh
RUN chmod 0755 /ha/run.sh /ha/lib/translate_config.sh

LABEL \
    io.hass.name="Doorbell MQTT UniFi" \
    io.hass.description="Local-only MQTT bridge for UniFi Protect G4 Doorbell Pro animations, sounds, and ad-hoc SFX" \
    io.hass.type="addon" \
    io.hass.version="${BUILD_VERSION}" \
    org.opencontainers.image.title="Doorbell MQTT UniFi (Home Assistant App)" \
    org.opencontainers.image.description="Home Assistant App runtime for doorbell-mqtt-unifi" \
    org.opencontainers.image.source="https://github.com/ChrisHansenTech/doorbell-mqtt-unifi" \
    org.opencontainers.image.licenses="MIT" \
    org.opencontainers.image.version="${BUILD_VERSION}" \
    org.opencontainers.image.created="${BUILD_DATE}" \
    org.opencontainers.image.revision="${BUILD_REF}" \
    org.opencontainers.image.base.name="ghcr.io/chrishansentech/doorbell-mqtt-unifi:${APP_VERSION}"

ENTRYPOINT ["/ha/run.sh"]
