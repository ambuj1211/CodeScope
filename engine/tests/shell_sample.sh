#!/usr/bin/env bash

message="hello"

greet() {
    local name="$1"
    printf '%s %s\n' "$message" "$name"
}

source ./shell_helper
source ../outside.sh
