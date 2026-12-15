FROM debian:bookworm-slim
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends build-essential git cmake python3 python3-setuptools ca-certificates openssl curl file gawk rsync wget unzip zstd xz-utils bzip2 patch gettext libncurses-dev libssl-dev time perl pkg-config flex bison && rm -rf /var/lib/apt/lists/*
