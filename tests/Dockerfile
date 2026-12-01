# The tests' Linux box: everything that compiles for the computer and runs it happens in here, never on the host.
# 32-bit x86: open-field's header lays its structs out for the unit's 4-byte addresses, as its own host tests do.
FROM --platform=linux/386 debian:bookworm
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends g++ python3 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
