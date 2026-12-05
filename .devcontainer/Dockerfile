# Espressif's ESP-IDF image (Ubuntu 24.04, ESP-IDF in /opt/esp), pinned by
# digest: Espressif rebuilds tags (v5.5.2 was re-pushed on 2025-12-25), a
# digest never changes. To update ESP-IDF, change both the tag and the
# digest (`docker buildx imagetools inspect espressif/idf:<tag>`), and the
# ESP_ROM_ELF_DIR folder in .vscode/settings.json (`ls /opt/esp/tools/esp-rom-elfs`),
# then "Dev Containers: Rebuild Container" and `idf.py fullclean`.
FROM espressif/idf:v5.5.2@sha256:05cbfc42ed2e987b8026722c15bf1d8523d3e4fd1b4ac04d2e4056f5e0918b99

ARG DEBIAN_FRONTEND=noninteractive

# sudo; udev: device names for the serial port detection; gh: GitHub CLI,
# for pull requests from the terminal (`gh auth login` once, then `gh pr create`).
RUN apt-get update \
 && apt-get install -y --no-install-recommends sudo udev gh \
 && rm -rf /var/lib/apt/lists/*

# clangd for IntelliSense, from Espressif's LLVM build (esp-clang): stock
# clangd (Ubuntu's included) has no Xtensa target and fails on every file
# with "unknown target triple 'xtensa-esp32-unknown-elf'". The version is
# the one this ESP-IDF pins in tools.json; /usr/local/bin/clangd keeps the
# VS Code settings free of version numbers.
RUN "$IDF_PATH/tools/idf_tools.py" --non-interactive install esp-clang \
 && rm -rf "$IDF_TOOLS_PATH/dist" \
 && ln -s "$(find "$IDF_TOOLS_PATH/tools/esp-clang" -path '*/bin/clangd' | head -1)" /usr/local/bin/clangd \
 && clangd --version

# Non-root user. Ubuntu 24.04 ships "ubuntu" with UID 1000: replace it, so
# Dev Containers can give "dev" your own UID/GID (updateRemoteUserUID).
# dialout/plugdev: serial ports and USB probes on Debian/Ubuntu/WSL hosts;
# other hosts' serial group comes from --group-add in devcontainer.json.
RUN userdel --remove ubuntu 2>/dev/null || true \
 && useradd --create-home --uid 1000 --user-group --shell /bin/bash \
      --groups dialout,plugdev dev \
 && echo 'dev ALL=(ALL) NOPASSWD:ALL' > /etc/sudoers.d/dev \
 && chmod 0440 /etc/sudoers.d/dev

# Docker starts every `docker exec` process (VS Code's server, its
# extensions, git, terminals, tasks) with umask 0000, so files they create
# are world-writable. Shells at least get 022 back: interactive ones through
# .bashrc, `bash -c` ones such as VS Code tasks through BASH_ENV. Files
# written by VS Code itself stay 666; harmless when the project is under a
# private home folder (700), and git doesn't record it.
RUN echo 'umask 022' > /etc/dih-shell.sh
ENV BASH_ENV=/etc/dih-shell.sh

# ESP-IDF in login shells, interactive or not: VS Code reads its
# environment from one (that is how the ESP-IDF extension finds IDF_PATH,
# the toolchains and the Python environment), and so do `bash -l` scripts.
# Put at the *top* of .bashrc, before Ubuntu's "not interactive: stop here".
RUN printf '%s\n' 'umask 022' '. "$IDF_PATH/export.sh" > /dev/null 2>&1' \
      | cat - /home/dev/.bashrc > /tmp/bashrc \
 && mv /tmp/bashrc /home/dev/.bashrc \
 && chown dev:dev /home/dev/.bashrc \
 && touch /home/dev/.sudo_as_admin_successful \
 && chown dev:dev /home/dev/.sudo_as_admin_successful

USER dev
