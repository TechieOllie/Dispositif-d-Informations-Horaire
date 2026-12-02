# Espressif's ESP-IDF image (Ubuntu 24.04, ESP-IDF in /opt/esp), pinned by
# digest: Espressif rebuilds tags (v5.5.2 was re-pushed on 2025-12-25), a
# digest never changes. To update ESP-IDF, change both the tag and the
# digest (`docker buildx imagetools inspect espressif/idf:<tag>`), then
# "Dev Containers: Rebuild Container" and `idf.py fullclean`.
FROM espressif/idf:v5.5.2@sha256:05cbfc42ed2e987b8026722c15bf1d8523d3e4fd1b4ac04d2e4056f5e0918b99

ARG DEBIAN_FRONTEND=noninteractive

# clangd: IntelliSense (the ESP-IDF image has none); sudo; udev: device
# names for the serial port detection.
RUN apt-get update \
 && apt-get install -y --no-install-recommends clangd sudo udev \
 && rm -rf /var/lib/apt/lists/*

# Non-root user. Ubuntu 24.04 ships "ubuntu" with UID 1000: replace it, so
# Dev Containers can give "dev" your own UID/GID (updateRemoteUserUID).
# dialout/plugdev: serial ports and USB probes on Debian/Ubuntu/WSL hosts;
# other hosts' serial group comes from --group-add in devcontainer.json.
RUN userdel --remove ubuntu 2>/dev/null || true \
 && useradd --create-home --uid 1000 --user-group --shell /bin/bash \
      --groups dialout,plugdev dev \
 && echo 'dev ALL=(ALL) NOPASSWD:ALL' > /etc/sudoers.d/dev \
 && chmod 0440 /etc/sudoers.d/dev

# Processes started with `docker exec` (VS Code's server, its terminals and
# tasks) get umask 0000, so files in the project would be created
# world-writable. Restore 022 in interactive shells (.bashrc) and in
# `bash -c` ones such as VS Code tasks (BASH_ENV).
RUN echo 'umask 022' > /etc/dih-shell.sh
ENV BASH_ENV=/etc/dih-shell.sh

# ESP-IDF in every shell, and in the environment VS Code reads from the
# login shell: that is how the ESP-IDF extension finds IDF_PATH, the
# toolchains and the Python environment.
RUN printf '%s\n' 'umask 022' '. "$IDF_PATH/export.sh" > /dev/null 2>&1' >> /home/dev/.bashrc \
 && touch /home/dev/.sudo_as_admin_successful \
 && chown dev:dev /home/dev/.sudo_as_admin_successful

USER dev
