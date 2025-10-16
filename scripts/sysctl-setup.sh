#!/usr/bin/env bash
set -euo pipefail

declare -A SETTINGS=(
  ["net.core.somaxconn"]=65535
  ["net.ipv4.tcp_max_syn_backlog"]=262144
  ["net.core.netdev_max_backlog"]=250000
  ["net.ipv4.ip_local_port_range"]="1024 65535"
)

DRY_RUN=${DRY_RUN:-false}

for KEY in "${!SETTINGS[@]}"; do
  VALUE=${SETTINGS[${KEY}]}
  if [[ "${DRY_RUN}" == "true" ]]; then
    echo "sysctl ${KEY}=${VALUE}"
  else
    sudo sysctl -w "${KEY}=${VALUE}"
  fi
done
