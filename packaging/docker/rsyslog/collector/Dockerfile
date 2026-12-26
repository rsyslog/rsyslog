# Dockerfile for rsyslog/rsyslog-collector
# This container specializes in collecting logs, building on the rsyslog/rsyslog (standard) base image.

# Build arguments passed from the Makefile.
# BASE_IMAGE_TAG will be the full tag of the standard image (e.g., rsyslog/rsyslog:2025-04).
# Giving it a safe default helps suppress warnings if not provided directly.
ARG BASE_IMAGE_TAG="rsyslog/rsyslog:latest"
# Inherited from base, but good to keep for consistency/labels
ARG UBUNTU_VERSION="24.04"
# Version passed from Makefile for image metadata
ARG RSYSLOG_IMG_VERSION="unset"
ARG BUILD_DATE="unknown"
ARG VCS_REF="unknown"
# Packages this layer adds. The Makefile overrides the list when the image
# family is built from the package archive (PACKAGE_SOURCE=archive).
ARG RSYSLOG_PACKAGES="rsyslog-elasticsearch rsyslog-kafka rsyslog-omhttp rsyslog-relp rsyslog-openssl"

# Use the rsyslog/rsyslog (standard) image as the base.
# This ensures common modules, core rsyslog setup, and imhttp are inherited.
FROM ${BASE_IMAGE_TAG}

# Re-declare ARGs after FROM to make them available to subsequent instructions like LABEL.
ARG UBUNTU_VERSION
ARG RSYSLOG_IMG_VERSION
ARG BASE_IMAGE_TAG
ARG BUILD_DATE
ARG VCS_REF
ARG RSYSLOG_PACKAGES

# The standard base image defaults to syslog:adm; collector installs extra
# packages and still needs root at runtime for low default listener ports and
# file output under /var/log.
USER root

LABEL maintainer="Rainer Gerhards <rgerhards@adiscon.com>"
LABEL description="Rsyslog collector container, based on the standard image, optimized for log collection. Ubuntu ${UBUNTU_VERSION}."
LABEL com.adiscon.rsyslog.image.version="${RSYSLOG_IMG_VERSION}"
# Explicitly label the base image used for traceability.
LABEL com.adiscon.rsyslog.base.image="${BASE_IMAGE_TAG}"
LABEL org.opencontainers.image.title="rsyslog/rsyslog-collector"
LABEL org.opencontainers.image.description="Central rsyslog collector image with network inputs, RELP, and optional TLS support."
LABEL org.opencontainers.image.url="https://www.rsyslog.com/"
LABEL org.opencontainers.image.documentation="https://www.rsyslog.com/doc/containers/collector.html"
LABEL org.opencontainers.image.source="https://github.com/rsyslog/rsyslog"
LABEL org.opencontainers.image.licenses="Apache-2.0"
LABEL org.opencontainers.image.version="${RSYSLOG_IMG_VERSION}"
LABEL org.opencontainers.image.created="${BUILD_DATE}"
LABEL org.opencontainers.image.revision="${VCS_REF}"

# Set DEBIAN_FRONTEND to noninteractive to prevent interactive prompts during package installation.
ENV DEBIAN_FRONTEND=noninteractive

# Install additional rsyslog modules/packages specific to the collector's role.
# Includes TLS support via OpenSSL (rsyslog-openssl) for secure log collection.
RUN apt-get -o APT::Update::Error-Mode=any update && \
    apt-get install -y --no-install-recommends ${RSYSLOG_PACKAGES} \
    && apt-get clean && \
    rm -rf /var/lib/apt/lists/* /tmp/* /var/tmp/*

# Copy the collector-specific rsyslog configuration snippets.
# These files will configure inputs (like TCP/UDP syslog) and
# outputs (e.g., to Elasticsearch, or a central rsyslog via omhttp).
COPY 10-collector.conf 80-file-output.conf /etc/rsyslog.d/

# Expose standard syslog ports.
# These ports will be exposed by default for UDP and TCP syslog reception.
# Port 6514/tcp is the standard port for syslog over TLS (RFC 5425).
EXPOSE 514/udp
EXPOSE 514/tcp
EXPOSE 2514/tcp
EXPOSE 6514/tcp

# Default config toggles for an entrypoint script to use
ENV ENABLE_UDP=on
ENV ENABLE_TCP=on
ENV ENABLE_RELP=off
ENV ENABLE_TLS=off
ENV NEED_IMTCP=off
ENV WRITE_ALL_FILE=on
ENV WRITE_JSON_FILE=on
# TLS configuration paths (can be overridden via volume mounts or environment)
ENV TLS_CA_FILE=""
ENV TLS_CERT_FILE=""
ENV TLS_KEY_FILE=""
ENV TLS_AUTH_MODE="anon"

# Define the container role for the entrypoint script
ENV RSYSLOG_ROLE=collector

# Inherit CMD from base image (rsyslog/rsyslog).
# No explicit CMD instruction is needed here.
