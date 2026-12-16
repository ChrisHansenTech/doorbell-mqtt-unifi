# Build stage
FROM debian:bookworm AS builder

RUN apt-get update && apt-get install -y \
    build-essential \
    cmake \
    git \
    pkg-config \
    libssl-dev \
    libssh2-1-dev \
    libpaho-mqtt-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /build

COPY src/ ./src/
COPY include/ ./include/
COPY Makefile ./

ARG APP_VERSION=0.0.0-dev
RUN make clean && make EXTRA_CFLAGS='-DAPP_VERSION="\"'"${APP_VERSION}"'\"" '

# Final stage
FROM debian:bookworm

RUN apt-get update && apt-get install -y \
    libssl3 \
    libssh2-1 \
    libpaho-mqtt1.3 \
    ca-certificates \
    gosu \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY --from=builder /build/bin/doorbell-mqtt-unifi /app/doorbell-mqtt-unifi

COPY config.example.json /defaults/config.json
COPY profiles/christmas/ /defaults/profiles/christmas/

COPY test-profile/ /app/test-profile/

COPY docker-entrypoint.sh /entrypoint.sh
RUN chmod +x /entrypoint.sh

VOLUME ["/config", "/profiles", "/sounds"]

ENTRYPOINT ["/entrypoint.sh"]